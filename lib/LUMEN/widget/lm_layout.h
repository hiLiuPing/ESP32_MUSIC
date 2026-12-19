#ifndef LM_LAYOUT_H
#define LM_LAYOUT_H

#include "lm_config.h"

/* Shared visual tokens for the 384x168 product layout. */
#define LM_UI_MARGIN_X       ((float)(LM_APP_W > 256 ? 12 : 6))
#define LM_UI_STATUS_H       ((float)(LM_APP_H > 100 ? 16 : 10))
#define LM_UI_TITLE_H        ((float)(LM_APP_H > 100 ? 22 : 14))
#define LM_UI_ROW_H          ((float)(LM_APP_H > 100 ? 31 : 18))
#define LM_UI_ROW_GAP        ((float)(LM_APP_H > 100 ? 2 : 1))
#define LM_UI_VISIBLE_ROWS   ((float)(LM_APP_H > 100 ? 4 : 3))
#define LM_UI_CONTROL_H      ((float)(LM_APP_H > 100 ? 14 : 9))
#define LM_UI_ICON_MAIN      ((float)(LM_APP_H > 100 ? 42 : 26))
#define LM_UI_ICON_SMALL     ((float)(LM_APP_H > 100 ? 24 : 15))
#define LM_UI_SCROLLBAR_W    ((float)(LM_APP_H > 100 ? 4 : 3))
#define LM_UI_CORNER_R       ((float)(LM_APP_H > 100 ? 4 : 2))
#define LM_UI_DIVIDER_Y      (LM_UI_TITLE_H - 2)

#endif
