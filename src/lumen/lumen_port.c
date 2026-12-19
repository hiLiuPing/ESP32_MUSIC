#include "lumen/lumen_port.h"
#include "lumen/display_test.h"

#include <string.h>

#include "demo/apps.h"
#include "lm_ui.h"
#include "lumen/st7305_bridge.h"

#ifndef LUMEN_DISPLAY_TEST_ENABLE
#define LUMEN_DISPLAY_TEST_ENABLE 0
#endif

static lm_ui_t s_ui;

static uint32_t port_millis(void *ctx)
{
    (void)ctx;
    return lumen_st7305_millis();
}

static uint8_t port_keys(void *ctx)
{
    (void)ctx;
    return lumen_st7305_read_keys();
}

static bool port_settings_load(void *ctx, int32_t *values, int count)
{
    (void)ctx;
    (void)values;
    (void)count;
    return false;
}

static void port_settings_save(void *ctx, const int32_t *values, int count)
{
    (void)ctx;
    (void)values;
    (void)count;
}

static void port_flush(void *ctx, const uint8_t *fb, uint32_t pages)
{
    (void)ctx;
    lumen_st7305_flush(fb, pages);
}

static void port_power(void *ctx, bool on)
{
    (void)ctx;
    lumen_st7305_set_power(on ? 1U : 0U);
}

void lumen_port_start(void)
{
    static const lm_port_t port = {
        .ctx = 0,
        .millis = port_millis,
        .read_keys = port_keys,
        .haptic = 0,
        .rtc_get = 0,
        .settings_load = port_settings_load,
        .settings_save = port_settings_save,
        .flush = port_flush,
        .set_contrast = 0,
        .set_power = port_power,
        .key_layout = LM_LAYOUT_3KEY,
    };

    static const int32_t defaults[S_COUNT] = {
        [LM_S_BRIGHTNESS] = 80,
        [LM_S_INVERT] = 0,
        [LM_S_AUTOSLEEP] = 30,
        [LM_S_MOTION] = 100,
        [LM_S_VIBRATE] = 0,
        [S_SOUND] = 1,
        [S_WIFI] = 0,
    };

    lumen_st7305_init();
    lm_ui_init(&s_ui, &port, defaults, S_COUNT);
#if LUMEN_DISPLAY_TEST_ENABLE
    lm_ui_start(&s_ui, lumen_display_test_page());
#else
    lm_ui_start(&s_ui, app_home(true));
#endif
}

void lumen_port_tick(void)
{
    lm_ui_tick(&s_ui);
}

bool lumen_port_is_home(void)
{
    lm_page_t *page = lm_top(&s_ui);
    return page != 0 && page->title != 0 && strcmp(page->title, "Home") == 0;
}
