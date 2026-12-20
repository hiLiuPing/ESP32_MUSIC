#include <Arduino.h>

#include <Audio.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dsps_fft2r.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/task.h>

#include "app/music_library.h"
#include "app/lyrics_service.h"
#include "app/audio_settings.h"
#include "bsp/bsp_audio.h"
#include "bsp/bsp_storage.h"
#include "task/task_system.h"

namespace {
constexpr size_t FFT_SIZE = 1024;
constexpr int AUDIO_PSRAM_BUFFER_BYTES = 512 * 1024;
constexpr uint32_t SPECTRUM_INTERVAL_MS = 33;
constexpr uint32_t STATUS_INTERVAL_MS = 100;
constexpr uint32_t PLAYING_STATUS_INTERVAL_MS = 33;
constexpr uint32_t BACKGROUND_PLAYING_STATUS_INTERVAL_MS = 1000;
constexpr uint32_t WEATHER_RECOVERY_GRACE_MS = 15000;
constexpr uint32_t VOLUME_FADE_OUT_MS = 150;
constexpr uint32_t VOLUME_FADE_IN_MS = 150;
constexpr uint32_t CODEC_MUTE_SETTLE_MS = 15;
constexpr uint32_t EOF_SOFT_MUTE_GUARD_MS = 30;
constexpr uint32_t EOF_DRAIN_FALLBACK_MS = 200;
constexpr float SPECTRUM_MIN_HZ = 80.0F;
constexpr float SPECTRUM_MAX_HZ = 16000.0F;
constexpr float SPECTRUM_PEAK_DECAY = 0.94F;
constexpr float SPECTRUM_MIN_PEAK = 1.0e-6F;
constexpr float SPECTRUM_ENERGY_EPS = 1.0e-12F;
constexpr float SPECTRUM_LOG_GAIN = 2048.0F;
constexpr float SPECTRUM_SILENCE_RMS = 1.0e-5F;
constexpr uint8_t SPECTRUM_RELEASE_PER_FRAME = 12U;
constexpr size_t DIRECT_AUDIO_MAX = 64U;

Audio audio;
volatile bool eof_received = false;
volatile bool first_pcm_received = false;
PlayerStatus status = {};
bool sd_ready = false;
bool codec_ready = false;
bool i2s_ready = false;
bool track_started = false;
bool audio_input_uses_psram = false;
bool last_start_skipped = false;
bool skip_feedback_posted_in_pass = false;
bool weather_recovery_pending = false;
bool waiting_for_first_pcm = false;
bool codec_output_muted = false;
uint32_t weather_recovery_started_ms = 0U;
uint32_t weather_recovery_file_pos = 0U;
uint32_t last_sleep_timer_ms = 0U;
TickType_t last_status_tick = 0;
TickType_t last_spectrum_tick = 0;

enum class FadeMode : uint8_t { None, Out, In };

enum class TransitionPhase : uint8_t {
    None,
    FadeOut,
    EofDrain,
    CodecSettle,
};

struct VolumeFade {
    FadeMode mode = FadeMode::None;
    uint8_t start_volume = 0U;
    uint8_t target_volume = 0U;
    uint32_t started_ms = 0U;
    uint32_t duration_ms = 0U;
};

enum class TransitionType : uint8_t {
    None,
    StartTrack,
    Pause,
    StopForStorage,
    Rescan,
    SleepStop,
    RestartCurrentTrack,
    StartDirectTrack,
};

struct PendingTransition {
    TransitionType type = TransitionType::None;
    uint16_t track_index = 0U;
    int direction = 1;
    bool reset_attempts = true;
    bool keep_stopped = false;
    uint32_t resume_file_pos = 0U;
};

VolumeFade volume_fade = {};
PendingTransition pending_transition = {};
TransitionPhase transition_phase = TransitionPhase::None;
uint8_t output_volume = 0U;
uint32_t transition_deadline_ms = 0U;
uint32_t eof_mute_at_ms = 0U;

alignas(16) float fft_data[FFT_SIZE * 2] = {};
alignas(16) float fft_table[FFT_SIZE] = {};
float fft_window[FFT_SIZE] = {};
int16_t spectrum_samples[FFT_SIZE] = {};
uint16_t band_start[PLAYER_SPECTRUM_BANDS] = {};
uint16_t band_end[PLAYER_SPECTRUM_BANDS] = {};
size_t spectrum_write_index = 0U;
size_t spectrum_sample_count = 0U;
uint32_t mapped_sample_rate = 0;
float spectrum_peak_level = SPECTRUM_MIN_PEAK;
bool spectrum_ready = false;
bool visualization_active = false;

uint16_t shuffle_order[PLAYER_MAX_TRACKS] = {};
uint16_t shuffle_count = 0;
uint16_t shuffle_cursor = 0;
uint8_t attempted_tracks[(PLAYER_MAX_TRACKS + 7U) / 8U] = {};
char current_path[PLAYER_PATH_LENGTH] = {};
char (*direct_audio_paths)[PLAYER_PATH_LENGTH] = nullptr;
uint16_t direct_audio_count = 0U;
uint16_t direct_audio_index = 0U;
bool direct_audio_mode = false;

void publish(bool force = false);
void clear_spectrum();
void set_output_volume(uint8_t volume);
void begin_volume_fade(FadeMode mode, uint8_t target_volume, uint32_t duration_ms);
void begin_fade_in();
bool service_volume_fade();
bool transition_pending();
void request_transition(const PendingTransition &transition);
void request_eof_transition(const PendingTransition &transition);
void service_transition();
void service_started_audio();
void arm_first_pcm_start();

BspAudioPlaybackRoute active_playback_route() {
    return status.amplifier_enabled ? BspAudioPlaybackRoute::Speaker
                                    : BspAudioPlaybackRoute::Headphones;
}

bool set_playback_route(BspAudioPlaybackRoute route) {
    if (!codec_ready || !i2s_ready) return route == BspAudioPlaybackRoute::Off;
    const bool applied = bsp_audio_set_playback_route(route);
    if (applied) {
        codec_output_muted = route == BspAudioPlaybackRoute::Off;
    } else {
        Serial.printf("[PLAYER] audio route change failed route=%u\n",
                      static_cast<unsigned>(route));
    }
    return applied;
}

void service_visualization_state() {
    const bool requested = task_player_visualization_active();
    if (requested == visualization_active) return;
    visualization_active = requested;
    clear_spectrum();
    publish(true);
}

void clear_weather_recovery() {
    weather_recovery_pending = false;
    weather_recovery_started_ms = 0U;
    weather_recovery_file_pos = 0U;
}

void log_player_memory(const char *phase) {
#if PROJECT_TASK_STACK_DEBUG
    constexpr uint32_t internal_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    constexpr uint32_t psram_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    const UBaseType_t stack_high_water = uxTaskGetStackHighWaterMark(nullptr);
    Serial.printf("[PLAYER_MEM] %s stack_hwm=%u internal_free=%u internal_largest=%u psram_free=%u psram_largest=%u\n",
                  phase == nullptr ? "unknown" : phase,
                  static_cast<unsigned>(stack_high_water),
                  static_cast<unsigned>(heap_caps_get_free_size(internal_caps)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(internal_caps)),
                  static_cast<unsigned>(heap_caps_get_free_size(psram_caps)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(psram_caps)));
#else
    (void)phase;
#endif
}

void set_output_volume(uint8_t volume) {
    output_volume = static_cast<uint8_t>(
        constrain(static_cast<int>(volume), PLAYER_VOLUME_MIN, PLAYER_VOLUME_MAX));
    audio.setVolume(output_volume);
}

void begin_volume_fade(FadeMode mode, uint8_t target_volume, uint32_t duration_ms) {
    target_volume = static_cast<uint8_t>(
        constrain(static_cast<int>(target_volume), PLAYER_VOLUME_MIN, PLAYER_VOLUME_MAX));
    if (output_volume == target_volume || duration_ms == 0U) {
        set_output_volume(target_volume);
        volume_fade.mode = FadeMode::None;
        return;
    }

    volume_fade.mode = mode;
    volume_fade.start_volume = output_volume;
    volume_fade.target_volume = target_volume;
    volume_fade.started_ms = millis();
    volume_fade.duration_ms = duration_ms;
}

void begin_fade_in() {
    begin_volume_fade(FadeMode::In, status.volume, VOLUME_FADE_IN_MS);
}

bool service_volume_fade() {
    if (volume_fade.mode == FadeMode::None) return false;

    const uint32_t elapsed = millis() - volume_fade.started_ms;
    const uint32_t duration = volume_fade.duration_ms;
    if (elapsed >= duration) {
        set_output_volume(volume_fade.target_volume);
        volume_fade.mode = FadeMode::None;
        return true;
    }

    const int32_t delta = static_cast<int32_t>(volume_fade.target_volume) -
                          static_cast<int32_t>(volume_fade.start_volume);
    const int32_t scaled = static_cast<int32_t>(volume_fade.start_volume) +
                           (delta * static_cast<int32_t>(elapsed) +
                            static_cast<int32_t>(duration / 2U)) /
                               static_cast<int32_t>(duration);
    set_output_volume(static_cast<uint8_t>(
        constrain(scaled, static_cast<int32_t>(PLAYER_VOLUME_MIN),
                  static_cast<int32_t>(PLAYER_VOLUME_MAX))));
    return false;
}

bool transition_pending() {
    return pending_transition.type != TransitionType::None;
}

bool deadline_reached(uint32_t now, uint32_t deadline) {
    return static_cast<int32_t>(now - deadline) >= 0;
}

bool set_codec_output_muted(bool muted) {
    if (codec_output_muted == muted) return true;
    if (!codec_ready || !bsp_audio_set_output_muted(muted)) return false;
    codec_output_muted = muted;
    Serial.printf("[PLAYER] codec soft mute %s\n", muted ? "on" : "off");
    return true;
}

void arm_first_pcm_start() {
    set_output_volume(PLAYER_VOLUME_MIN);
    volume_fade.mode = FadeMode::None;
    first_pcm_received = false;
    waiting_for_first_pcm = true;
}

void request_transition(const PendingTransition &transition) {
    pending_transition = transition;
    if (waiting_for_first_pcm || codec_output_muted ||
        transition_phase == TransitionPhase::EofDrain ||
        transition_phase == TransitionPhase::CodecSettle) {
        waiting_for_first_pcm = false;
        first_pcm_received = false;
        set_output_volume(PLAYER_VOLUME_MIN);
        volume_fade.mode = FadeMode::None;
        if (!set_codec_output_muted(true)) {
            transition_phase = TransitionPhase::FadeOut;
            return;
        }
        transition_phase = TransitionPhase::CodecSettle;
        transition_deadline_ms = millis() + CODEC_MUTE_SETTLE_MS;
        return;
    }

    begin_volume_fade(FadeMode::Out, PLAYER_VOLUME_MIN, VOLUME_FADE_OUT_MS);
    transition_phase = TransitionPhase::FadeOut;
}

void request_eof_transition(const PendingTransition &transition) {
    pending_transition = transition;
    waiting_for_first_pcm = false;
    first_pcm_received = false;
    volume_fade.mode = FadeMode::None;

    uint32_t drain_ms = audio.getI2sOutputBufferDurationMs();
    if (drain_ms == 0U) drain_ms = EOF_DRAIN_FALLBACK_MS;
    const uint32_t mute_guard_ms = std::min(drain_ms, EOF_SOFT_MUTE_GUARD_MS);
    const uint32_t now = millis();
    eof_mute_at_ms = now + drain_ms - mute_guard_ms;
    transition_deadline_ms = now + drain_ms;
    transition_phase = TransitionPhase::EofDrain;
    Serial.printf("[PLAYER] draining EOF tail sample_rate=%lu drain=%lu ms mute_guard=%lu ms\n",
                  static_cast<unsigned long>(audio.getSampleRate()),
                  static_cast<unsigned long>(drain_ms),
                  static_cast<unsigned long>(mute_guard_ms));
}

void apply_target_volume() {
    if (volume_fade.mode == FadeMode::In) {
        volume_fade.target_volume = status.volume;
    } else if (!transition_pending() && status.state == PlayerState::Playing) {
        set_output_volume(status.volume);
    }
}

bool ends_with_ignore_case(const char *path, const char *extension) {
    if (path == nullptr || extension == nullptr) return false;
    const size_t path_length = std::strlen(path);
    const size_t extension_length = std::strlen(extension);
    if (path_length < extension_length) return false;
    const char *suffix = path + path_length - extension_length;
    for (size_t index = 0U; index < extension_length; ++index) {
        if (std::tolower(static_cast<unsigned char>(suffix[index])) !=
            std::tolower(static_cast<unsigned char>(extension[index]))) {
            return false;
        }
    }
    return true;
}


void reset_track_attempts() {
    std::memset(attempted_tracks, 0, sizeof(attempted_tracks));
    skip_feedback_posted_in_pass = false;
}

bool track_was_attempted(uint16_t index) {
    return (attempted_tracks[index / 8U] & (1U << (index % 8U))) != 0U;
}

void mark_track_attempted(uint16_t index) {
    attempted_tracks[index / 8U] |= static_cast<uint8_t>(1U << (index % 8U));
}

void post_music_feedback(bool enabled, const char *text) {
    if (enabled && text != nullptr) {
        (void)system_notify_post(SystemNotifyType::Music, text);
    }
}

size_t utf8_sequence_length(char lead) {
    const uint8_t byte = static_cast<uint8_t>(lead);
    if ((byte & 0x80U) == 0U) return 1U;
    if ((byte & 0xE0U) == 0xC0U) return 2U;
    if ((byte & 0xF0U) == 0xE0U) return 3U;
    if ((byte & 0xF8U) == 0xF0U) return 4U;
    return 0U;
}

bool utf8_continuation(char byte) {
    return (static_cast<uint8_t>(byte) & 0xC0U) == 0x80U;
}

void append_utf8_truncated(char *destination, size_t destination_size,
                           const char *source) {
    if (destination == nullptr || destination_size == 0U || source == nullptr) {
        return;
    }
    size_t used = std::strlen(destination);
    if (used >= destination_size - 1U) return;

    while (*source != '\0') {
        const size_t bytes = utf8_sequence_length(*source);
        if (bytes == 0U || used + bytes >= destination_size) break;
        bool complete = true;
        for (size_t index = 1U; index < bytes; ++index) {
            if (source[index] == '\0' || !utf8_continuation(source[index])) {
                complete = false;
                break;
            }
        }
        if (!complete) break;
        std::memcpy(destination + used, source, bytes);
        used += bytes;
        destination[used] = '\0';
        source += bytes;
    }
}

void post_track_feedback(bool enabled, const char *action,
                         uint16_t playlist_track_index) {
    if (!enabled || action == nullptr) return;
    char text[sizeof(SystemNotifyMessage::text)] = {};
    std::snprintf(text, sizeof(text), "%s", action);
    char track_name[PLAYER_NAME_LENGTH] = {};
    const bool has_track_name =
        music_library_playlist_track_get(status.playlist_index,
                                          playlist_track_index, nullptr, nullptr,
                                          0U, track_name, sizeof(track_name));
    if (has_track_name && track_name[0] != '\0') {
        append_utf8_truncated(text, sizeof(text), " ");
        append_utf8_truncated(text, sizeof(text), track_name);
    }
    post_music_feedback(true, text);
}

void post_volume_feedback(bool enabled, int16_t delta) {
    if (!enabled) return;
    char text[48] = {};
    const char *action = delta > 0 ? "VOLUME UP" : delta < 0 ? "VOLUME DOWN" : "VOLUME";
    std::snprintf(text, sizeof(text), "%s %u/%u", action,
                  static_cast<unsigned>(status.volume),
                  static_cast<unsigned>(PLAYER_VOLUME_MAX));
    post_music_feedback(true, text);
}

void normalize_audio_settings(AudioSettings &settings) {
    settings.volume = static_cast<uint8_t>(
        constrain(static_cast<int>(settings.volume), PLAYER_VOLUME_MIN, PLAYER_VOLUME_MAX));
    if (static_cast<uint8_t>(settings.playback_mode) >
        static_cast<uint8_t>(PlaybackMode::Shuffle)) {
        settings.playback_mode = PlaybackMode::Shuffle;
    }
    settings.bass_db = static_cast<int8_t>(
        constrain(static_cast<int>(settings.bass_db), -12, 12));
    settings.treble_db = static_cast<int8_t>(
        constrain(static_cast<int>(settings.treble_db), -12, 12));
    settings.surround_depth = static_cast<uint8_t>(
        constrain(static_cast<int>(settings.surround_depth), 0, 15));
    settings.amplifier_enabled = settings.amplifier_enabled ? true : false;
}

AudioSettings current_audio_settings() {
    return AudioSettings{status.volume, status.playback_mode,
                         status.amplifier_enabled, status.bass_db,
                         status.treble_db, status.surround_depth,
                         status.sleep_timer_min};
}

void persist_runtime_audio_settings() {
    (void)audio_settings_update(current_audio_settings());
}

void arm_sleep_timer(uint16_t minutes) {
    status.sleep_timer_remaining_seconds = static_cast<uint32_t>(minutes) * 60UL;
    last_sleep_timer_ms = millis();
}

void service_sleep_timer() {
    const uint32_t now = millis();
    if (last_sleep_timer_ms == 0U) {
        last_sleep_timer_ms = now;
    }
    if (status.state != PlayerState::Playing ||
        status.sleep_timer_remaining_seconds == 0U) {
        last_sleep_timer_ms = now;
        return;
    }

    const uint32_t elapsed_seconds = (now - last_sleep_timer_ms) / 1000UL;
    if (elapsed_seconds == 0U) return;
    last_sleep_timer_ms += elapsed_seconds * 1000UL;
    if (elapsed_seconds < status.sleep_timer_remaining_seconds) {
        status.sleep_timer_remaining_seconds -= elapsed_seconds;
        return;
    }

    status.sleep_timer_remaining_seconds = 0U;
    PendingTransition transition = {};
    transition.type = TransitionType::SleepStop;
    request_transition(transition);
}

void apply_audio_settings(const AudioSettings &requested, bool persist,
                          bool restart_sleep_timer) {
    AudioSettings settings = requested;
    normalize_audio_settings(settings);
    const bool route_changed = status.amplifier_enabled != settings.amplifier_enabled;
    status.volume = settings.volume;
    status.playback_mode = settings.playback_mode;
    status.amplifier_enabled = settings.amplifier_enabled;
    status.bass_db = settings.bass_db;
    status.treble_db = settings.treble_db;
    status.surround_depth = settings.surround_depth;
    status.sleep_timer_min = settings.sleep_timer_min;
    apply_target_volume();
    if (codec_ready) {
        bsp_audio_apply_codec_settings(status.bass_db, status.treble_db,
                                       status.surround_depth);
        if (route_changed && status.state == PlayerState::Playing &&
            !waiting_for_first_pcm && !codec_output_muted &&
            !transition_pending()) {
            (void)set_playback_route(active_playback_route());
        }
    }
    if (persist) {
        (void)audio_settings_update(settings);
        if (restart_sleep_timer) {
            arm_sleep_timer(settings.sleep_timer_min);
        }
    }
    publish(true);
}

void clear_spectrum() {
    std::memset(status.spectrum, 0, sizeof(status.spectrum));
    std::memset(spectrum_samples, 0, sizeof(spectrum_samples));
    spectrum_write_index = 0U;
    spectrum_sample_count = 0U;
    spectrum_peak_level = SPECTRUM_MIN_PEAK;
    last_spectrum_tick = 0;
}

bool supported_audio_path(const char *path) {
    constexpr const char *extensions[] = {".mp3", ".aac", ".m4a", ".wav", ".flac"};
    for (const char *extension : extensions) {
        if (ends_with_ignore_case(path, extension)) return true;
    }
    return false;
}

const char *path_name(const char *path) {
    const char *slash = path == nullptr ? nullptr : std::strrchr(path, '/');
    return slash == nullptr ? (path == nullptr ? "" : path) : slash + 1;
}

void clear_direct_audio() {
    direct_audio_count = 0U;
    direct_audio_index = 0U;
    direct_audio_mode = false;
    if (direct_audio_paths != nullptr) {
        std::memset(direct_audio_paths, 0,
                    DIRECT_AUDIO_MAX * PLAYER_PATH_LENGTH);
    }
}

void scan_direct_audio(const char *directory_path) {
    clear_direct_audio();
    if (!sd_ready || directory_path == nullptr) return;
    File directory = bsp_storage_fs().open(directory_path, FILE_READ);
    if (!directory || !directory.isDirectory()) { directory.close(); return; }
    for (File entry = directory.openNextFile(FILE_READ);
         entry && direct_audio_count < DIRECT_AUDIO_MAX;
         entry = directory.openNextFile(FILE_READ)) {
        if (!entry.isDirectory() && supported_audio_path(entry.path())) {
            std::snprintf(direct_audio_paths[direct_audio_count], PLAYER_PATH_LENGTH,
                          "%s", entry.path());
            ++direct_audio_count;
        }
        entry.close();
    }
    directory.close();
    for (uint16_t i = 0U; i < direct_audio_count; ++i) {
        for (uint16_t j = static_cast<uint16_t>(i + 1U); j < direct_audio_count; ++j) {
            if (strcasecmp(direct_audio_paths[i], direct_audio_paths[j]) > 0) {
                char temporary[PLAYER_PATH_LENGTH] = {};
                std::memcpy(temporary, direct_audio_paths[i], sizeof(temporary));
                std::memcpy(direct_audio_paths[i], direct_audio_paths[j], sizeof(temporary));
                std::memcpy(direct_audio_paths[j], temporary, sizeof(temporary));
            }
        }
    }
}

bool start_direct_track(uint16_t index) {
    if (index >= direct_audio_count) return false;
    const char *path = direct_audio_paths[index];
    File file = bsp_storage_fs().open(path, FILE_READ);
    const bool valid = file && !file.isDirectory();
    file.close();
    if (!valid || !supported_audio_path(path)) return false;
    const bool is_flac = ends_with_ignore_case(path, ".flac");
    if (is_flac && !audio_input_uses_psram) return false;
    if (is_flac) log_player_memory("before FLAC open");
    direct_audio_index = index;
    std::snprintf(current_path, sizeof(current_path), "%s", path);
    std::snprintf(status.file_name, sizeof(status.file_name), "%s", path_name(path));
    lyrics_service_clear();
    if (!lyrics_service_load(bsp_storage_fs(), path)) { /* optional */ }
    set_output_volume(PLAYER_VOLUME_MIN);
    if (!audio.connecttoFS(bsp_storage_fs(), path)) {
        status.state = PlayerState::Error;
        status.error = PlayerError::OpenFailed;
        publish(true);
        return false;
    }
    if (is_flac) log_player_memory("after FLAC open");
    track_started = true;
    eof_received = false;
    clear_spectrum();
    status.state = PlayerState::Playing;
    status.error = PlayerError::None;
    status.track_count = direct_audio_count;
    status.track_index = direct_audio_index;
    status.playlist_track_index = direct_audio_index;
    status.playlist_track_count = direct_audio_count;
    arm_first_pcm_start();
    publish(true);
    return true;
}

void publish(bool force) {
    const TickType_t now = xTaskGetTickCount();
    const uint32_t interval_ms =
        status.state != PlayerState::Playing
            ? STATUS_INTERVAL_MS
            : (visualization_active ? PLAYING_STATUS_INTERVAL_MS
                                    : BACKGROUND_PLAYING_STATUS_INTERVAL_MS);
    if (!force && ((now - last_status_tick) < pdMS_TO_TICKS(interval_ms))) {
        return;
    }
    last_status_tick = now;
    if (track_started) {
        status.elapsed_seconds = audio.getAudioCurrentTime();
        status.duration_seconds = audio.getAudioFileDuration();
    }
    ++status.version;
    task_publish_player_status(status);
}

void init_spectrum() {
    for (size_t index = 0; index < FFT_SIZE; ++index) {
        fft_window[index] = 0.5F -
                            0.5F * std::cos(2.0F * PI * index /
                                            static_cast<float>(FFT_SIZE - 1));
    }
    const esp_err_t result = dsps_fft2r_init_fc32(fft_table, FFT_SIZE);
    spectrum_ready = result == ESP_OK;
    if (!spectrum_ready) {
        Serial.printf("[SPECTRUM] ESP-DSP init failed: %d\n", result);
    }
}

void rebuild_band_map(uint32_t sample_rate) {
    if (sample_rate == 0 || sample_rate == mapped_sample_rate) {
        return;
    }
    mapped_sample_rate = sample_rate;
    const float nyquist = sample_rate * 0.5F;
    const float max_frequency = std::min(SPECTRUM_MAX_HZ, nyquist);
    const float bin_width = static_cast<float>(sample_rate) / FFT_SIZE;
    const uint16_t first_bin = std::max<uint16_t>(
        1U, std::min<uint16_t>(static_cast<uint16_t>(
                                     std::ceil(SPECTRUM_MIN_HZ / bin_width)),
                                 FFT_SIZE / 2U - PLAYER_SPECTRUM_BANDS));
    const uint16_t end_bin = std::max<uint16_t>(
        static_cast<uint16_t>(first_bin + PLAYER_SPECTRUM_BANDS),
        std::min<uint16_t>(static_cast<uint16_t>(
                               std::ceil(max_frequency / bin_width)),
                           FFT_SIZE / 2U));
    const uint16_t bin_count = static_cast<uint16_t>(end_bin - first_bin);

    for (size_t band = 0; band < PLAYER_SPECTRUM_BANDS; ++band) {
        band_start[band] = static_cast<uint16_t>(
            first_bin + (band * bin_count) / PLAYER_SPECTRUM_BANDS);
        band_end[band] = static_cast<uint16_t>(
            first_bin + ((band + 1U) * bin_count) / PLAYER_SPECTRUM_BANDS);
    }

    clear_spectrum();
    mapped_sample_rate = sample_rate;
}

void update_spectrum_levels(const float raw_levels[PLAYER_SPECTRUM_BANDS],
                            float frame_peak) {
    if (frame_peak > spectrum_peak_level) {
        spectrum_peak_level = frame_peak;
    } else {
        spectrum_peak_level = std::max(frame_peak,
                                       spectrum_peak_level * SPECTRUM_PEAK_DECAY);
    }
    spectrum_peak_level = std::max(spectrum_peak_level, SPECTRUM_MIN_PEAK);

    for (size_t band = 0; band < PLAYER_SPECTRUM_BANDS; ++band) {
        const float normalized = std::max(
            0.0F, std::min(raw_levels[band] / spectrum_peak_level, 1.0F));
        const uint8_t target = static_cast<uint8_t>(
            std::max(0, std::min(static_cast<int>(normalized * 255.0F + 0.5F), 255)));
        const uint8_t current = status.spectrum[band];
        if (target >= current) {
            status.spectrum[band] = target;
        } else {
            const uint8_t released = current > SPECTRUM_RELEASE_PER_FRAME
                                         ? current - SPECTRUM_RELEASE_PER_FRAME
                                         : 0U;
            status.spectrum[band] = std::max(target, released);
        }
    }
}

void analyze_spectrum_frame() {
    float mean = 0.0F;
    for (size_t index = 0; index < FFT_SIZE; ++index) {
        const size_t sample_index = (spectrum_write_index + index) % FFT_SIZE;
        mean += static_cast<float>(spectrum_samples[sample_index]) / 32768.0F;
    }
    mean /= FFT_SIZE;

    float rms_sum = 0.0F;
    for (size_t index = 0; index < FFT_SIZE; ++index) {
        const size_t sample_index = (spectrum_write_index + index) % FFT_SIZE;
        const float centered =
            static_cast<float>(spectrum_samples[sample_index]) / 32768.0F - mean;
        rms_sum += centered * centered;
        fft_data[index * 2U] = centered * fft_window[index];
        fft_data[index * 2U + 1U] = 0.0F;
    }

    float raw_levels[PLAYER_SPECTRUM_BANDS] = {};
    const float rms = std::sqrt(rms_sum / FFT_SIZE);
    if (rms >= SPECTRUM_SILENCE_RMS &&
        dsps_fft2r_fc32(fft_data, FFT_SIZE) == ESP_OK &&
        dsps_bit_rev_fc32(fft_data, FFT_SIZE) == ESP_OK) {
        float frame_peak = 0.0F;
        for (size_t band = 0; band < PLAYER_SPECTRUM_BANDS; ++band) {
            float energy = 0.0F;
            const uint16_t count = static_cast<uint16_t>(band_end[band] - band_start[band]);
            for (uint16_t bin = band_start[band]; bin < band_end[band]; ++bin) {
                const float real = fft_data[bin * 2U];
                const float imaginary = fft_data[bin * 2U + 1U];
                energy += real * real + imaginary * imaginary;
            }
            raw_levels[band] = 20.0F * std::log10(
                1.0F + std::sqrt(energy / count + SPECTRUM_ENERGY_EPS) *
                            SPECTRUM_LOG_GAIN);
            frame_peak = std::max(frame_peak, raw_levels[band]);
        }
        update_spectrum_levels(raw_levels, frame_peak);
        return;
    }

    update_spectrum_levels(raw_levels, 0.0F);
}

void analyze_pcm(int16_t *buffer, uint16_t frame_count) {
    if (!visualization_active || !spectrum_ready || buffer == nullptr || frame_count == 0U ||
        status.state != PlayerState::Playing) {
        return;
    }

    const uint8_t channels = std::max<uint8_t>(1, audio.getChannels());
    const uint32_t sample_rate = audio.getSampleRate();
    rebuild_band_map(sample_rate);
    if (mapped_sample_rate == 0) {
        return;
    }

    for (size_t index = 0; index < frame_count; ++index) {
        int32_t mono = buffer[index * channels];
        if (channels > 1) {
            mono = (mono + buffer[index * channels + 1]) / 2;
        }
        spectrum_samples[spectrum_write_index] = static_cast<int16_t>(mono);
        spectrum_write_index = (spectrum_write_index + 1U) % FFT_SIZE;
        spectrum_sample_count = std::min(spectrum_sample_count + 1U, FFT_SIZE);
    }

    const TickType_t now = xTaskGetTickCount();
    if (spectrum_sample_count < FFT_SIZE ||
        (now - last_spectrum_tick) < pdMS_TO_TICKS(SPECTRUM_INTERVAL_MS)) {
        return;
    }
    last_spectrum_tick = now;
    analyze_spectrum_frame();
}

void build_shuffle(uint16_t current_index) {
    shuffle_count = status.playlist_track_count;
    shuffle_cursor = 0;
    if (shuffle_count == 0) {
        return;
    }

    shuffle_order[0] = std::min<uint16_t>(current_index, shuffle_count - 1);
    uint16_t write_index = 1;
    for (uint16_t index = 0; index < shuffle_count; ++index) {
        if (index != shuffle_order[0]) {
            shuffle_order[write_index++] = index;
        }
    }
    for (uint16_t index = shuffle_count; index > 2; --index) {
        const uint16_t selected = static_cast<uint16_t>(1 + esp_random() % (index - 1));
        std::swap(shuffle_order[index - 1], shuffle_order[selected]);
    }
}

void select_track(uint16_t index) {
    uint16_t global_index = 0U;
    char path[PLAYER_PATH_LENGTH] = {};
    if (!music_library_playlist_track_get(status.playlist_index, index,
                                          &global_index, path, sizeof(path),
                                          status.file_name,
                                          sizeof(status.file_name))) {
        return;
    }
    status.track_index = global_index;
    status.playlist_track_index = index;
    status.elapsed_seconds = 0;
    status.duration_seconds = 0;
}

bool start_track_once(uint16_t index) {
    char path[PLAYER_PATH_LENGTH] = {};
    char name[PLAYER_NAME_LENGTH] = {};
    uint16_t global_index = 0U;
    lyrics_service_clear();
    if (!sd_ready) {
        status.state = PlayerState::NoSd;
        status.error = PlayerError::SdUnavailable;
        clear_spectrum();
        publish(true);
        return false;
    }
    if (!codec_ready) {
        status.state = PlayerState::Error;
        status.error = PlayerError::CodecUnavailable;
        clear_spectrum();
        publish(true);
        return false;
    }
    if (!music_library_playlist_track_get(status.playlist_index, index,
                                          &global_index, path, sizeof(path),
                                          name, sizeof(name))) {
        status.state = PlayerState::Error;
        status.error = PlayerError::TrackOutOfRange;
        clear_spectrum();
        publish(true);
        return false;
    }

    eof_received = false;
    clear_weather_recovery();
    clear_spectrum();
    status.track_index = global_index;
    status.playlist_track_index = index;
    std::snprintf(status.file_name, sizeof(status.file_name), "%s", name);
    std::snprintf(current_path, sizeof(current_path), "%s", path);
    const bool is_flac = ends_with_ignore_case(path, ".flac");
    if (is_flac && !audio_input_uses_psram) {
        track_started = false;
        status.state = PlayerState::Error;
        status.error = PlayerError::OpenFailed;
        Serial.printf("[PLAYER] skipped FLAC without PSRAM input buffer: %s\n", path);
        return false;
    }
    if (is_flac) log_player_memory("before FLAC open");

    (void)lyrics_service_load(bsp_storage_fs(), path);
    set_output_volume(PLAYER_VOLUME_MIN);
    if (!audio.connecttoFS(bsp_storage_fs(), path)) {
        track_started = false;
        status.state = PlayerState::Error;
        status.error = PlayerError::OpenFailed;
        Serial.printf("[PLAYER] failed to open %s\n", path);
        return false;
    }
    if (is_flac) log_player_memory("after FLAC open");

    track_started = true;
    status.elapsed_seconds = 0;
    status.duration_seconds = 0;
    status.state = PlayerState::Playing;
    status.error = PlayerError::None;
    arm_first_pcm_start();
    Serial.printf("[PLAYER] playing %s\n", path);
    publish(true);
    return true;
}

bool restart_current_track(uint32_t resume_file_pos) {
    if (!sd_ready || !codec_ready || current_path[0] == '\0') return false;
    eof_received = false;
    clear_spectrum();
    set_output_volume(PLAYER_VOLUME_MIN);
    if (!audio.connecttoFS(bsp_storage_fs(), current_path, resume_file_pos)) {
        track_started = false;
        status.state = PlayerState::Error;
        status.error = PlayerError::OpenFailed;
        Serial.printf("[PLAYER] weather recovery reopen failed pos=%lu path=%s\n",
                      static_cast<unsigned long>(resume_file_pos), current_path);
        publish(true);
        return false;
    }
    track_started = true;
    status.state = PlayerState::Playing;
    status.error = PlayerError::None;
    arm_first_pcm_start();
    Serial.printf("[PLAYER] weather recovery resumed pos=%lu path=%s\n",
                  static_cast<unsigned long>(resume_file_pos), current_path);
    publish(true);
    return true;
}

void set_no_playable_tracks() {
    eof_received = false;
    track_started = false;
    clear_weather_recovery();
    lyrics_service_clear();
    status.elapsed_seconds = 0U;
    status.duration_seconds = 0U;
    status.state = PlayerState::Error;
    status.error = PlayerError::NoPlayableTracks;
    clear_spectrum();
    Serial.println("[PLAYER] no playable tracks after one library pass");
    post_music_feedback(true, "NO PLAYABLE TRACKS");
    publish(true);
}

bool start_track_with_fallback(uint16_t index, int direction = 1,
                               bool reset_attempts = true) {
    last_start_skipped = false;
    if (status.playlist_track_count == 0U) return false;
    if (reset_attempts) reset_track_attempts();

    const int step = direction < 0 ? -1 : 1;
    uint16_t candidate = index;
    bool skipped = !reset_attempts;
    for (uint16_t checked = 0U; checked < status.playlist_track_count; ++checked) {
        if (track_was_attempted(candidate)) {
            const int count = status.playlist_track_count;
            candidate = static_cast<uint16_t>((candidate + count + step) % count);
            continue;
        }
        mark_track_attempted(candidate);
        if (start_track_once(candidate)) {
            if (skipped) {
                last_start_skipped = true;
                if (!skip_feedback_posted_in_pass) {
                    skip_feedback_posted_in_pass = true;
                    post_music_feedback(true, "SKIPPED UNPLAYABLE FILE");
                }
            }
            return true;
        }
        if (status.error != PlayerError::OpenFailed) return false;
        skipped = true;
        const int count = status.playlist_track_count;
        candidate = static_cast<uint16_t>((candidate + count + step) % count);
    }

    set_no_playable_tracks();
    return false;
}

void rescan_library(bool keep_stopped = false) {
    clear_direct_audio();
    track_started = false;
    eof_received = false;
    clear_weather_recovery();
    lyrics_service_clear();
    current_path[0] = '\0';
    status.elapsed_seconds = 0;
    status.duration_seconds = 0;
    status.sleep_timer_remaining_seconds = 0U;
    status.error = PlayerError::None;
    reset_track_attempts();
    clear_spectrum();

    xEventGroupClearBits(HardwareEventGroup, HW_EVENT_LIBRARY_READY);
    sd_ready = bsp_storage_available() || bsp_storage_init();
    if (sd_ready) xEventGroupSetBits(HardwareEventGroup, HW_EVENT_SD_READY);
    else xEventGroupClearBits(HardwareEventGroup, HW_EVENT_SD_READY);
    if (!sd_ready) {
        status.track_count = 0;
        status.library_version = 0U;
        status.playlist_index = 0U;
        status.playlist_track_index = 0U;
        status.playlist_track_count = 0U;
        status.file_name[0] = '\0';
        status.state = PlayerState::NoSd;
        status.error = PlayerError::SdUnavailable;
        build_shuffle(0);
        publish(true);
        return;
    }

    music_library_scan(bsp_storage_fs());
    log_player_memory("after library scan");
    status.library_version = music_library_version();
    status.track_count = static_cast<uint16_t>(music_library_count());
    status.playlist_index = 0U;
    status.playlist_track_index = 0U;
    status.playlist_track_count = status.track_count;
    if (status.track_count == 0) {
        status.track_index = 0;
        status.file_name[0] = '\0';
        status.state = PlayerState::Empty;
        status.error = PlayerError::EmptyLibrary;
    } else {
        select_track(0);
        status.state = keep_stopped ? PlayerState::Stopped
                                    : (codec_ready ? PlayerState::Ready : PlayerState::Error);
        status.error = codec_ready ? PlayerError::None : PlayerError::CodecUnavailable;
        xEventGroupSetBits(HardwareEventGroup, HW_EVENT_LIBRARY_READY);
    }
    build_shuffle(status.playlist_track_index);
    Serial.printf("[PLAYER] scan complete, %u track(s), %u playlist(s)\n",
                  status.track_count,
                  static_cast<unsigned>(music_library_playlist_count()));
    publish(true);
}

void stop_for_storage() {
    eof_received = false;
    track_started = false;
    clear_weather_recovery();
    lyrics_service_clear();
    current_path[0] = '\0';
    status.elapsed_seconds = 0U;
    status.duration_seconds = 0U;
    status.sleep_timer_remaining_seconds = 0U;
    status.state = status.track_count == 0U ? PlayerState::Empty : PlayerState::Stopped;
    status.error = status.track_count == 0U ? PlayerError::EmptyLibrary : PlayerError::None;
    clear_spectrum();
    Serial.println("[PLAYER] stopped for storage access");
    publish(true);
}

bool move_shuffle(int direction, uint16_t *index) {
    if (index == nullptr || status.playlist_track_count == 0) {
        return false;
    }
    if (shuffle_count != status.playlist_track_count ||
        shuffle_order[shuffle_cursor] != status.playlist_track_index) {
        build_shuffle(status.playlist_track_index);
    }
    if (status.playlist_track_count == 1) {
        *index = status.playlist_track_index;
        return true;
    }
    if (direction < 0) {
        if (shuffle_cursor == 0) {
            return false;
        }
        --shuffle_cursor;
    } else if (shuffle_cursor + 1 < shuffle_count) {
        ++shuffle_cursor;
    } else {
        build_shuffle(status.playlist_track_index);
        shuffle_cursor = 1;
    }
    *index = shuffle_order[shuffle_cursor];
    return true;
}

bool move_track(int direction, bool play, bool automatic = false,
                bool current_failed = false,
                uint16_t *target_playlist_track_index = nullptr,
                bool preserve_eof_tail = false) {
    if (status.playlist_track_count == 0) return false;

    uint16_t index = status.playlist_track_index;
    if (current_failed) {
        const int count = status.playlist_track_count;
        index = static_cast<uint16_t>((status.playlist_track_index + count + direction) % count);
    } else if (automatic && status.playback_mode == PlaybackMode::RepeatOne) {
        index = status.playlist_track_index;
    } else if (status.playback_mode == PlaybackMode::Shuffle) {
        if (!move_shuffle(direction, &index)) {
            return false;
        }
    } else {
        const int count = status.playlist_track_count;
        index = static_cast<uint16_t>((status.playlist_track_index + count + direction) % count);
    }

    if (target_playlist_track_index != nullptr) {
        *target_playlist_track_index = index;
    }

    if (play || track_started) {
        PendingTransition transition = {};
        transition.type = TransitionType::StartTrack;
        transition.track_index = index;
        transition.direction = direction;
        transition.reset_attempts = !current_failed;
        if (preserve_eof_tail) request_eof_transition(transition);
        else request_transition(transition);
        return true;
    }
    select_track(index);
    publish(true);
    return true;
}

bool move_direct_track(int direction, bool preserve_eof_tail = false) {
    if (!direct_audio_mode || direct_audio_count == 0U) return false;
    const uint16_t next = static_cast<uint16_t>((static_cast<int>(direct_audio_index) +
        direct_audio_count + direction) % direct_audio_count);
    PendingTransition transition = {};
    transition.type = TransitionType::StartDirectTrack;
    transition.track_index = next;
    if (preserve_eof_tail) request_eof_transition(transition);
    else request_transition(transition);
    return true;
}

void handle_command(const PlayerCommand &command) {
    last_start_skipped = false;
    switch (command.type) {
        case PlayerCommandType::PlaySelected:
        {
            size_t playlist_track_count = 0U;
            const bool playlist_valid = music_library_playlist_get(
                command.playlist_index, nullptr, 0U, &playlist_track_count);
            if (playlist_valid &&
                command.playlist_track_index < playlist_track_count) {
                clear_direct_audio();
                status.track_count = static_cast<uint16_t>(music_library_count());
                status.playlist_index = command.playlist_index;
                status.playlist_track_index = command.playlist_track_index;
                status.playlist_track_count =
                    static_cast<uint16_t>(playlist_track_count);
                const uint16_t index = command.playlist_track_index;
                PendingTransition transition = {};
                transition.type = TransitionType::StartTrack;
                transition.track_index = index;
                request_transition(transition);
                if (status.playback_mode == PlaybackMode::Shuffle) {
                    build_shuffle(status.playlist_track_index);
                }
            } else {
                status.state = PlayerState::Error;
                status.error = PlayerError::TrackOutOfRange;
                clear_spectrum();
                publish(true);
            }
            break;
        }
        case PlayerCommandType::Toggle:
        {
            bool succeeded = false;
            if (status.state == PlayerState::Playing) {
                PendingTransition transition = {};
                transition.type = TransitionType::Pause;
                request_transition(transition);
                succeeded = true;
            } else if (status.state == PlayerState::Paused) {
                if (set_codec_output_muted(true) && audio.pauseResume()) {
                    status.state = PlayerState::Playing;
                    arm_first_pcm_start();
                    publish(true);
                    succeeded = true;
                }
            } else if (status.track_count > 0) {
                PendingTransition transition = {};
                transition.type = direct_audio_mode ? TransitionType::StartDirectTrack :
                                                     TransitionType::StartTrack;
                transition.track_index = status.playlist_track_index;
                request_transition(transition);
                succeeded = true;
            }
            if (command.show_feedback) {
                if (succeeded && !last_start_skipped) {
                    post_music_feedback(true, status.state == PlayerState::Paused
                                                  ? "PAUSED" : "PLAYING");
                } else if (status.track_count == 0) {
                    post_music_feedback(true, "NO PLAYABLE TRACKS");
                } else if (status.error == PlayerError::None) {
                    post_music_feedback(true, status.state == PlayerState::Playing
                                                  ? "PAUSE FAILED" : "PLAY FAILED");
                }
            }
            break;
        }
        case PlayerCommandType::Play:
        {
            bool succeeded = false;
            if (status.state == PlayerState::Paused) {
                if (set_codec_output_muted(true) && audio.pauseResume()) {
                    status.state = PlayerState::Playing;
                    arm_first_pcm_start();
                    publish(true);
                    succeeded = true;
                }
            } else if (status.track_count > 0) {
                PendingTransition transition = {};
                transition.type = direct_audio_mode ? TransitionType::StartDirectTrack :
                                                     TransitionType::StartTrack;
                transition.track_index = status.playlist_track_index;
                request_transition(transition);
                succeeded = true;
            }
            if (command.show_feedback) {
                if (succeeded && !last_start_skipped) post_music_feedback(true, "PLAYING");
                else if (status.track_count == 0) post_music_feedback(true, "NO PLAYABLE TRACKS");
                else if (status.error == PlayerError::None) post_music_feedback(true, "PLAY FAILED");
            }
            break;
        }
        case PlayerCommandType::Pause:
        {
            bool succeeded = false;
            if (status.state == PlayerState::Playing) {
                PendingTransition transition = {};
                transition.type = TransitionType::Pause;
                request_transition(transition);
                succeeded = true;
            }
            if (command.show_feedback) {
                post_music_feedback(true, succeeded ? "PAUSED" : "PAUSE FAILED");
            }
            break;
        }
        case PlayerCommandType::Previous:
        {
            uint16_t target_index = status.playlist_track_index;
            const bool succeeded = direct_audio_mode ? move_direct_track(-1) :
                move_track(-1, true, false, false, &target_index);
            if (command.show_feedback) {
                if (succeeded && !last_start_skipped) {
                    post_track_feedback(true, "PREVIOUS", target_index);
                }
                else if (status.track_count == 0) post_music_feedback(true, "NO PLAYABLE TRACKS");
                else if (status.error == PlayerError::None) post_music_feedback(true, "PREVIOUS FAILED");
            }
            break;
        }
        case PlayerCommandType::Next:
        {
            uint16_t target_index = status.playlist_track_index;
            const bool succeeded = direct_audio_mode ? move_direct_track(1) :
                move_track(1, true, false, false, &target_index);
            if (command.show_feedback) {
                if (succeeded && !last_start_skipped) {
                    post_track_feedback(true, "NEXT", target_index);
                }
                else if (status.track_count == 0) post_music_feedback(true, "NO PLAYABLE TRACKS");
                else if (status.error == PlayerError::None) post_music_feedback(true, "NEXT FAILED");
            }
            break;
        }
        case PlayerCommandType::SetVolume:
            status.volume = constrain(command.value, PLAYER_VOLUME_MIN, PLAYER_VOLUME_MAX);
            apply_target_volume();
            persist_runtime_audio_settings();
            publish(true);
            post_volume_feedback(command.show_feedback, 0);
            break;
        case PlayerCommandType::ChangeVolume:
            status.volume = constrain(static_cast<int>(status.volume) + command.value,
                                      PLAYER_VOLUME_MIN, PLAYER_VOLUME_MAX);
            apply_target_volume();
            persist_runtime_audio_settings();
            publish(true);
            post_volume_feedback(command.show_feedback, command.value);
            break;
        case PlayerCommandType::CyclePlaybackMode:
            status.playback_mode = static_cast<PlaybackMode>(
                (static_cast<uint8_t>(status.playback_mode) + 1U) % 3U);
            if (status.playback_mode == PlaybackMode::Shuffle) {
                build_shuffle(status.playlist_track_index);
            }
            persist_runtime_audio_settings();
            publish(true);
            break;
        case PlayerCommandType::ApplyAudioSettings:
            apply_audio_settings(command.audio_settings,
                                 command.persist_audio_settings,
                                 command.restart_sleep_timer);
            break;
        case PlayerCommandType::StopForStorage:
        {
            PendingTransition transition = {};
            transition.type = TransitionType::StopForStorage;
            request_transition(transition);
            break;
        }
        case PlayerCommandType::RefreshLibraryStopped:
        {
            PendingTransition transition = {};
            transition.type = TransitionType::Rescan;
            transition.keep_stopped = true;
            request_transition(transition);
            break;
        }
        case PlayerCommandType::Rescan:
        {
            PendingTransition transition = {};
            transition.type = TransitionType::Rescan;
            request_transition(transition);
            break;
        }
        case PlayerCommandType::PlayPath:
        {
            if (!sd_ready || command.path[0] != '/' || !supported_audio_path(command.path)) {
                status.state = PlayerState::Error;
                status.error = PlayerError::OpenFailed;
                publish(true);
                break;
            }
            char directory[PLAYER_PATH_LENGTH] = {};
            std::snprintf(directory, sizeof(directory), "%s", command.path);
            char *slash = std::strrchr(directory, '/');
            if (slash == nullptr) break;
            if (slash == directory) directory[1] = '\0'; else *slash = '\0';
            scan_direct_audio(directory);
            for (uint16_t index = 0U; index < direct_audio_count; ++index) {
                if (std::strcmp(direct_audio_paths[index], command.path) == 0) {
                    direct_audio_mode = true;
                    PendingTransition transition = {};
                    transition.type = TransitionType::StartDirectTrack;
                    transition.track_index = index;
                    request_transition(transition);
                    break;
                }
            }
            if (!direct_audio_mode) {
                status.state = PlayerState::Error;
                status.error = PlayerError::OpenFailed;
                publish(true);
            }
            break;
        }
    }
}

void stop_audio_pipeline() {
    const bool was_flac = ends_with_ignore_case(current_path, ".flac");
    set_output_volume(PLAYER_VOLUME_MIN);
    volume_fade.mode = FadeMode::None;
    waiting_for_first_pcm = false;
    first_pcm_received = false;
    (void)set_codec_output_muted(true);
    if (audio.isRunning() || track_started) {
        audio.stopSong();
    }
    (void)set_playback_route(BspAudioPlaybackRoute::Off);
    eof_received = false;
    track_started = false;
    clear_weather_recovery();
    lyrics_service_clear();
    clear_spectrum();
    if (was_flac) log_player_memory("after FLAC stop");
}

void finish_track_and_advance() {
    const uint32_t elapsed = audio.getAudioCurrentTime();
    const uint32_t duration = audio.getAudioFileDuration();
    status.error = PlayerError::None;
    Serial.printf("[PLAYER] EOF for track %u elapsed=%lu duration=%lu, trying next\n",
                  static_cast<unsigned>(status.track_index),
                  static_cast<unsigned long>(elapsed),
                  static_cast<unsigned long>(duration));
    const bool queued = direct_audio_mode ? move_direct_track(1, true) :
        move_track(1, true, true, false, nullptr, true);
    if (!queued) {
        stop_audio_pipeline();
        status.state = PlayerState::Error;
        status.error = PlayerError::NoPlayableTracks;
        publish(true);
    }
}

void finish_sleep_stop() {
    status.elapsed_seconds = 0U;
    status.duration_seconds = 0U;
    status.state = PlayerState::Stopped;
    status.error = PlayerError::None;
    Serial.println("[PLAYER] sleep timer expired, playback stopped");
    publish(true);
}

void service_transition() {
    const bool fade_completed = service_volume_fade();
    if (!transition_pending()) return;

    const uint32_t now = millis();
    switch (transition_phase) {
        case TransitionPhase::FadeOut:
            if (volume_fade.mode != FadeMode::None && !fade_completed) return;
            if (!set_codec_output_muted(true)) return;
            transition_phase = TransitionPhase::CodecSettle;
            transition_deadline_ms = now + CODEC_MUTE_SETTLE_MS;
            return;
        case TransitionPhase::EofDrain:
            if (!codec_output_muted && deadline_reached(now, eof_mute_at_ms)) {
                if (!set_codec_output_muted(true)) return;
                if (deadline_reached(now, transition_deadline_ms)) {
                    transition_phase = TransitionPhase::CodecSettle;
                    transition_deadline_ms = now + CODEC_MUTE_SETTLE_MS;
                    return;
                }
            }
            if (!deadline_reached(now, transition_deadline_ms)) return;
            if (!set_codec_output_muted(true)) return;
            Serial.println("[PLAYER] EOF tail drained, switching track");
            break;
        case TransitionPhase::CodecSettle:
            if (!deadline_reached(now, transition_deadline_ms)) return;
            break;
        case TransitionPhase::None:
        default:
            if (!set_codec_output_muted(true)) return;
            break;
    }

    const PendingTransition transition = pending_transition;
    pending_transition = {};
    transition_phase = TransitionPhase::None;
    transition_deadline_ms = 0U;
    eof_mute_at_ms = 0U;
    switch (transition.type) {
        case TransitionType::StartTrack:
            stop_audio_pipeline();
            (void)start_track_with_fallback(transition.track_index,
                                            transition.direction,
                                            transition.reset_attempts);
            break;
        case TransitionType::Pause:
            if (status.state == PlayerState::Playing && audio.isRunning() &&
                audio.pauseResume()) {
                (void)set_playback_route(BspAudioPlaybackRoute::Off);
                status.state = PlayerState::Paused;
                clear_spectrum();
                publish(true);
            }
            break;
        case TransitionType::StopForStorage:
            stop_audio_pipeline();
            stop_for_storage();
            break;
        case TransitionType::Rescan:
            stop_audio_pipeline();
            rescan_library(transition.keep_stopped);
            break;
        case TransitionType::SleepStop:
            stop_audio_pipeline();
            finish_sleep_stop();
            break;
        case TransitionType::RestartCurrentTrack:
            stop_audio_pipeline();
            (void)restart_current_track(transition.resume_file_pos);
            break;
        case TransitionType::StartDirectTrack:
            stop_audio_pipeline();
            (void)start_direct_track(transition.track_index);
            break;
        case TransitionType::None:
        default:
            break;
    }
}

void service_started_audio() {
    if (!waiting_for_first_pcm || !first_pcm_received ||
        status.state != PlayerState::Playing || !track_started) {
        return;
    }
    if (!set_playback_route(active_playback_route())) return;

    waiting_for_first_pcm = false;
    first_pcm_received = false;
    begin_fade_in();
    Serial.printf("[PLAYER] first PCM queued, fade in %lu ms\n",
                  static_cast<unsigned long>(VOLUME_FADE_IN_MS));
}
}

