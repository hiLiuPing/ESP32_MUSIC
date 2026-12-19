#include "gui/screens/ui_mono1_selftest_page.h"

#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app_egui_config.h"
#include "gui/egui_port.h"
#include "gui/gui_common.h"
#include "gui/page_manager.h"
#include "gui/resources/icons.h"
#include "resource/egui_resource.h"

#if MONO1_SELFTEST_ENABLE && EGUI_CONFIG_COLOR_DEPTH == 1

namespace {
GuiEguiView page_view;
uint32_t started_ms = 0U;
uint32_t last_render_ms = 0U;
uint8_t scene_index = 0U;

constexpr uint32_t SCENE_INTERVAL_MS = 2400U;
constexpr uint32_t SCENE_TRANSITION_MS = 320U;
constexpr uint32_t STRESS_RENDER_INTERVAL_MS = 40U;
constexpr float TEST_PI = 3.14159265358979323846F;
constexpr uint8_t SCENE_COUNT = 15U;
constexpr const char *SCENE_NAMES[SCENE_COUNT] = {
        "POINTS AND LINES", "RECTANGLES",       "ROUND RECTANGLES",
        "CIRCLES",          "ARCS",             "ELLIPSES",
        "TRIANGLES",        "POLYGONS",         "POLYLINES",
        "BEZIER CURVES",    "GRADIENT APIS",    "NATIVE MONO1 IMAGES",
        "NATIVE 1-BIT TEXT", "ALPHA AND MASK",  "MIXED STRESS",
};

const egui_font_t *font12() { return EGUI_FONT_OF(&egui_res_font_montserrat_12_4); }
const egui_font_t *font16() { return EGUI_FONT_OF(&egui_res_font_montserrat_16_4); }
const egui_font_t *font18() { return EGUI_FONT_OF(&egui_res_font_montserrat_18_4); }
const egui_font_t *font30() { return EGUI_FONT_OF(&egui_res_font_montserrat_30_4); }

float smooth_wave(uint32_t elapsed, uint32_t period_ms)
{
    const float phase = static_cast<float>(elapsed % period_ms) / static_cast<float>(period_ms);
    return 0.5F - 0.5F * std::cos(phase * 2.0F * TEST_PI);
}

int16_t smooth_lerp(int16_t from, int16_t to, uint32_t elapsed, uint32_t period_ms)
{
    const float value = static_cast<float>(from) +
                        static_cast<float>(to - from) * smooth_wave(elapsed, period_ms);
    return static_cast<int16_t>(std::lround(value));
}

void draw_frame(egui_canvas_t *canvas, uint32_t elapsed)
{
    char header[32];
    const int16_t pulse = smooth_lerp(2, 14, elapsed, 480U);
    const int16_t ball_x = smooth_lerp(16, 368, elapsed, 3600U);

    std::snprintf(header, sizeof(header), "MONO1 TEST %02u/%02u", static_cast<unsigned>(scene_index + 1U),
                  static_cast<unsigned>(SCENE_COUNT));
    egui_canvas_draw_rectangle_fill(canvas, 0, 0, 384, 168, EGUI_COLOR_WHITE, EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, font16(), header, 5, 3, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, font12(), SCENE_NAMES[scene_index], 176, 5, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_line(canvas, 0, 23, 383, 23, 1, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_circle_fill(canvas, ball_x, 160, pulse, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_scene_transition(egui_canvas_t *canvas, uint32_t elapsed)
{
    const uint32_t position = elapsed % SCENE_INTERVAL_MS;
    float covered;

    if (position < SCENE_TRANSITION_MS)
    {
        float reveal = static_cast<float>(position) / static_cast<float>(SCENE_TRANSITION_MS);
        reveal = reveal * reveal * (3.0F - 2.0F * reveal);
        covered = 1.0F - reveal;
    }
    else if (position >= SCENE_INTERVAL_MS - SCENE_TRANSITION_MS)
    {
        float close = static_cast<float>(position - (SCENE_INTERVAL_MS - SCENE_TRANSITION_MS)) /
                      static_cast<float>(SCENE_TRANSITION_MS);
        covered = close * close * (3.0F - 2.0F * close);
    }
    else
    {
        return;
    }

    /*
     * Sixteen narrow shutters keep the maximum travel short enough to read as
     * continuous motion at 51 Hz.  The leading edge uses ordered-dither alpha
     * so fractional progress is represented instead of rounding to a hard
     * one-pixel jump.
     */
    const float shutter_width = 24.0F * covered;
    const int16_t full_width = static_cast<int16_t>(std::floor(shutter_width));
    const egui_alpha_t edge_alpha =
            static_cast<egui_alpha_t>(std::lround((shutter_width - static_cast<float>(full_width)) * 255.0F));
    for (int16_t shutter = 0; shutter < 16; ++shutter)
    {
        const int16_t x = static_cast<int16_t>(
                shutter * 24 + ((shutter & 1) != 0 ? 24 - full_width : 0));
        if (full_width > 0)
        {
            egui_canvas_draw_fillrect(canvas, x, 0, full_width, 168, EGUI_COLOR_WHITE,
                                      EGUI_ALPHA_100);
        }
        if (edge_alpha > 0)
        {
            const int16_t edge_x =
                    (shutter & 1) == 0 ? static_cast<int16_t>(x + full_width)
                                       : static_cast<int16_t>(x - 1);
            egui_canvas_draw_fillrect(canvas, edge_x, 0, 1, 168, EGUI_COLOR_WHITE, edge_alpha);
        }
    }
}

void draw_points_lines(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t dx = smooth_lerp(-64, 64, t, 1400U);
    const int16_t dy = smooth_lerp(-28, 28, t, 1500U);
    egui_canvas_draw_point(canvas, 20, 40, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_point(canvas, 28, 44, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_hline(canvas, 24, 56, 120, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_vline(canvas, 170, 32, 96, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_line(canvas, 116 + dx, 42, 270 - dx, 132, 1, EGUI_COLOR_BLACK,
                          EGUI_ALPHA_100);
    egui_canvas_draw_line(canvas, 260, 68 + dy, 360, 124 - dy, 5, EGUI_COLOR_BLACK,
                          EGUI_ALPHA_100);
}

void draw_rectangles(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t shift = smooth_lerp(-36, 36, t, 1300U);
    egui_canvas_draw_rectangle(canvas, 20, 36, 100 + shift, 62, 1, EGUI_COLOR_BLACK,
                               EGUI_ALPHA_100);
    egui_canvas_draw_rectangle(canvas, 42, 48, 100, 50, 4, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_rectangle_fill(canvas, 174, 38, 82, 76, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_fillrect(canvas, 278, 46, 76, 58, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_round_rectangles(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t r = smooth_lerp(8, 24, t, 900U);
    egui_canvas_draw_round_rectangle(canvas, 18, 36, 104, 60, r, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_round_rectangle_fill(canvas, 140, 36, 100, 52, r, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_round_rectangle_corners_fill(canvas, 260, 36, 64, 40, 16, 3, 3, 16, EGUI_COLOR_BLACK,
                                                  EGUI_ALPHA_100);
    egui_canvas_draw_round_rectangle_corners(canvas, 32, 116, 96, 26, 12, 2, 8, 14, 2, EGUI_COLOR_BLACK,
                                             EGUI_ALPHA_100);
}

void draw_circles(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t r = smooth_lerp(16, 36, t, 1500U);
    egui_canvas_draw_circle(canvas, 68, 78, r, 1, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_circle(canvas, 174, 78, r, 5, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_circle_fill(canvas, 280, 78, static_cast<int16_t>(r - 4), EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_circle_fill_hq(canvas, 342, 78, static_cast<int16_t>(r - 10), EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_arcs(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t sweep = smooth_lerp(0, 300, t, 1700U);
    egui_canvas_draw_circle(canvas, 88, 82, 38, 1, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_arc_sweep(canvas, 88, 82, 38, sweep, 92, 4, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_arc_fill_basic(canvas, 222, 82, 40, sweep, static_cast<int16_t>(sweep + 70U),
                                    EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_arc_sweep(canvas, 334, 82, 38, 90 - sweep, 70, 3, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_ellipses(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t rx = smooth_lerp(60, 92, t, 1500U);
    egui_canvas_draw_ellipse(canvas, 94, 84, rx, 38, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_ellipse_fill(canvas, 270, 84, rx, 44, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_triangles(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t tip = smooth_lerp(76, 116, t, 1450U);
    egui_canvas_draw_triangle(canvas, 30, 126, 80, 48, 132, 126, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_triangle_fill(canvas, 208, 126, tip + 130, 38, 326, 126, EGUI_COLOR_BLACK,
                                   EGUI_ALPHA_100);
}

void draw_polygons(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t shift = smooth_lerp(-30, 30, t, 1500U);
    const egui_dim_t points[] = {
            static_cast<egui_dim_t>(64 + shift), 36, static_cast<egui_dim_t>(122 + shift), 58,
            static_cast<egui_dim_t>(102 + shift), 124, static_cast<egui_dim_t>(34 + shift), 126,
            static_cast<egui_dim_t>(14 + shift), 68};
    const egui_dim_t filled[] = {
            static_cast<egui_dim_t>(194 + shift), 38, static_cast<egui_dim_t>(270 + shift), 34,
            static_cast<egui_dim_t>(314 + shift), 82, static_cast<egui_dim_t>(278 + shift), 132,
            static_cast<egui_dim_t>(190 + shift), 126, static_cast<egui_dim_t>(162 + shift), 80};
    egui_canvas_draw_polygon(canvas, points, 5, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_polygon_fill(canvas, filled, 6, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_rectangle_fill(canvas, 340, 52, 12, static_cast<int16_t>(72 + shift), EGUI_COLOR_BLACK,
                                    EGUI_ALPHA_100);
}

void draw_polylines(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t wave = smooth_lerp(-28, 28, t, 1400U);
    const egui_dim_t points[] = {18, static_cast<egui_dim_t>(102 + wave), 76, 44, 142, 126, 212, 52, 280, 124, 358, 42};
    const egui_dim_t thick[] = {22, 132, 94, 132, 142, 144, 214, 138, 294, 146, 360, 134};
    egui_canvas_draw_polyline(canvas, points, 6, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_polyline_round_cap_hq(canvas, thick, 6, 5, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_beziers(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t c1 = smooth_lerp(48, 128, t, 1700U);
    const int16_t c2 = smooth_lerp(80, 140, t, 1900U);
    egui_canvas_draw_bezier_quad(canvas, 20, 128, c1, 34, 174, 128, 3, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_bezier_cubic(canvas, 196, 124, c1 + 122, c2 + 34, 312, c2 + 92, 364, 42, 3, EGUI_COLOR_BLACK,
                                  EGUI_ALPHA_100);
}

void draw_gradients(egui_canvas_t *canvas, uint32_t t)
{
    const uint8_t band = static_cast<uint8_t>(smooth_lerp(36, 219, t, 2200U));
    const egui_gradient_stop_t animated_stops[] = {
            {.position = 0U, .color = EGUI_COLOR_WHITE},
            {.position = band, .color = EGUI_COLOR_BLACK},
            {.position = 255U, .color = EGUI_COLOR_WHITE},
    };
    const egui_gradient_t horizontal = {
            .type = EGUI_GRADIENT_TYPE_LINEAR_HORIZONTAL,
            .stop_count = 3U,
            .alpha = EGUI_ALPHA_100,
            .stops = animated_stops,
    };
    const egui_gradient_t vertical = {
            .type = EGUI_GRADIENT_TYPE_LINEAR_VERTICAL,
            .stop_count = 3U,
            .alpha = EGUI_ALPHA_100,
            .stops = animated_stops,
    };
    const egui_gradient_t radial = {
            .type = EGUI_GRADIENT_TYPE_RADIAL,
            .stop_count = 3U,
            .alpha = EGUI_ALPHA_100,
            .stops = animated_stops,
            .center_x = 36,
            .center_y = 36,
            .radius = 36,
    };
    egui_canvas_draw_rectangle_fill_gradient(canvas, 24, 40, 30, 22, &horizontal);
    egui_canvas_draw_round_rectangle_fill_gradient(canvas, 76, 40, 30, 22, 6, &vertical);
    egui_canvas_draw_circle_fill_gradient(canvas, 154, 51, 14, &radial);
    egui_canvas_draw_triangle_fill_gradient(canvas, 188, 62, 205, 40, 222, 62, &horizontal);
    egui_canvas_draw_ellipse_fill_gradient(canvas, 270, 51, 20, 9, &vertical);
    egui_canvas_draw_line_capsule_fill_gradient(canvas, 356, 40, 356, 74, 5, &vertical);
}

void draw_native_images(egui_canvas_t *canvas, uint32_t t)
{
    const egui_image_std_t *sun = ui_weather_icon_get_mask(100U);
    const egui_image_std_t *rain = ui_weather_icon_get_mask(305U);
    const egui_image_std_t *snow = ui_weather_icon_get_mask(400U);
    const int16_t sun_x = smooth_lerp(10, 118, t, 2000U);
    const int16_t rain_y = smooth_lerp(24, 104, t, 1500U);
    const int16_t angle = static_cast<int16_t>((t * 360U / 7000U) % 360U);
    if (sun != nullptr)
    {
        egui_image_draw_image_resize_color(&sun->base, canvas, sun_x, 42, 40, 40,
                                           EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        egui_image_draw_image_resize_color(&sun->base, canvas, 140, 48, 36, 36,
                                           EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    }
    if (rain != nullptr)
    {
        egui_image_draw_image_resize_color(&rain->base, canvas, 188, rain_y, 40, 40,
                                           EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    }
    if (snow != nullptr)
    {
        egui_canvas_draw_image_rotate_color(canvas, &snow->base, 270, 80, angle,
                                            EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    }
}

void draw_native_text(egui_canvas_t *canvas)
{
    egui_canvas_draw_text(canvas, font12(), "12: ABCDEFGHIJKLMNOPQRSTUVWXYZ", 12, 32, EGUI_COLOR_BLACK,
                          EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, font16(), "16: abcdefghijklmnopqrstuvwxyz", 12, 54, EGUI_COLOR_BLACK,
                          EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, font18(), "18: 0123456789 !?.,:-+/", 12, 80, EGUI_COLOR_BLACK,
                          EGUI_ALPHA_100);
    egui_canvas_draw_text(canvas, font30(), "30: MONO1 1-BIT", 12, 108, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_alpha_mask(egui_canvas_t *canvas, uint32_t t)
{
    const int16_t pulse = smooth_lerp(0, 24, t, 1300U);
    egui_canvas_set_alpha(canvas, EGUI_ALPHA_30);
    egui_canvas_draw_rectangle_fill(canvas, 18, 38, 82, 92, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_set_alpha(canvas, EGUI_ALPHA_50);
    egui_canvas_draw_rectangle_fill(canvas, 108, 38, 82, 92, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_set_alpha(canvas, EGUI_ALPHA_80);
    egui_canvas_draw_rectangle_fill(canvas, 198, 38, 82, 92, EGUI_COLOR_BLACK, 140);
    egui_canvas_set_alpha(canvas, EGUI_ALPHA_100);
    egui_canvas_draw_circle(canvas, 332, 82, 34 + pulse, 4, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
    egui_canvas_draw_circle_fill(canvas, 332, 82, 16 + pulse, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw_mixed(egui_canvas_t *canvas, uint32_t t)
{
    for (int16_t x = 18; x < 366; x += 24)
    {
        const uint32_t period = static_cast<uint32_t>(1300 + (x % 5) * 130);
        const uint32_t shifted = t + static_cast<uint32_t>(x * 19);
        const int16_t y = smooth_lerp(42, 126, shifted, period);
        if (((x / 24) & 1) == 0)
        {
            egui_canvas_draw_circle(canvas, x, y, 10, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        }
        else
        {
            egui_canvas_draw_rectangle(canvas, x - 8, y - 8, 17, 17, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
        }
    }
    egui_canvas_draw_line(canvas, 18, 132, smooth_lerp(190, 366, t, 1600U), 132, 2, EGUI_COLOR_BLACK,
                          EGUI_ALPHA_100);
    egui_canvas_draw_round_rectangle(canvas, 92, 106, 200, 34, 14, 2, EGUI_COLOR_BLACK, EGUI_ALPHA_100);
}

void draw(egui_canvas_t *canvas)
{
    const uint32_t now = millis();
    const uint32_t elapsed = now - started_ms;
    draw_frame(canvas, elapsed);

    switch (scene_index)
    {
    case 0U:
        draw_points_lines(canvas, elapsed);
        break;
    case 1U:
        draw_rectangles(canvas, elapsed);
        break;
    case 2U:
        draw_round_rectangles(canvas, elapsed);
        break;
    case 3U:
        draw_circles(canvas, elapsed);
        break;
    case 4U:
        draw_arcs(canvas, elapsed);
        break;
    case 5U:
        draw_ellipses(canvas, elapsed);
        break;
    case 6U:
        draw_triangles(canvas, elapsed);
        break;
    case 7U:
        draw_polygons(canvas, elapsed);
        break;
    case 8U:
        draw_polylines(canvas, elapsed);
        break;
    case 9U:
        draw_beziers(canvas, elapsed);
        break;
    case 10U:
        draw_gradients(canvas, elapsed);
        break;
    case 11U:
        draw_native_images(canvas, elapsed);
        break;
    case 12U:
        draw_native_text(canvas);
        break;
    case 13U:
        draw_alpha_mask(canvas, elapsed);
        break;
    default:
        draw_mixed(canvas, elapsed);
        break;
    }
    draw_scene_transition(canvas, elapsed);
}

void init()
{
    started_ms = millis();
    scene_index = 0U;
    gui_egui_view_init(&page_view, egui_port_core(), draw);
}

void enter()
{
    started_ms = millis();
    last_render_ms = started_ms;
    scene_index = 0U;
}

void exit() {}

bool key_consume(const KeyEvent &event)
{
    if (event.id == KeyId::Right && event.gesture == KeyGesture::LongPress)
    {
        gui_page_back();
    }
    return true;
}

bool service()
{
    const uint32_t now = millis();
    const uint8_t next_scene =
            static_cast<uint8_t>(((now - started_ms) / SCENE_INTERVAL_MS) % SCENE_COUNT);
    if (next_scene != scene_index)
    {
        scene_index = next_scene;
        Serial.printf("[SELFTEST] scene=%u/%u name=%s\n", static_cast<unsigned>(scene_index + 1U),
                      static_cast<unsigned>(SCENE_COUNT), SCENE_NAMES[scene_index]);
    }
    /* This deliberately heavy full-screen render benchmark is capped at 25 Hz.
     * Spring widget pages still run at the configured 51 Hz; this page isolates
     * CPU cost from large animated scenes and keeps its refreshes event-driven. */
    if (now - last_render_ms >= STRESS_RENDER_INTERVAL_MS)
    {
        last_render_ms = now;
        return true;
    }
    return false;
}

bool update_status(const PlayerStatus &) { return false; }

GuiPageDescriptor descriptor = {
        UiPage::MonoSelfTest,
        init,
        enter,
        exit,
        key_consume,
        service,
        update_status,
        EGUI_VIEW_OF(&page_view),
        "mono1-selftest",
        false,
        false,
};
}

GuiPageDescriptor &ui_mono1_selftest_page_descriptor()
{
    return descriptor;
}

#else

GuiPageDescriptor &ui_mono1_selftest_page_descriptor()
{
    static GuiPageDescriptor unused = {};
    return unused;
}

#endif
