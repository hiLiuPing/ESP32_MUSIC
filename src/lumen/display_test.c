#include "lumen/display_test.h"

#include <stdio.h>
#include "demo/apps.h"
#include "lm_fonts.h"
#include "lm_math.h"

typedef struct {
    lm_page_t base;
    uint8_t mode;
    float elapsed;
    lm_spring_t x;
    lm_spring_t y;
} display_test_t;

static display_test_t s_test;

static void enter(lm_page_t *page)
{
    display_test_t *test = (display_test_t *)page;
    test->mode = 0;
    test->elapsed = 0.f;
    lm_spring_init(&test->x, LM_MOTION_CAROUSEL, 0.f, (float)LM_APP_W);
    lm_spring_init(&test->y, LM_MOTION_CAROUSEL, 0.f, (float)LM_APP_H);
}

static bool key(lm_page_t *page, lm_event_t event)
{
    display_test_t *test = (display_test_t *)page;
    if ((event.key == LM_KEY_PREV || event.key == LM_KEY_NEXT) && lm_ev_step(event)) {
        const int direction = event.key == LM_KEY_PREV ? -1 : 1;
        test->mode = (uint8_t)((test->mode + 3U + (uint8_t)direction) % 3U);
        lm_haptic(page->ui);
        return true;
    }
    if (event.key == LM_KEY_OK && event.kind == LM_PRESS) {
        lm_push(page->ui, app_home(false), LM_TR_FADE);
        return true;
    }
    return false;
}

static void update(lm_page_t *page, float dt)
{
    display_test_t *test = (display_test_t *)page;
    test->elapsed += dt;
    if (test->elapsed >= 1.25f) {
        test->elapsed -= 1.25f;
        lm_spring_set(&test->x, test->x.target < 0.5f ? 1.f : 0.f);
        lm_spring_set(&test->y, test->y.target < 0.5f ? 1.f : 0.f);
    }
    lm_spring_update(&test->x, dt);
    lm_spring_update(&test->y, dt);
}

static void corner_marker(lm_gfx_t *g, int x, int y, int size)
{
    lm_frame(g, (float)x, (float)y, (float)size, (float)size);
    lm_box(g, (float)(x + 2), (float)(y + 2), 2, 2);
}

static void render(lm_page_t *page, lm_gfx_t *g)
{
    display_test_t *test = (display_test_t *)page;
    const int header = LM_APP_H > 100 ? 30 : 15;
    const int footer = LM_APP_H > 100 ? 16 : 9;
    const int area_y = header + (LM_APP_H > 100 ? 18 : 2);
    const int area_h = LM_APP_H - area_y - footer - 4;
    const int marker = LM_APP_H > 100 ? 14 : 8;
    char resolution[32];
    snprintf(resolution, sizeof(resolution), "%u x %u  /  MONO1",
             (unsigned)LM_W, (unsigned)LM_H);

    lm_gfx_mode(g, LM_SET);
    lm_frame(g, 1, 1, LM_W - 2, LM_H - 2);
    lm_hline(g, 8, (float)header, LM_W - 16);
    lm_font(g, LM_FONT_LOGO);
    lm_text(g, 10, 6, "LUMEN DISPLAY TEST");

    lm_font(g, LM_FONT_TINY);
    lm_text(g, 10, header > 20 ? 23 : 7, resolution);

    lm_font(g, LM_FONT_UI);
    const char *mode = test->mode == 0 ? "HORIZONTAL" : test->mode == 1 ? "VERTICAL" : "BOTH AXES";
    lm_text(g, 10, header + 5, mode);

    /* Page lines and asymmetric corner markers expose row order, rotation,
     * and 8-pixel page-boundary errors on the physical panel. */
    for (int y = area_y; y < area_y + area_h; y += 8)
        lm_dotted_hline(g, 2, (float)y, LM_W - 4, 4);
    for (int x = 0; x < LM_W; x += LM_W > 256 ? 48 : 16)
        lm_dotted_vline(g, (float)x, (float)area_y, (float)area_h, 4);
    corner_marker(g, 4, area_y + 3, marker);
    corner_marker(g, LM_W - marker - 4, area_y + 3, marker);
    corner_marker(g, 4, area_y + area_h - marker - 3, marker);
    corner_marker(g, LM_W - marker - 4, area_y + area_h - marker - 3, marker);

    const int block = LM_APP_H > 100 ? 24 : 12;
    const int x_range = lm_maxi(1, LM_W - block - 8);
    const int y_range = lm_maxi(1, area_h - block - 6);
    const int bx = 4 + lm_roundi(lm_clamp01(test->x.value) * (float)x_range);
    const int by = area_y + 3 + lm_roundi(lm_clamp01(test->y.value) * (float)y_range);
    if (test->mode == 0 || test->mode == 2)
        lm_rbox(g, (float)bx, (float)(area_y + area_h / 2 - block / 2), block, block, 3);
    if (test->mode == 1 || test->mode == 2)
        lm_rbox(g, (float)(LM_W / 2 - block / 2), (float)by, block, block, 3);
    lm_pixel(g, (float)(LM_W / 2), (float)(area_y + area_h / 2));

    lm_font(g, LM_FONT_TINY);
    lm_text(g, 10, LM_H - footer + 3, "UP/DOWN: MODE   OK: OPEN THEME");
}

static const lm_page_ops_t OPS = {
    enter, 0, 0, key, update, render, 0, 0
};

lm_page_t *lumen_display_test_page(void)
{
    s_test.base.ops = &OPS;
    s_test.base.title = "Display Test";
    return &s_test.base;
}
