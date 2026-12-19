#include "gui/screens/ui_spring_test_page.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app_egui_config.h"
#include "gui/egui_port.h"
#include "gui/gui_common.h"
#include "gui/page_manager.h"
#include "gui/screens/ui_mono1_selftest_page.h"
#include "resource/egui_resource.h"

#if MONO1_SELFTEST_ENABLE && EGUI_CONFIG_FUNCTION_SPRING_UI

namespace {
enum class Screen : uint8_t { Menu, Controls, List, Physics, Fonts, Motion };

GuiEguiView page_view;
Screen screen = Screen::Menu;
uint8_t menu_index = 0U;
uint8_t control_index = 0U;
uint8_t list_index = 0U;
uint16_t counter_value = 0U;
uint8_t paused = 0U;
uint8_t button_pressed = 0U;
uint8_t toggle_on = 0U;
uint8_t slider_edit = 0U;
uint8_t motion_index = EGUI_SPRING_MOTION_SNAPPY;
uint8_t motion_raw_mode = 0U;
uint8_t motion_parameter = 0U;
uint8_t motion_scale_index = 1U;
egui_float_t menu_y = EGUI_FLOAT_VALUE(40.0F);
egui_float_t list_y = EGUI_FLOAT_VALUE(38.0F);
egui_float_t button_scale = EGUI_FLOAT_VALUE(1.0F);
egui_float_t card_x = EGUI_FLOAT_VALUE(250.0F);
egui_float_t card_alpha = EGUI_FLOAT_VALUE(210.0F);
egui_float_t slider_value = EGUI_FLOAT_VALUE(50.0F);
egui_float_t counter_display = EGUI_FLOAT_VALUE(0.0F);
egui_float_t physics_value = EGUI_FLOAT_VALUE(30.0F);
egui_region_t menu_selection_dirty = {};
egui_region_t list_selection_dirty = {};

egui_spring_driver_t menu_selection;
egui_spring_driver_t list_selection;
egui_spring_driver_t button_spring;
egui_spring_driver_t card_position_spring;
egui_spring_driver_t card_alpha_spring;
egui_spring_driver_t slider_spring;
egui_spring_driver_t counter_spring;
egui_spring_driver_t physics_spring;

constexpr const char *MENU_ITEMS[] = {
        "BUTTON / CARD / SLIDER",
        "SPRING LIST + COUNTER",
        "PHYSICS / RETARGET / PAUSE",
        "MONO FONT GALLERY",
        "MOTION TOKENS / TUNE",
        "RENDER STRESS (25 FPS)",
};
constexpr uint8_t MENU_COUNT = sizeof(MENU_ITEMS) / sizeof(MENU_ITEMS[0]);
constexpr const char *LIST_ITEMS[] = {"Position spring", "Scale spring", "Alpha spring", "Size spring", "Counter spring"};
constexpr uint8_t LIST_COUNT = sizeof(LIST_ITEMS) / sizeof(LIST_ITEMS[0]);
constexpr const char *CONTROL_ITEMS[] = {"Button", "Card position", "Slider", "Toggle"};
constexpr uint8_t CONTROL_COUNT = sizeof(CONTROL_ITEMS) / sizeof(CONTROL_ITEMS[0]);

float as_float(egui_float_t value) {
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return value;
#else
    return static_cast<float>(value) / 65536.0F;
#endif
}

egui_float_t from_int(int32_t value) {
    return static_cast<egui_float_t>(EGUI_FLOAT_VALUE_INT(value));
}

int round_value(egui_float_t value) {
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return static_cast<int>(std::lround(value));
#else
    return value >= 0 ? static_cast<int>((value + (1L << (EGUI_FLOAT_FRAC - 1))) >> EGUI_FLOAT_FRAC)
                      : -static_cast<int>((-value + (1L << (EGUI_FLOAT_FRAC - 1))) >> EGUI_FLOAT_FRAC);
#endif
}

int clamp_int(int value, int low, int high) {
    return value < low ? low : (value > high ? high : value);
}

void invalidate_page() { egui_view_invalidate(EGUI_VIEW_OF(&page_view)); }

const egui_font_t *test_font() { return EGUI_FONT_OF(&egui_res_font_montserrat_16_4); }

egui_dim_t text_width(const char *text, const egui_font_t *font) {
    egui_dim_t width = 0;
    egui_dim_t height = 0;
    (void)egui_font_get_str_size_with_core(font, egui_port_core(), text, 0U, 0,
                                          &width, &height);
    return width;
}

int menu_text_y(uint8_t index) { return 35 + index * 24; }
int list_text_y(uint8_t index) { return 38 + index * 23; }

egui_region_t selection_region(bool is_list, int y) {
    const uint8_t index = is_list ? list_index : menu_index;
    const char *label = is_list ? LIST_ITEMS[index] : MENU_ITEMS[index];
    const int text_y = is_list ? list_text_y(index) : menu_text_y(index);
    const int top = text_y - 3 + y - (is_list ? 35 + index * 23 : 32 + index * 24);
    return egui_region_t{{12, static_cast<egui_dim_t>(top)},
                         {static_cast<egui_dim_t>(text_width(label, test_font()) + 14), 22}};
}

void invalidate_selection_move(bool is_list, egui_float_t next_value) {
    egui_region_t &last_region = is_list ? list_selection_dirty : menu_selection_dirty;
    const egui_region_t new_region = selection_region(is_list, round_value(next_value));
    if (egui_region_equal(&last_region, &new_region)) {
        return;
    }
    if (last_region.size.width > 0) {
        egui_view_invalidate_region(EGUI_VIEW_OF(&page_view), &last_region);
    }
    egui_view_invalidate_region(EGUI_VIEW_OF(&page_view), &new_region);
    last_region = new_region;
}

void retarget_selection(bool is_list, egui_float_t target) {
    invalidate_selection_move(is_list, target);
    egui_spring_driver_retarget(is_list ? &list_selection : &menu_selection, target);
}

void apply_value(egui_spring_driver_t *driver, egui_float_t value, void *) {
    if (driver == &menu_selection) {
        invalidate_selection_move(false, value);
        menu_y = value;
    }
    else if (driver == &list_selection) {
        invalidate_selection_move(true, value);
        list_y = value;
    }
    else if (driver == &button_spring) button_scale = value;
    else if (driver == &card_position_spring) card_x = value;
    else if (driver == &card_alpha_spring) card_alpha = value;
    else if (driver == &slider_spring) slider_value = value;
    else if (driver == &counter_spring) counter_display = value;
    else if (driver == &physics_spring) physics_value = value;
    if (driver != &menu_selection && driver != &list_selection) invalidate_page();
}

void init_driver(egui_spring_driver_t *driver, egui_spring_spec_t *spec, float initial) {
    egui_spring_driver_init(driver, spec, EGUI_FLOAT_VALUE(initial), EGUI_FLOAT_VALUE(1.0F));
    egui_animation_target_view_set(&driver->base, EGUI_VIEW_OF(&page_view));
    egui_spring_driver_set_apply_cb(driver, apply_value, nullptr);
}

void start_springs() {
    egui_spring_spec_t smooth;
    egui_spring_spec_t bouncy;
    (void)egui_spring_spec_preset(EGUI_SPRING_PRESET_SMOOTH, &smooth);
    (void)egui_spring_spec_preset(EGUI_SPRING_PRESET_BOUNCY, &bouncy);
    menu_y = EGUI_FLOAT_VALUE(32.0F);
    list_y = EGUI_FLOAT_VALUE(35.0F);
    init_driver(&menu_selection, &smooth, as_float(menu_y));
    init_driver(&list_selection, &smooth, as_float(list_y));
    init_driver(&button_spring, &bouncy, 1.0F);
    init_driver(&card_position_spring, &smooth, 250.0F);
    init_driver(&card_alpha_spring, &smooth, 210.0F);
    init_driver(&slider_spring, &smooth, 50.0F);
    init_driver(&counter_spring, &bouncy, static_cast<float>(counter_value));
    init_driver(&physics_spring, &bouncy, 30.0F);
    menu_selection_dirty = selection_region(false, round_value(menu_y));
    list_selection_dirty = selection_region(true, round_value(list_y));
}

void draw_menu(egui_canvas_t *canvas) {
    const int y = round_value(menu_y);
    const int width = clamp_int(text_width(MENU_ITEMS[menu_index], test_font()) + 14, 64, 366);
    egui_canvas_draw_round_rectangle(canvas, 12, y, width, 22, 5, 2,
                                     EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    for (uint8_t i = 0U; i < MENU_COUNT; ++i) {
        egui_canvas_draw_text(canvas, test_font(), MENU_ITEMS[i], 19, menu_text_y(i),
                              EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    }
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_12_4),
                          "LEFT/RIGHT MOVE   CENTER OPEN", 10, 151,
                          EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_controls(egui_canvas_t *canvas) {
    const int scale = clamp_int(round_value(EGUI_FLOAT_MULT(button_scale, EGUI_FLOAT_VALUE(100.0F))), 60, 140);
    const int button_w = 86 * scale / 100;
    const int button_h = 35 * scale / 100;
    const int button_x = 34 + (86 - button_w) / 2;
    const int button_y = 39 + (35 - button_h) / 2;
    const int card = clamp_int(round_value(card_x), 185, 288);
    const int opacity = clamp_int(round_value(card_alpha), 0, 255);
    const int percent = clamp_int(round_value(slider_value), 0, 100);

    egui_canvas_draw_rectangle(canvas, 20, 28, 112, 57, control_index == 0U ? 2 : 1,
                               EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_rectangle_fill(canvas, button_x, button_y, button_w, button_h,
                                    EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, test_font(),
                          "BUTTON", button_x + 12, button_y + 10,
                          EGUI_COLOR_WHITE, EGUI_ALPHA_100);

    egui_canvas_draw_rectangle(canvas, 151, 28, 222, 57, control_index == 1U ? 2 : 1,
                               EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_round_rectangle_fill(canvas, card, 39, 70, 34, 9,
                                          EGUI_COLOR_BLACK, opacity >= 128 ? EGUI_ALPHA_100 : EGUI_ALPHA_0);
    egui_canvas_draw_rectangle(canvas, 285, 46, 70, 8, 1, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_rectangle_fill(canvas, 286, 47, opacity * 68 / 255, 6,
                                    EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, test_font(),
                          "CARD", card + 19, 50, EGUI_COLOR_WHITE, EGUI_ALPHA_100);

    egui_canvas_draw_rectangle(canvas, 20, 96, 353, 40, control_index == 2U ? 2 : 1,
                               EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_line(canvas, 38, 119, 335, 119, 3, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    const int thumb_x = 38 + 297 * percent / 100;
    egui_canvas_draw_circle_fill(canvas, thumb_x, 119, 8, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, test_font(),
                          "SLIDER", 43, 101, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    char value_text[12];
    std::snprintf(value_text, sizeof(value_text), "%u%%", static_cast<unsigned>(percent));
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_12_4),
                          value_text, 326, 101, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    gui_draw_text(canvas, 10, 151, CONTROL_ITEMS[control_index]);
    egui_canvas_draw_rectangle(canvas, 143, 143, 108, 22, control_index == 3U ? 2 : 1,
                               EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_rectangle_fill(canvas, 148, 148, 36, 12,
                                    EGUI_COLOR_BLACK, toggle_on ? EGUI_ALPHA_100 : EGUI_ALPHA_30);
    gui_draw_text(canvas, 190, 149, toggle_on ? "TOGGLE ON" : "TOGGLE OFF");
    gui_draw_text(canvas, 256, 149, (control_index == 2U && slider_edit) ? "EDIT: ON" : "CENTER: ACT");
}

void draw_list(egui_canvas_t *canvas) {
    const int width = clamp_int(text_width(LIST_ITEMS[list_index], test_font()) + 14, 64, 366);
    egui_canvas_draw_round_rectangle(canvas, 12, round_value(list_y), width, 22,
                                     5, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    for (uint8_t i = 0U; i < LIST_COUNT; ++i) {
        egui_canvas_draw_text(canvas, test_font(), LIST_ITEMS[i], 19, list_text_y(i),
                              EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    }
    char count_text[24];
    std::snprintf(count_text, sizeof(count_text), "COUNT %03d", round_value(counter_display));
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_14_4),
                          count_text, 250, 144, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    gui_draw_text(canvas, 10, 151, "LEFT/RIGHT SELECT   CENTER ADD");
}

void draw_fonts(egui_canvas_t *canvas) {
    const egui_font_t *fonts[] = {
            EGUI_FONT_OF(&egui_res_font_montserrat_10_4),
            EGUI_FONT_OF(&egui_res_font_montserrat_12_4),
            EGUI_FONT_OF(&egui_res_font_montserrat_14_4),
            EGUI_FONT_OF(&egui_res_font_montserrat_16_4),
            EGUI_FONT_OF(&egui_res_font_montserrat_18_4),
            EGUI_FONT_OF(&egui_res_font_montserrat_20_4),
    };
    const char *samples[] = {"10 px  Aa 0123", "12 px  Aa 0123", "14 px  Aa 0123",
                             "16 px  Aa 0123", "18 px  Aa 0123", "20 px  Aa 0123"};
    int y = 27;
    for (uint8_t i = 0U; i < 6U; ++i) {
        egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_12_4),
                              samples[i], 10, y, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        egui_canvas_draw_text(canvas, fonts[i], "MONO Aa 012345", 146, y,
                              EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        y += 22;
    }
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_12_4),
                          "Native 1-bit font samples", 10, 157,
                          EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_motion(egui_canvas_t *canvas) {
    egui_spring_spec_t spec;
    (void)egui_spring_spec_from_motion((egui_spring_motion_id_t)motion_index, &spec);
    const char *names[EGUI_SPRING_MOTION_COUNT] = {
            "SNAPPY", "CAROUSEL", "SMOOTH", "FOLLOW", "BOUNCY", "TOGGLE", "GENTLE",
            "ZOOM", "PRESS", "WOBBLE", "EXIT", "VU ATTACK", "VU RELEASE", "PLATTER"};
    const float frequency = 0.1591549431F * std::sqrt(as_float(spec.stiffness) / as_float(spec.mass));
    const float damping_ratio = as_float(spec.damping) /
                                (2.0F * std::sqrt(as_float(spec.stiffness) * as_float(spec.mass)));
    char line[48];
    std::snprintf(line, sizeof(line), "%s  %s", names[motion_index], motion_raw_mode ? "RAW" : "TOKEN");
    egui_canvas_draw_text(canvas, test_font(), line, 14, 32, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    std::snprintf(line, sizeof(line), "F %.2f   Z %.2f   R %.2f", (double)frequency,
                  (double)damping_ratio, (double)as_float(spec.initial_response));
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_14_4), line,
                          14, 62, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    std::snprintf(line, sizeof(line), "M %.2f  K %.1f  C %.1f", (double)as_float(spec.mass),
                  (double)as_float(spec.stiffness), (double)as_float(spec.damping));
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_14_4), line,
                          14, 84, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    std::snprintf(line, sizeof(line), "GLOBAL SPEED %u%%", motion_scale_index == 0U ? 50U :
                  (motion_scale_index == 1U ? 100U : 150U));
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_14_4), line,
                          14, 108, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    std::snprintf(line, sizeof(line), "VALUE %.1f  V %.1f", (double)as_float(physics_value),
                  (double)as_float(egui_spring_driver_get_velocity(&physics_spring)));
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_14_4), line,
                          14, 130, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, EGUI_FONT_OF(&egui_res_font_montserrat_12_4),
                          motion_raw_mode ? "L/R ADJUST  CENTER TOKEN  DBL CENTER SPEED" :
                                            "L/R TOKEN  CENTER RAW  DBL CENTER SPEED",
                          8, 153, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_physics(egui_canvas_t *canvas) {
    char text[40];
    std::snprintf(text, sizeof(text), "VALUE  %7.2f", static_cast<double>(as_float(physics_value)));
    gui_draw_text(canvas, 16, 39, text);
    std::snprintf(text, sizeof(text), "TARGET %7.2f", static_cast<double>(as_float(egui_spring_driver_get_target(&physics_spring))));
    gui_draw_text(canvas, 16, 61, text);
    std::snprintf(text, sizeof(text), "VELOCITY %7.2f / s", static_cast<double>(as_float(egui_spring_driver_get_velocity(&physics_spring))));
    gui_draw_text(canvas, 16, 83, text);
    egui_canvas_draw_rectangle(canvas, 18, 116, 348, 12, 1, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    const int dot = 24 + clamp_int(round_value(physics_value), 0, 320);
    egui_canvas_draw_circle_fill(canvas, dot, 122, 7, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    gui_draw_text(canvas, 10, 151, paused ? "CENTER RESUME   LEFT/RIGHT TARGET" : "CENTER PAUSE   LEFT/RIGHT RETARGET");
}

void draw(egui_canvas_t *canvas) {
    gui_draw_page_background(canvas);
    const char *title = screen == Screen::Menu ? "SPRING TEST MENU"
                        : screen == Screen::Controls ? "WIDGET SPRING TEST"
                        : screen == Screen::List ? "SPRING LIST TEST"
                        : screen == Screen::Physics ? "SPRING PHYSICS LAB"
                        : screen == Screen::Fonts ? "MONO FONT GALLERY"
                                                  : "MOTION TUNING";
    gui_draw_header(canvas, title);
    switch (screen) {
        case Screen::Menu: draw_menu(canvas); break;
        case Screen::Controls: draw_controls(canvas); break;
        case Screen::List: draw_list(canvas); break;
        case Screen::Physics: draw_physics(canvas); break;
        case Screen::Fonts: draw_fonts(canvas); break;
        case Screen::Motion: draw_motion(canvas); break;
    }
}

void init() { gui_egui_view_init(&page_view, egui_port_core(), draw); }

void enter() {
    screen = Screen::Menu;
    menu_index = control_index = list_index = paused = button_pressed = toggle_on = slider_edit = 0U;
    motion_index = EGUI_SPRING_MOTION_SNAPPY;
    motion_raw_mode = motion_parameter = 0U;
    motion_scale_index = 1U;
    egui_spring_set_global_motion_scale(EGUI_FLOAT_VALUE(100.0F));
    counter_value = 0U;
    menu_y = EGUI_FLOAT_VALUE(32.0F);
    list_y = EGUI_FLOAT_VALUE(35.0F);
    button_scale = EGUI_FLOAT_VALUE(1.0F);
    card_x = EGUI_FLOAT_VALUE(250.0F);
    card_alpha = EGUI_FLOAT_VALUE(210.0F);
    slider_value = EGUI_FLOAT_VALUE(50.0F);
    counter_display = EGUI_FLOAT_VALUE(0.0F);
    physics_value = EGUI_FLOAT_VALUE(30.0F);
    start_springs();
    menu_selection_dirty = selection_region(false, round_value(menu_y));
    list_selection_dirty = selection_region(true, round_value(list_y));
    invalidate_page();
}

void exit() {
    egui_spring_driver_stop(&menu_selection, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&list_selection, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&button_spring, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&card_position_spring, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&card_alpha_spring, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&slider_spring, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&counter_spring, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&physics_spring, EGUI_SPRING_STOP_FREEZE);
}

void activate_menu() {
    switch (menu_index) {
        case 0U: screen = Screen::Controls; break;
        case 1U: screen = Screen::List; break;
        case 2U: screen = Screen::Physics; break;
        case 3U: screen = Screen::Fonts; break;
        case 4U: screen = Screen::Motion; break;
        default: gui_page_goto(UiPage::MonoSelfTest); return;
    }
    invalidate_page();
}

bool key_consume(const KeyEvent &event) {
    if (screen == Screen::Motion && event.id == KeyId::Middle &&
        event.gesture == KeyGesture::DoubleClick) {
        motion_scale_index = static_cast<uint8_t>((motion_scale_index + 1U) % 3U);
        const egui_float_t scale = EGUI_FLOAT_VALUE(motion_scale_index == 0U ? 50.0F :
                                                    (motion_scale_index == 1U ? 100.0F : 150.0F));
        egui_spring_set_global_motion_scale(scale);
        invalidate_page();
        return true;
    }
    if ((event.id == KeyId::Left || event.id == KeyId::Right) &&
        event.gesture == KeyGesture::LongPress) {
        if (screen != Screen::Menu) {
            screen = Screen::Menu;
            invalidate_page();
        } else if (event.id == KeyId::Right) {
            gui_page_back();
        }
        return true;
    }
    if (event.gesture != KeyGesture::Click) return true;

    if (screen == Screen::Motion) {
        if (event.id == KeyId::Middle) {
            motion_raw_mode ^= 1U;
            if (!motion_raw_mode) {
                egui_spring_driver_set_motion(&physics_spring,
                                             (egui_spring_motion_id_t)motion_index);
            }
        } else if (!motion_raw_mode) {
            motion_index = static_cast<uint8_t>(
                    (motion_index + EGUI_SPRING_MOTION_COUNT +
                     (event.id == KeyId::Right ? 1 : -1)) % EGUI_SPRING_MOTION_COUNT);
            egui_spring_driver_set_motion(&physics_spring,
                                         (egui_spring_motion_id_t)motion_index);
        } else {
            egui_spring_spec_t spec = physics_spring.channel.spec;
            const egui_float_t delta = EGUI_FLOAT_VALUE(1.0F);
            egui_float_t *fields[] = {&spec.mass, &spec.stiffness, &spec.damping,
                                      &spec.initial_response, &spec.rest_delta,
                                      &spec.rest_velocity};
            const egui_float_t amount = motion_parameter == 0U ? EGUI_FLOAT_VALUE(0.1F) :
                                       (motion_parameter < 3U ? EGUI_FLOAT_VALUE(10.0F) : delta);
            *fields[motion_parameter] += event.id == KeyId::Right ? amount : -amount;
            (void)egui_spring_channel_set_spec(&physics_spring.channel, &spec,
                                               EGUI_FLOAT_VALUE(1.0F));
            motion_parameter = static_cast<uint8_t>((motion_parameter + 1U) % 6U);
        }
        invalidate_page();
        return true;
    }

    if (screen == Screen::Menu) {
        if (event.id == KeyId::Left && menu_index > 0U) menu_index--;
        else if (event.id == KeyId::Right && menu_index + 1U < MENU_COUNT) menu_index++;
        else if (event.id == KeyId::Middle) {
            activate_menu();
            return true;
        }
        retarget_selection(false, EGUI_FLOAT_VALUE(32.0F + menu_index * 24.0F));
        return true;
    }

    if (screen == Screen::Controls) {
        if (control_index == 2U && slider_edit && event.id != KeyId::Middle) {
            const int next = clamp_int(round_value(slider_value) + (event.id == KeyId::Right ? 5 : -5), 0, 100);
            egui_spring_driver_retarget(&slider_spring, EGUI_FLOAT_VALUE(next));
        } else if (event.id == KeyId::Left && control_index > 0U) {
            control_index--;
            slider_edit = 0U;
        } else if (event.id == KeyId::Right && control_index + 1U < CONTROL_COUNT) {
            control_index++;
            slider_edit = 0U;
        }
        else if (event.id == KeyId::Middle) {
            if (control_index == 0U) {
                button_pressed ^= 1U;
                egui_spring_driver_retarget(&button_spring,
                                            EGUI_FLOAT_VALUE(button_pressed ? 0.92F : 1.0F));
            } else if (control_index == 1U) {
                const int target_x = round_value(card_x) < 240 ? 300 : 195;
                egui_spring_driver_retarget(&card_position_spring, from_int(target_x));
                egui_spring_driver_retarget(&card_alpha_spring,
                                            EGUI_FLOAT_VALUE(round_value(card_alpha) < 128 ? 230.0F : 100.0F));
            } else if (control_index == 2U) {
                slider_edit ^= 1U;
            } else {
                toggle_on ^= 1U;
            }
        }
        invalidate_page();
        return true;
    }
    if (screen == Screen::List) {
        if (event.id == KeyId::Left && list_index > 0U) list_index--;
        else if (event.id == KeyId::Right && list_index + 1U < LIST_COUNT) list_index++;
        else if (event.id == KeyId::Middle) {
            counter_value = static_cast<uint16_t>(std::min<unsigned>(counter_value + 1U, 999U));
            egui_spring_driver_retarget(&counter_spring, EGUI_FLOAT_VALUE(counter_value));
        }
        if (event.id != KeyId::Middle) {
            retarget_selection(true, EGUI_FLOAT_VALUE(35.0F + list_index * 23.0F));
        }
        if (event.id == KeyId::Middle) invalidate_page();
        return true;
    }

    if (screen == Screen::Physics) {
        if (event.id == KeyId::Left || event.id == KeyId::Right) {
            const egui_float_t target = egui_spring_driver_get_target(&physics_spring);
            const egui_float_t next_target = target < EGUI_FLOAT_VALUE(100.0F)
                                                     ? EGUI_FLOAT_VALUE(300.0F)
                                                     : EGUI_FLOAT_VALUE(30.0F);
            if (paused)
            {
                egui_spring_channel_set_target(&physics_spring.channel, next_target);
            }
            else
            {
                egui_spring_driver_retarget(&physics_spring, next_target);
            }
        } else {
            paused ^= 1U;
            if (paused)
            {
                egui_spring_driver_pause(&physics_spring);
            }
            else if (egui_spring_driver_is_paused(&physics_spring))
            {
                egui_spring_driver_resume(&physics_spring);
            }
            else if (!egui_spring_driver_is_rest(&physics_spring))
            {
                egui_spring_driver_start(&physics_spring);
            }
        }
        if (!paused && event.id == KeyId::Right) {
            egui_spring_driver_impulse(&physics_spring, EGUI_FLOAT_VALUE(80.0F));
        }
        invalidate_page();
        return true;
    }
    return true;
}

bool service() { return false; }
bool update_status(const PlayerStatus &) { return false; }

GuiPageDescriptor descriptor = {
        UiPage::SpringTest, init, enter, exit, key_consume, service, update_status,
        EGUI_VIEW_OF(&page_view), "spring-test", false, false, nullptr, true,
};
} // namespace

GuiPageDescriptor &ui_spring_test_page_descriptor() { return descriptor; }

#else

GuiPageDescriptor &ui_spring_test_page_descriptor() {
    static GuiPageDescriptor unused = {};
    return unused;
}

#endif
