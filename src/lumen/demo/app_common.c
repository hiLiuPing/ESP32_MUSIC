#include <stdio.h>

#include "apps.h"
#include "lm_fonts.h"
#include "lm_layout.h"
#include "lm_widgets.h"

const int32_t app_defaults[S_COUNT] = {
    [LM_S_BRIGHTNESS] = 80,
    [LM_S_INVERT]     = 0,
    [LM_S_AUTOSLEEP]  = 30,
    [LM_S_MOTION]     = 100,
    [LM_S_VIBRATE]    = 1,
    [S_SOUND]         = 1,
    [S_WIFI]          = 0,
};

/* time on the left, radios + battery on the right */
void app_status_bar(lm_ui_t *ui, lm_gfx_t *g, float y)
{
    lm_datetime_t now;
    lm_now(ui, &now);
    char t[8];
    snprintf(t, sizeof(t), "%02d:%02d", now.hour, now.min);
    lm_font(g, LM_FONT_TINY);
    lm_text(g, LM_UI_MARGIN_X, y + 2, t);
    const float battery_w = LM_UI_CONTROL_H * 1.15f;
    float x = LM_APP_W - LM_UI_MARGIN_X - battery_w;
    lm_draw_battery(g, x, y + 2, 0.72f);
    x -= 12;
    lm_draw_wifi(g, x, y + 7, lm_setting(ui, S_WIFI) != 0);
    if (!lm_setting(ui, S_SOUND)) {                   /* muted speaker */
        x -= 10;
        lm_box(g, x, y + 4, 3, 5);
        lm_line(g, x + 3, y + 4, x + 7, y + 1);
        lm_line(g, x + 3, y + 8, x + 7, y + 11);
        lm_vline(g, x + 7, y + 3, 8);
        lm_gfx_mode(g, LM_XOR);
        lm_line(g, x + 2, y + 1, x + 8, y + 11);
        lm_gfx_mode(g, LM_SET);
    }
}
