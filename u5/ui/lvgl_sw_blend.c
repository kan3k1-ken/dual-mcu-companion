#include "lvgl_sw_blend.h"

#include "src/core/lv_refr.h"
#include "src/draw/sw/lv_draw_sw.h"

#include <stdint.h>
#include <string.h>

#if LV_COLOR_DEPTH == 16 && LV_COLOR_16_SWAP == 0 && LV_COLOR_MIX_ROUND_OFS == 0
typedef struct {
    uint16_t destination;
    lv_color_t result;
    lv_opa_t mask;
} mask_mix_cache_t;

static inline lv_color_t mix_mask_color(uint32_t source, lv_color_t destination, lv_opa_t mask) {
    /* Exactly LVGL 8.3's SWAP0/ROUND0 formula, including its alpha rounding.
     * Only the invariant source expansion is moved out of the pixel loop. */
    const uint32_t opacity = ((uint32_t)mask + 4U) >> 3U;
    const uint32_t background =
        ((uint32_t)destination.full | ((uint32_t)destination.full << 16U)) & 0x07e0f81fU;
    const uint32_t mixed = ((((source - background) * opacity) >> 5U) + background) & 0x07e0f81fU;
    lv_color_t result;
    result.full = (uint16_t)((mixed >> 16U) | mixed);
    return result;
}

static inline void fill_mask_pixel(lv_color_t *destination, lv_opa_t mask, lv_color_t color,
                                   uint32_t source, mask_mix_cache_t *cache) {
    if (mask == LV_OPA_TRANSP) {
        return;
    }
    if (mask == LV_OPA_COVER) {
        *destination = color;
        return;
    }
    const uint16_t previous = destination->full;
    if (cache->mask != mask || cache->destination != previous) {
        cache->result = mix_mask_color(source, *destination, mask);
        cache->destination = previous;
        cache->mask = mask;
    }
    *destination = cache->result;
}

static void fill_opaque_mask(lv_color_t *destination, int32_t destination_stride,
                             const lv_opa_t *mask, int32_t mask_stride, const lv_area_t *area,
                             lv_color_t color) {
    const int32_t width = lv_area_get_width(area);
    const int32_t height = lv_area_get_height(area);
    const uint32_t source = ((uint32_t)color.full | ((uint32_t)color.full << 16U)) & 0x07e0f81fU;
    const uint32_t solid_pair = (uint32_t)color.full | ((uint32_t)color.full << 16U);
    mask_mix_cache_t cache = {0U, {.full = 0U}, LV_OPA_TRANSP};
    for (int32_t y = 0; y < height; ++y) {
        int32_t x = 0;
        /* Match upstream's aligned mask loads, including odd clipped rows. */
        while (x < width && ((uintptr_t)(mask + x) & 3U) != 0U) {
            fill_mask_pixel(destination + x, mask[x], color, source, &cache);
            ++x;
        }
        for (; x <= width - 4; x += 4) {
            uint32_t masks;
            /* Fixed-size memcpy avoids aliasing and alignment assumptions. */
            (void)memcpy(&masks, mask + x, sizeof(masks));
            if (masks == UINT32_MAX) {
                if (((uintptr_t)(destination + x) & 3U) != 0U) {
                    destination[x] = color;
                    (void)memcpy(destination + x + 1, &solid_pair, sizeof(solid_pair));
                    destination[x + 3] = color;
                } else {
                    (void)memcpy(destination + x, &solid_pair, sizeof(solid_pair));
                    (void)memcpy(destination + x + 2, &solid_pair, sizeof(solid_pair));
                }
            } else if (masks != 0U) {
                fill_mask_pixel(destination + x, mask[x], color, source, &cache);
                fill_mask_pixel(destination + x + 1, mask[x + 1], color, source, &cache);
                fill_mask_pixel(destination + x + 2, mask[x + 2], color, source, &cache);
                fill_mask_pixel(destination + x + 3, mask[x + 3], color, source, &cache);
            }
        }
        for (; x < width; ++x) {
            fill_mask_pixel(destination + x, mask[x], color, source, &cache);
        }
        destination += destination_stride;
        mask += mask_stride;
    }
}

static inline void fill_alpha_mask_pixel(lv_color_t *destination, lv_opa_t mask, lv_opa_t opacity,
                                         lv_color_t color, uint32_t source,
                                         mask_mix_cache_t *cache) {
    if (mask == LV_OPA_TRANSP) {
        return;
    }
    /* A fully covered mask uses the descriptor opacity directly upstream;
     * multiplying it by 255 and shifting would introduce a one-step error. */
    const lv_opa_t alpha =
        mask == LV_OPA_COVER ? opacity : (lv_opa_t)(((uint32_t)mask * opacity) >> 8U);
    fill_mask_pixel(destination, alpha, color, source, cache);
}

