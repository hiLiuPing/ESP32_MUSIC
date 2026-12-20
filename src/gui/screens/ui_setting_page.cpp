#include "gui/screens/ui_setting_page.h"

#include <cstdio>

#include "app/settings_app.h"
#include "gui/egui_port.h"
#include "gui/gui_common.h"
#include "task/file_manager_task.h"

namespace {
GuiEguiView view;
AppSettings settings = {};
uint8_t selected = 0U;
bool editing = false;
bool navigation_active = false;
bool last_file_manager_active = false;
int16_t selection_box_y = 25;
constexpr uint8_t ITEM_COUNT = 2U;
constexpr uint8_t VISIBLE_ITEMS = 6U;
constexpr int16_t ROW_HEIGHT = 22;

const char *labels[ITEM_COUNT] = {"FILE MANAGER", "SCREEN SLEEP"};

const egui_font_t *setting_font() {
    return reinterpret_cast<const egui_font_t *>(EGUI_CONFIG_FONT_DEFAULT);
}

void draw_setting_header(egui_canvas_t *canvas, const char *title) {
    egui_canvas_draw_text(canvas, setting_font(), title, 8, 4,
                          EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_line(canvas, 0, 21, EGUI_CONFIG_SCREEN_WIDTH - 1, 21, 1,
                          EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

uint8_t visible_first() {
    return selected >= VISIBLE_ITEMS ? static_cast<uint8_t>(selected - VISIBLE_ITEMS + 1U) : 0U;
}

int16_t selection_y_for(uint8_t item) {
    const uint8_t first = visible_first();
    const uint8_t row = item >= first ? static_cast<uint8_t>(item - first) : 0U;
    return static_cast<int16_t>(25 + row * ROW_HEIGHT);
}

egui_region_t setting_row_region(uint8_t item, uint8_t first) {
    const uint8_t row = item >= first ? static_cast<uint8_t>(item - first) : 0U;
    return {{0, static_cast<int16_t>(25 + row * ROW_HEIGHT)},
            {EGUI_CONFIG_SCREEN_WIDTH, ROW_HEIGHT}};
}

void invalidate_selection_change(uint8_t old_selected, uint8_t old_first) {
    const uint8_t new_first = visible_first();
    if (old_first != new_first) {
        // The visible rows shift when the selected item changes the window.
        const egui_region_t content_region = {
            {0, 21}, {EGUI_CONFIG_SCREEN_WIDTH, EGUI_CONFIG_SCREEN_HEIGHT - 21}};
        egui_view_invalidate_region(EGUI_VIEW_OF(&view), &content_region);
        return;
    }

    const egui_region_t old_region = setting_row_region(old_selected, old_first);
    const egui_region_t new_region = setting_row_region(selected, new_first);
    egui_view_invalidate_region(EGUI_VIEW_OF(&view), &old_region);
    egui_view_invalidate_region(EGUI_VIEW_OF(&view), &new_region);

    // The bottom hint changes for the action rows.
    if (old_selected == 0U || selected == 0U) {
        const egui_region_t hint_region = {
            {0, 145}, {EGUI_CONFIG_SCREEN_WIDTH, EGUI_CONFIG_SCREEN_HEIGHT - 145}};
        egui_view_invalidate_region(EGUI_VIEW_OF(&view), &hint_region);
    }
}

void format_value(uint8_t i, char *out, size_t size) {
    switch (i) {
        case 0: std::snprintf(out, size, "%s", file_manager_is_active() ? "STOP" : "START"); break;
        case 1: std::snprintf(out, size, settings.screen_idle_min ? "%u MIN" : "OFF", settings.screen_idle_min); break;
        default: out[0] = '\0'; break;
    }
}

void draw(egui_canvas_t *canvas) {
    gui_draw_page_background(canvas);
    draw_setting_header(canvas, editing ? "EDIT SETTINGS" : "SETTINGS");
    const uint8_t first = visible_first();
    for (uint8_t row = 0U; row < VISIBLE_ITEMS && first + row < ITEM_COUNT; ++row) {
        const uint8_t i = first + row;
        const int16_t y = static_cast<int16_t>(27 + row * ROW_HEIGHT);
        const bool focused = navigation_active && i == selected;
        const egui_color_t color = focused ? EGUI_COLOR_WHITE : EGUI_COLOR_BLACK;
        if (focused) {
            egui_canvas_draw_round_rectangle_fill(canvas, 4, selection_box_y, 376, 20, 5,
                                                  EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        }
        egui_canvas_draw_text(canvas, setting_font(), labels[i], 12, y, color, EGUI_ALPHA_100);
        char value[20] = {};
        format_value(i, value, sizeof(value));
        egui_canvas_draw_text(canvas, setting_font(), value, 270, y, color, EGUI_ALPHA_100);
    }
    if (navigation_active) {
        const char *hint = editing ? "MIDDLE: SAVE" :
                           selected == 0U ? "MIDDLE: FILE MANAGER" : nullptr;
        if (hint != nullptr) {
            egui_canvas_draw_text(canvas, setting_font(), hint, 12, 150,
                                  EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        }
    }
}

void adjust(int delta) {
    switch (selected) {
        case 0: break;
        case 1: settings.screen_idle_min = settings.screen_idle_min == 0U ? 1U : static_cast<uint16_t>(settings.screen_idle_min + delta); if (settings.screen_idle_min > 360U) settings.screen_idle_min = 0U; break;
    }
}

void init() {
    gui_egui_view_init(&view, egui_port_core(), draw);
    settings = settings_app_get();
    selection_box_y = 25;
    last_file_manager_active = file_manager_is_active();
}
void enter() {
    settings = settings_app_get();
    selected = 0U;
    selection_box_y = 25;
    editing = false;
    navigation_active = false;
    last_file_manager_active = file_manager_is_active();
}
void exit() {}
void navigation_changed(bool active) {
    navigation_active = active;
    if (!active && editing) {
        settings = settings_app_get();
        editing = false;
    }
}
bool key_consume(const KeyEvent &event) {
    if (editing) {
        if (event.id == KeyId::Left && event.gesture == KeyGesture::Click) { adjust(-1); return true; }
        if (event.id == KeyId::Right && event.gesture == KeyGesture::Click) { adjust(1); return true; }
        if (event.id == KeyId::Middle && event.gesture == KeyGesture::Click) {
            (void)settings_app_update(settings);
            editing = false;
            Serial.printf("[SETTING] save item=%u\n", selected);
            return true;
        }
        return true;
    }
    if (event.id == KeyId::Middle && event.gesture == KeyGesture::Click) {
        if (selected == 0U) {
            const bool request_stop = file_manager_is_active();
            (void)file_manager_request(request_stop ? FILE_MANAGER_STOP_AP
                                                    : FILE_MANAGER_START_AP);
            Serial.printf("[SETTING] file manager %s\n",
                          request_stop ? "stop" : "start");
            return true;
        }
        editing = true;
        Serial.printf("[SETTING] enter item=%u\n", selected);
        return true;
    }
    if (event.id == KeyId::Left && event.gesture == KeyGesture::Click) {
        const uint8_t old_selected = selected;
        const uint8_t old_first = visible_first();
        selected = static_cast<uint8_t>((selected + ITEM_COUNT - 1U) % ITEM_COUNT);
        selection_box_y = selection_y_for(selected);
        invalidate_selection_change(old_selected, old_first);
        return true;
    }
    if (event.id == KeyId::Right && event.gesture == KeyGesture::Click) {
        const uint8_t old_selected = selected;
        const uint8_t old_first = visible_first();
        selected = static_cast<uint8_t>((selected + 1U) % ITEM_COUNT);
        selection_box_y = selection_y_for(selected);
        invalidate_selection_change(old_selected, old_first);
        return true;
    }
    return false;
}
bool service() {
    const bool file_manager_active = file_manager_is_active();
    const bool changed = file_manager_active != last_file_manager_active;
    last_file_manager_active = file_manager_active;
    return changed;
}
bool update_status(const PlayerStatus &) { return false; }
GuiPageDescriptor descriptor = {UiPage::Setting, init, enter, exit, key_consume, service, update_status, EGUI_VIEW_OF(&view), "setting", true, false, navigation_changed};
}

GuiPageDescriptor &ui_setting_page_descriptor() { return descriptor; }
