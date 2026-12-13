#ifndef COMPANION_U5_LVGL_SW_BLEND_H
#define COMPANION_U5_LVGL_SW_BLEND_H

#include "lvgl.h"

/* Keep the software renderer, changing only its synchronous solid-mask fill. */
void companion_u5_lvgl_sw_draw_ctx_init(lv_disp_drv_t *driver, lv_draw_ctx_t *context);

#endif