static void fill_alpha_mask(lv_color_t *destination, int32_t destination_stride,
                            const lv_opa_t *mask, int32_t mask_stride, const lv_area_t *area,
                            lv_color_t color, lv_opa_t opacity) {
    const int32_t width = lv_area_get_width(area);
    const int32_t height = lv_area_get_height(area);
    const uint32_t source = ((uint32_t)color.full | ((uint32_t)color.full << 16U)) & 0x07e0f81fU;
    mask_mix_cache_t cache = {0U, {.full = 0U}, LV_OPA_TRANSP};
    for (int32_t y = 0; y < height; ++y) {
        int32_t x = 0;
        while (x < width && ((uintptr_t)(mask + x) & 3U) != 0U) {
            fill_alpha_mask_pixel(destination + x, mask[x], opacity, color, source, &cache);
            ++x;
        }
        for (; x <= width - 4; x += 4) {
            uint32_t masks;
            (void)memcpy(&masks, mask + x, sizeof(masks));
            if (masks == UINT32_MAX) {
                fill_mask_pixel(destination + x, opacity, color, source, &cache);
                fill_mask_pixel(destination + x + 1, opacity, color, source, &cache);
                fill_mask_pixel(destination + x + 2, opacity, color, source, &cache);
                fill_mask_pixel(destination + x + 3, opacity, color, source, &cache);
            } else if (masks != 0U) {
                fill_alpha_mask_pixel(destination + x, mask[x], opacity, color, source, &cache);
                fill_alpha_mask_pixel(destination + x + 1, mask[x + 1], opacity, color, source,
                                      &cache);
                fill_alpha_mask_pixel(destination + x + 2, mask[x + 2], opacity, color, source,
                                      &cache);
                fill_alpha_mask_pixel(destination + x + 3, mask[x + 3], opacity, color, source,
                                      &cache);
            }
        }
        for (; x < width; ++x) {
            fill_alpha_mask_pixel(destination + x, mask[x], opacity, color, source, &cache);
        }
        destination += destination_stride;
        mask += mask_stride;
    }
}

static void blend_solid_mask(lv_draw_ctx_t *context, const lv_draw_sw_blend_dsc_t *descriptor) {
    if (descriptor->mask_buf != NULL && descriptor->mask_res == LV_DRAW_MASK_RES_TRANSP) {
        return;
    }
    if (descriptor->blend_mode != LV_BLEND_MODE_NORMAL || descriptor->src_buf != NULL ||
        descriptor->mask_buf == NULL || descriptor->mask_res == LV_DRAW_MASK_RES_FULL_COVER) {
        lv_draw_sw_blend_basic(context, descriptor);
        return;
    }
    const lv_disp_t *display = _lv_refr_get_disp_refreshing();
    if (display == NULL || display->driver->set_px_cb != NULL ||
        display->driver->screen_transp != 0U) {
        lv_draw_sw_blend_basic(context, descriptor);
        return;
    }
    lv_area_t clipped;
    if (!_lv_area_intersect(&clipped, descriptor->blend_area, context->clip_area)) {
        return;
    }
    const int32_t destination_stride = lv_area_get_width(context->buf_area);
    const int32_t mask_stride = lv_area_get_width(descriptor->mask_area);
    lv_color_t *destination = (lv_color_t *)context->buf +
                              destination_stride * (clipped.y1 - context->buf_area->y1) +
                              (clipped.x1 - context->buf_area->x1);
    const lv_opa_t *mask = descriptor->mask_buf +
                           mask_stride * (clipped.y1 - descriptor->mask_area->y1) +
                           (clipped.x1 - descriptor->mask_area->x1);
    if (descriptor->opa >= LV_OPA_MAX) {
        fill_opaque_mask(destination, destination_stride, mask, mask_stride, &clipped,
                         descriptor->color);
    } else {
        fill_alpha_mask(destination, destination_stride, mask, mask_stride, &clipped,
                        descriptor->color, descriptor->opa);
    }
}
#endif

void companion_u5_lvgl_sw_draw_ctx_init(lv_disp_drv_t *driver, lv_draw_ctx_t *context) {
    lv_draw_sw_init_ctx(driver, context);
#if LV_COLOR_DEPTH == 16 && LV_COLOR_16_SWAP == 0 && LV_COLOR_MIX_ROUND_OFS == 0
    ((lv_draw_sw_ctx_t *)context)->blend = blend_solid_mask;
#endif
}
