#include <Arduino.h>
#include <freertos/task.h>

#include "app/settings_app.h"
#include "bsp/bsp_display.h"
#include "gui/page_manager.h"
#include "gui/egui_port.h"
#include "gui/screens/ui_music_page.h"
#include "gui/ui_heiti_font.h"
#include "gui/ui.h"
#include "task/task_system.h"
#include "app_egui_config.h"

namespace {
constexpr uint32_t GUI_POLL_WARN_US = 250000U;
constexpr uint32_t GUI_POLL_LOG_INTERVAL_MS = 1000U;

void update_player_visualization(bool display_sleeping) {
    const bool active = !display_sleeping &&
                        gui_page_current() == UiPage::Music &&
                        ui_music_page_visualization_visible();
    task_set_player_visualization_active(active);
}
}

void gui_task(void *parameter) {
    (void)parameter;
    xEventGroupWaitBits(HardwareEventGroup, HW_EVENT_DISPLAY_READY,
                        pdFALSE, pdTRUE, portMAX_DELAY);
    if (!egui_port_start()) {
        Serial.println("[GUI] failed to start EGUI");
        vTaskDelete(nullptr);
    }

    uint32_t last_input_ms = millis();
    uint32_t last_slow_poll_log_ms = 0U;
    uint32_t last_perf_log_ms = 0U;
    uint32_t perf_samples = 0U;
    uint32_t service_us_sum = 0U;
    uint32_t render_us_sum = 0U;
    uint32_t poll_us_sum = 0U;
    uint32_t service_us_max = 0U;
    uint32_t render_us_max = 0U;
    uint32_t poll_us_max = 0U;
    uint32_t poll_count = 0U;
#if PROJECT_TASK_STACK_DEBUG
    uint32_t last_stack_log_ms = 0U;
#endif
    bool display_sleeping = false;
    update_player_visualization(false);
    for (;;) {
        KeyEvent event = {};
        while (xQueueReceive(GuiKeyQueue, &event, 0) == pdTRUE) {
            last_input_ms = millis();
            if (display_sleeping) {
                bsp_display_set_sleeping(false);
                display_sleeping = false;
                egui_core_force_refresh(egui_port_core());
            }
            gui_page_handle_key(event);
        }

        PlayerStatus status = {};
        if (xQueueReceive(PlayerStatusQueue, &status, 0) == pdTRUE) {
            gui_page_update_status(status);
        }

        uint32_t service_us = 0U;
        uint32_t render_us = 0U;
        uint32_t poll_us = 0U;
        uint32_t poll_finished_ms = millis();
        if (!display_sleeping) {
#if !MONO1_SELFTEST_ENABLE
            ui_music_page_cache_service();
#endif
            uint32_t stage_started_us = micros();
            gui_page_service();
            service_us = micros() - stage_started_us;
            stage_started_us = micros();
            gui_page_render();
            render_us = micros() - stage_started_us;
            stage_started_us = micros();
            egui_port_poll();
            poll_us = micros() - stage_started_us;
            poll_finished_ms = millis();
        } else {
            // Consume notifications promptly without rendering to a sleeping panel.
            gui_page_service();
        }
#if PROJECT_TASK_STACK_DEBUG
        if (poll_finished_ms - last_stack_log_ms >= 5000U) {
            last_stack_log_ms = poll_finished_ms;
            Serial.printf("[STACK] GUI free=%u bytes\n",
                          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        }
#endif
#if !MONO1_SELFTEST_ENABLE
        if (poll_us >= GUI_POLL_WARN_US &&
            (last_slow_poll_log_ms == 0U ||
             poll_finished_ms - last_slow_poll_log_ms >= GUI_POLL_LOG_INTERVAL_MS)) {
            last_slow_poll_log_ms = poll_finished_ms;
            ui_heiti_font_log_cache_stats(poll_us / 1000U);
        }
#endif

        if (!display_sleeping) {
            ++perf_samples;
            ++poll_count;
            service_us_sum += service_us;
            render_us_sum += render_us;
            poll_us_sum += poll_us;
            if (service_us > service_us_max) service_us_max = service_us;
            if (render_us > render_us_max) render_us_max = render_us;
            if (poll_us > poll_us_max) poll_us_max = poll_us;
        }
        if (last_perf_log_ms == 0U ||
            poll_finished_ms - last_perf_log_ms >= 1000U) {
            const uint32_t elapsed_ms = last_perf_log_ms == 0U
                                            ? 1000U
                                            : poll_finished_ms - last_perf_log_ms;
            last_perf_log_ms = poll_finished_ms;
            if (perf_samples != 0U) {
                const uint32_t service_avg_us = service_us_sum / perf_samples;
                const uint32_t render_avg_us = render_us_sum / perf_samples;
                const uint32_t poll_avg_us = poll_us_sum / perf_samples;
                const uint32_t polls_per_second = (poll_count * 1000U) / elapsed_ms;
                Serial.printf("[GUI][PERF] polls/s=%lu service_us=%lu/%lu page_render_us=%lu/%lu egui_poll_us=%lu/%lu heap=%lu min_heap=%lu\n",
                              static_cast<unsigned long>(polls_per_second),
                              static_cast<unsigned long>(service_avg_us),
                              static_cast<unsigned long>(service_us_max),
                              static_cast<unsigned long>(render_avg_us),
                              static_cast<unsigned long>(render_us_max),
                              static_cast<unsigned long>(poll_avg_us),
                              static_cast<unsigned long>(poll_us_max),
                              static_cast<unsigned long>(ESP.getFreeHeap()),
                              static_cast<unsigned long>(ESP.getMinFreeHeap()));
            }
            perf_samples = poll_count = 0U;
            service_us_sum = render_us_sum = poll_us_sum = 0U;
            service_us_max = render_us_max = poll_us_max = 0U;
        }

#if !MONO1_SELFTEST_ENABLE
        const AppSettings settings = settings_app_get();
        if (!display_sleeping && settings.screen_idle_min != 0U &&
            millis() - last_input_ms >= static_cast<uint32_t>(settings.screen_idle_min) * 60000UL) {
            bsp_display_set_sleeping(true);
            display_sleeping = true;
        }
#endif
        update_player_visualization(display_sleeping);
#if MONO1_SELFTEST_ENABLE
        /*
         * The self-test is a continuous full-rate animation with no other
         * producer tasks.  A timed semaphore wait can return immediately when
         * the binary semaphore is already pending, so yield with an
         * unconditional one-tick delay to guarantee CPU0 runs IDLE0 and feeds
         * the task watchdog.
         */
        (void)xSemaphoreTake(GuiWakeSemaphore, 0);
        vTaskDelay(pdMS_TO_TICKS(1));
#else
        xSemaphoreTake(GuiWakeSemaphore,
                       display_sleeping ? portMAX_DELAY : pdMS_TO_TICKS(30));
#endif
    }
}
