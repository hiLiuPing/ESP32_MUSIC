#include "lumen/display_test.h"

#include <stdio.h>
#include <string.h>

#include "demo/apps.h"
#include "lm_fonts.h"
#include "lm_math.h"

typedef struct {
    lm_page_t base;
    uint8_t pattern;
} display_test_t;

static display_test_t s_test;
static uint8_t s_bitmap[LM_FB_BYTES];

static void build_bitmap(uint8_t pattern)
{
    const int size = 48;
    const int cell = 8;
    const int x0 = LM_W - size - 20;
    const int y0 = (LM_H - size) / 2;

    memset(s_bitmap, 0, sizeof(s_bitmap));
    for (int cy = 0; cy < size / cell; ++cy) {
        for (int cx = 0; cx < size / cell; ++cx) {
            if (((cx + cy + pattern) & 1) == 0) {
                for (int py = 0; py < cell; ++py) {
                    for (int px = 0; px < cell; ++px)
                        lm_buf_put(s_bitmap, x0 + cx * cell + px,
                                   y0 + cy * cell + py, true);
                }
            }
        }
    }
    /* Asymmetric corner markers make orientation errors obvious. */
    lm_buf_put(s_bitmap, x0 + 1, y0 + 1, true);
    lm_buf_put(s_bitmap, x0 + 2, y0 + 1, true);
    lm_buf_put(s_bitmap, x0 + 1, y0 + 2, true);
}

static void enter(lm_page_t *page)
{
    display_test_t *test = (display_test_t *)page;
    build_bitmap(test->pattern);
}

static bool key(lm_page_t *page, lm_event_t event)
{
    display_test_t *test = (display_test_t *)page;
    if ((event.key == LM_KEY_PREV || event.key == LM_KEY_NEXT) && lm_ev_step(event)) {
        test->pattern ^= 1U;
        build_bitmap(test->pattern);
        lm_haptic(page->ui);
        return true;
    }
    if (event.key == LM_KEY_OK && event.kind == LM_PRESS) {
        lm_push(page->ui, app_home(false), LM_TR_FADE);
        return true;
    }
    return false;
}

static void render(lm_page_t *page, lm_gfx_t *g)
{
    (void)page;
    char resolution[32];
    snprintf(resolution, sizeof(resolution), "%u x %u  /  MONO1",
             (unsigned)LM_W, (unsigned)LM_H);
    lm_gfx_mode(g, LM_SET);
    lm_frame(g, 1, 1, LM_W - 2, LM_H - 2);
    lm_hline(g, 8, 36, LM_W - 16);
    lm_vline(g, LM_W - 91, 43, LM_H - 72);

    lm_font(g, LM_FONT_LOGO);
    lm_text(g, 12, 8, "LUMEN DISPLAY TEST");

    lm_font(g, LM_FONT_MID);
    lm_text(g, 12, 49, resolution);

    lm_font(g, LM_FONT_UI);
    lm_text(g, 12, 79, "TEXT: ABC xyz 0123456789");
    lm_text(g, 12, 96, "Image: native 1-bit checker");

    lm_buf_blit(g->target, s_bitmap, 0, 0, 1.f);
    lm_frame(g, LM_W - 72, (LM_H - 52) / 2, 52, 52);

    lm_font(g, LM_FONT_TINY);
    lm_text(g, 12, LM_H - 23, "LEFT/RIGHT: CHANGE  OK: OPEN DEMO");
}

static const lm_page_ops_t OPS = {
    enter, 0, 0, key, 0, render, 0, 0
};

lm_page_t *lumen_display_test_page(void)
{
    s_test.base.ops = &OPS;
    s_test.base.title = "Display Test";
    return &s_test.base;
}
