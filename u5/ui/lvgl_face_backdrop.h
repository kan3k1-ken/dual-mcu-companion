#ifndef COMPANION_U5_LVGL_FACE_BACKDROP_H
#define COMPANION_U5_LVGL_FACE_BACKDROP_H

#include "lvgl.h"
#include "lvgl_color_tokens.h"
#include "src/core/lv_refr.h"
#include "src/draw/sw/lv_draw_sw.h"

#include <stdint.h>
#include <string.h>

/* This reference is the original face-panel callback. Keep it available for
 * regeneration and for contexts that cannot use the fixed opaque backdrop. */
static inline void companion_u5_face_backdrop_reference(lv_draw_ctx_t *ctx, const lv_area_t *area) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(COMPANION_U5_UI_COLOR_PANEL_BLUE);
    d.bg_opa = (lv_opa_t)89U;
    d.border_width = 0;
    d.radius = 40;
    lv_area_t inner = {area->x1 + 14, area->y1 + 10, area->x2 - 14, area->y2 - 10};
    lv_draw_rect(ctx, &d, &inner);
    d.bg_color = lv_color_hex(COMPANION_U5_UI_COLOR_PANEL_BLUE_DARK);
    d.bg_opa = (lv_opa_t)64U;
    d.radius = 34;
    inner.x1 += 14;
    inner.y1 += 8;
    inner.x2 -= 14;
    inner.y2 -= 8;
    lv_draw_rect(ctx, &d, &inner);
    d.bg_opa = LV_OPA_80;
    d.radius = 30;
    inner.x1 += 16;
    inner.y1 += 10;
    inner.x2 -= 16;
    inner.y2 -= 10;
    lv_draw_rect(ctx, &d, &inner);
}

#if !defined(COMPANION_U5_FACE_BACKDROP_REFERENCE) && LV_COLOR_DEPTH == 16 &&                      \
    LV_COLOR_16_SWAP == 0 && LV_COLOR_MIX_ROUND_OFS == 0
#include "lvgl_face_backdrop_data.h"
_Static_assert(sizeof(lv_color_t) == sizeof(uint16_t), "Backdrop requires RGB565 pixels");
_Static_assert(COMPANION_U5_UI_COLOR_FACE == 0x141A23U &&
                   COMPANION_U5_UI_COLOR_PANEL_BLUE == 0x223149U &&
                   COMPANION_U5_UI_COLOR_PANEL_BLUE_DARK == 0x2B3D58U && LV_OPA_80 == 204,
               "Regenerate backdrop after changing the reference palette");
#endif

static inline void companion_u5_face_backdrop_draw(lv_draw_ctx_t *ctx, const lv_area_t *area) {
#if !defined(COMPANION_U5_FACE_BACKDROP_REFERENCE) && LV_COLOR_DEPTH == 16 &&                      \
    LV_COLOR_16_SWAP == 0 && LV_COLOR_MIX_ROUND_OFS == 0
    const lv_disp_t *display = _lv_refr_get_disp_refreshing();
    if (lv_area_get_width(area) == 188 && lv_area_get_height(area) == 128 &&
        ctx->draw_rect == lv_draw_sw_rect && ctx->buf != NULL && ctx->buf_area != NULL &&
        ctx->clip_area != NULL && display != NULL && display->driver->set_px_cb == NULL &&
        display->driver->screen_transp == 0U && !lv_draw_mask_is_any(area)) {
        lv_area_t clipped;
        if (!_lv_area_intersect(&clipped, ctx->clip_area, ctx->buf_area))
            return;
        const int32_t stride = lv_area_get_width(ctx->buf_area);
        for (int32_t row = 0; row < 108; ++row) {
            const int32_t y = area->y1 + 10 + row;
            if (y < clipped.y1 || y > clipped.y2)
                continue;
            const companion_u5_face_backdrop_row_t *span = &companion_u5_face_backdrop_rows[row];
            int32_t left = area->x1 + 14 + span->left;
            int32_t right = area->x1 + 14 + span->right;
            if (left < clipped.x1)
                left = clipped.x1;
            if (right > clipped.x2)
                right = clipped.x2;
            if (left > right)
                continue;
            const uint16_t *source = companion_u5_face_backdrop_pixels + span->offset + left -
                                     (area->x1 + 14 + span->left);
            lv_color_t *destination = (lv_color_t *)ctx->buf + (y - ctx->buf_area->y1) * stride +
                                      left - ctx->buf_area->x1;
            (void)memcpy(destination, source, (size_t)(right - left + 1) * sizeof(*source));
        }
        return;
    }
#endif
    companion_u5_face_backdrop_reference(ctx, area);
}

#endif
