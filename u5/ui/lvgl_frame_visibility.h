#ifndef COMPANION_U5_LVGL_FRAME_VISIBILITY_H
#define COMPANION_U5_LVGL_FRAME_VISIBILITY_H

#include "lvgl_ui.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    COMPANION_U5_LVGL_DIRTY_NONE = 0U,
    COMPANION_U5_LVGL_DIRTY_FULL = 1U << 0,
    COMPANION_U5_LVGL_DIRTY_STATUS_RAIL = 1U << 1,
    COMPANION_U5_LVGL_DIRTY_FACE = 1U << 2,
    COMPANION_U5_LVGL_DIRTY_DETAIL = 1U << 3,
    COMPANION_U5_LVGL_DIRTY_GAME = 1U << 4,
    /* Menu selection and visible-card metadata changes stay inside the fixed
     * three-card window; page transitions still require a complete frame. */
    COMPANION_U5_LVGL_DIRTY_MENU = 1U << 5
} companion_u5_lvgl_dirty_region_t;

/* Return the smallest display region that can reflect a frame transition.
 * NULL/invalid previous frames require a full redraw. This function is pure:
 * it does not access LVGL, hardware, or mutable application state. */
uint8_t companion_u5_lvgl_frame_dirty(const companion_u5_lvgl_frame_t *previous,
                                      const companion_u5_lvgl_frame_t *next);

#ifdef __cplusplus
}
#endif

#endif