void audio_process_extern(int16_t *buffer, uint16_t length, bool *continue_i2s) {
    if (continue_i2s != nullptr) {
        *continue_i2s = true;
    }
    analyze_pcm(buffer, length);
    if (waiting_for_first_pcm && buffer != nullptr && length > 0U) {
        first_pcm_received = true;
    }
}

void audio_eof_mp3(const char *info) {
    (void)info;
    eof_received = true;
}

void audio_info(const char *info) {
    Serial.printf("[AUDIO] %s\n", info == nullptr ? "" : info);
    if (info != nullptr && std::strstr(info, "FLAC decode error") != nullptr) {
        Serial.printf("[PLAYER] FLAC decode error path=%s\n", current_path);
        log_player_memory("FLAC decode error");
    }
}

void player_task(void *parameter) {
    (void)parameter;
    direct_audio_paths = static_cast<char (*)[PLAYER_PATH_LENGTH]>(
        heap_caps_calloc(DIRECT_AUDIO_MAX, PLAYER_PATH_LENGTH,
                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (direct_audio_paths == nullptr) {
        Serial.println("[PLAYER] direct audio path buffer allocation failed");
    }
    audio.setBufsize(-1, AUDIO_PSRAM_BUFFER_BYTES);
    log_player_memory("before audio input buffer");
    const bool audio_input_ready = audio.initInputBuffer();
    audio_input_uses_psram = audio.inputBufferUsesPSRAM();
    Serial.printf("[PLAYER] audio input buffer request=%d bytes ready=%s memory=%s\n",
                  AUDIO_PSRAM_BUFFER_BYTES,
                  audio_input_ready ? "yes" : "no",
                  audio_input_uses_psram ? "PSRAM" : "internal");
    log_player_memory("after audio input buffer");

    audio_settings_init();
    const AudioSettings saved_audio_settings = audio_settings_get();
    std::memset(&status, 0, sizeof(status));
    status.state = PlayerState::Initializing;
    status.volume = saved_audio_settings.volume;
    status.playback_mode = saved_audio_settings.playback_mode;
    status.amplifier_enabled = saved_audio_settings.amplifier_enabled;
    status.bass_db = saved_audio_settings.bass_db;
    status.treble_db = saved_audio_settings.treble_db;
    status.surround_depth = saved_audio_settings.surround_depth;
    status.sleep_timer_min = saved_audio_settings.sleep_timer_min;
    status.sleep_timer_remaining_seconds = 0U;
    last_sleep_timer_ms = millis();
    init_spectrum();
    publish(true);

    xEventGroupWaitBits(HardwareEventGroup, HW_EVENT_INIT_DONE, pdFALSE, pdTRUE, portMAX_DELAY);
    const EventBits_t bits = xEventGroupGetBits(HardwareEventGroup);
    sd_ready = (bits & HW_EVENT_SD_READY) != 0;
    codec_ready = (bits & HW_EVENT_CODEC_READY) != 0;
    if (codec_ready) {
        i2s_ready = bsp_audio_configure_i2s(audio);
        if (!i2s_ready) codec_ready = false;
        codec_output_muted = i2s_ready;
    }
    set_output_volume(PLAYER_VOLUME_MIN);
    rescan_library();

    for (;;) {
        PlayerCommand command = {};
        while (xQueueReceive(PlayerCommandQueue, &command, 0) == pdTRUE) {
            handle_command(command);
        }

        service_sleep_timer();
        service_transition();
        service_visualization_state();

        if (status.state == PlayerState::Playing) {
            audio.loop();
            service_started_audio();
            if (!transition_pending() && eof_received) {
                finish_track_and_advance();
            } else if (!transition_pending() && track_started && !audio.isRunning()) {
                const bool weather_busy = weather_sync_is_busy();
                if (weather_busy || weather_recovery_pending) {
                    const uint32_t now = millis();
                    if (!weather_recovery_pending) {
                        weather_recovery_pending = true;
                        weather_recovery_started_ms = now;
                        weather_recovery_file_pos = audio.getFilePos();
                        clear_spectrum();
                        Serial.printf("[PLAYER] decode paused during weather sync pos=%lu\n",
                                      static_cast<unsigned long>(weather_recovery_file_pos));
                        publish(true);
                    }
                    if (weather_busy &&
                        static_cast<uint32_t>(now - weather_recovery_started_ms) <
                        WEATHER_RECOVERY_GRACE_MS) {
                        vTaskDelay(pdMS_TO_TICKS(20));
                        continue;
                    }
                    const uint32_t resume_pos = weather_recovery_file_pos;
                    clear_weather_recovery();
                    if (resume_pos != 0U) {
                        PendingTransition transition = {};
                        transition.type = TransitionType::RestartCurrentTrack;
                        transition.resume_file_pos = resume_pos;
                        request_transition(transition);
                        continue;
                    }
                }
                stop_audio_pipeline();
                status.error = PlayerError::DecodeStopped;
                Serial.printf("[PLAYER] decode stopped for track %u, trying next\n",
                              static_cast<unsigned>(status.track_index));
                if (ends_with_ignore_case(current_path, ".flac")) {
                    Serial.printf("[PLAYER] FLAC decode stopped path=%s\n", current_path);
                    log_player_memory("FLAC decode stopped");
                }
                move_track(1, true, true, true);
            }
            if (audio.isRunning()) clear_weather_recovery();
        }
        if (status.state == PlayerState::Playing) {
            publish(false);
        }
        vTaskDelay(status.state == PlayerState::Playing ? 1 : pdMS_TO_TICKS(10));
    }
}
