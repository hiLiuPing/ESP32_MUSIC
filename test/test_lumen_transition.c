#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lm_ui.h"

static uint8_t captured[LM_FB_BYTES];
static int failures;

static void flush(void *ctx, const uint8_t *fb, uint32_t pages)
{
    (void)ctx;
    (void)pages;
    memcpy(captured, fb, sizeof(captured));
}

static void render_on(lm_page_t *page, lm_gfx_t *g)
{
    (void)page;
    lm_box(g, 0, 0, LM_W, LM_H);
}

static void render_off(lm_page_t *page, lm_gfx_t *g)
{
    (void)page;
    (void)g;
}

static const lm_page_ops_t ON_OPS = { 0, 0, 0, 0, 0, render_on, 0, 0 };
static const lm_page_ops_t OFF_OPS = { 0, 0, 0, 0, 0, render_off, 0, 0 };
static lm_page_t on_page = { &ON_OPS, "On", 0, 0 };
static lm_page_t off_page = { &OFF_OPS, "Off", 0, 0 };

static void step_until_settled(lm_ui_t *ui)
{
    for (int i = 0; i < 30; i++) lm_ui_step(ui, 0.05f);
}

static void expect(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        failures++;
        return;
    }
    printf("ok: %s\n", message);
}

static bool pixel(int x, int y) { return lm_buf_get(captured, x, y); }

static int count_rect(int x0, int y0, int x1, int y1)
{
    int count = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) count += pixel(x, y) ? 1 : 0;
    return count;
}

static void test_slide(lm_ui_t *ui, lm_tr_kind_t kind, bool vertical)
{
    memset(captured, 0, sizeof(captured));
    lm_push(ui, &off_page, kind);
    for (int i = 0; i < 5; i++) lm_ui_step(ui, 0.05f);
    if (vertical) {
        expect(count_rect(0, 0, LM_W, LM_H / 4) > 0,
               "vertical forward keeps the old top area");
        expect(count_rect(0, LM_H * 3 / 4, LM_W, LM_H) == 0,
               "vertical forward clears the incoming bottom area");
    } else {
        expect(count_rect(0, 0, LM_W / 4, LM_H) > 0,
               "horizontal forward keeps the old left area");
        expect(count_rect(LM_W * 3 / 4, 0, LM_W, LM_H) == 0,
               "horizontal forward clears the incoming right area");
    }

    step_until_settled(ui);
    expect(!pixel(LM_W / 2, LM_H / 2), "forward slide lands on the new page");

    lm_pop(ui);
    for (int i = 0; i < 5; i++) lm_ui_step(ui, 0.05f);
    if (vertical) {
        const int top = count_rect(0, 0, LM_W, LM_H / 4);
        expect(top > 0 && top < LM_W * (LM_H / 4),
               "vertical reverse blends the old top area");
        expect(count_rect(0, LM_H * 3 / 4, LM_W, LM_H) > 0,
               "vertical reverse restores the bottom area");
    } else {
        const int left = count_rect(0, 0, LM_W / 4, LM_H);
        expect(left > 0 && left < (LM_W / 4) * LM_H,
               "horizontal reverse blends the old left area");
        expect(count_rect(LM_W * 3 / 4, 0, LM_W, LM_H) > 0,
               "horizontal reverse restores the right area");
    }

    step_until_settled(ui);
    expect(pixel(LM_W / 2, LM_H / 2), "reverse slide lands on the original page");
}

int main(void)
{
    const int32_t defaults[LM_MAX_SETTINGS] = {
        [LM_S_BRIGHTNESS] = 80,
        [LM_S_AUTOSLEEP] = 0,
        [LM_S_MOTION] = 100,
    };
    const lm_port_t port = { .flush = flush };
    lm_ui_t ui;

    lm_ui_init(&ui, &port, defaults, LM_MAX_SETTINGS);
    lm_ui_start(&ui, &on_page);
    for (int i = 0; i < 20; i++) lm_ui_step(&ui, 0.05f);
    test_slide(&ui, LM_TR_SLIDE, false);
    test_slide(&ui, LM_TR_SLIDE_VERTICAL, true);
    puts("LUMEN transition tests completed");
    return failures == 0 ? 0 : 1;
}
