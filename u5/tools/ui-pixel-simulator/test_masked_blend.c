#include "lvgl_sw_blend.h"
#include "src/core/lv_refr.h"
#include "src/draw/sw/lv_draw_sw.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 29, HEIGHT = 8, PIXELS = WIDTH * HEIGHT, GUARD = 32 };
static uint32_t random_state = 0x5a29c417U;
static uint32_t compared_cases;

static uint32_t random_word(void) {
    random_state ^= random_state << 13U;
    random_state ^= random_state >> 17U;
    random_state ^= random_state << 5U;
    return random_state;
}

static void flush_now(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *pixels) {
    (void)area;
    (void)pixels;
    lv_disp_flush_ready(driver);
}

static void set_pixel(lv_disp_drv_t *driver, uint8_t *buffer, lv_coord_t width, lv_coord_t x,
                      lv_coord_t y, lv_color_t color, lv_opa_t opacity) {
    (void)driver;
    lv_color_t *pixel = (lv_color_t *)buffer + width * y + x;
    *pixel = lv_color_mix(color, *pixel, opacity);
}

static void compare_fill(lv_disp_t *display, lv_draw_sw_ctx_t *context, uint32_t sample,
                         lv_opa_t opacity, int constant_mask) {
    lv_area_t buffer_area = {10, 20, 38, 27};
    const lv_area_t mask_area = {9, 19, 39, 28};
    const lv_area_t clip = {(lv_coord_t)(10U + sample % 7U), (lv_coord_t)(20U + sample % 3U),
                            (lv_coord_t)(38U - sample % 11U), (lv_coord_t)(27U - sample % 2U)};
    lv_color_t actual[PIXELS + 2 * GUARD];
    lv_color_t reference[PIXELS + 2 * GUARD];
    lv_color_t image[PIXELS];
    lv_opa_t masks[31 * 10 + 3];
    for (size_t i = 0U; i < PIXELS + 2 * GUARD; ++i) {
        actual[i].full = sample % 3U == 0U ? 0x5aadU : (uint16_t)random_word();
    }
    (void)memcpy(reference, actual, sizeof(actual));
    for (size_t i = 0U; i < PIXELS; ++i) {
        image[i].full = (uint16_t)random_word();
    }
    for (size_t i = 0U; i < sizeof(masks); ++i) {
        const unsigned pattern = sample % 6U;
        masks[i] = constant_mask >= 0 ? (lv_opa_t)constant_mask
                   : pattern == 0U    ? 0U
                   : pattern == 1U    ? 255U
                   : pattern == 2U    ? 128U
                   : pattern == 3U    ? (lv_opa_t)(i / 4U)
                   : pattern == 4U    ? (lv_opa_t)i
                                      : (lv_opa_t)random_word();
    }
    lv_draw_sw_blend_dsc_t descriptor;
    (void)memset(&descriptor, 0, sizeof(descriptor));
    descriptor.blend_area = &buffer_area;
    descriptor.mask_area = &mask_area;
    descriptor.mask_buf = masks + sample % 4U;
    descriptor.mask_res = LV_DRAW_MASK_RES_CHANGED;
    descriptor.opa = opacity;
    descriptor.color.full = (uint16_t)random_word();
    descriptor.blend_mode = LV_BLEND_MODE_NORMAL;
    display->driver->set_px_cb = NULL;
    if (constant_mask < 0) {
        descriptor.mask_buf = sample % 13U == 0U ? NULL : descriptor.mask_buf;
        descriptor.mask_res = sample % 17U == 0U   ? LV_DRAW_MASK_RES_TRANSP
                              : sample % 19U == 0U ? LV_DRAW_MASK_RES_FULL_COVER
                                                   : LV_DRAW_MASK_RES_CHANGED;
        descriptor.src_buf = sample % 11U == 0U ? image : NULL;
        descriptor.blend_mode = sample % 23U == 0U   ? LV_BLEND_MODE_ADDITIVE
                                : sample % 29U == 0U ? LV_BLEND_MODE_SUBTRACTIVE
                                : sample % 31U == 0U ? LV_BLEND_MODE_MULTIPLY
                                                     : LV_BLEND_MODE_NORMAL;
        display->driver->set_px_cb = sample % 37U == 0U ? set_pixel : NULL;
    }
    context->base_draw.buf = actual + GUARD;
    context->base_draw.buf_area = &buffer_area;
    context->base_draw.clip_area = &clip;
    lv_draw_ctx_t reference_context = context->base_draw;
    reference_context.buf = reference + GUARD;
    context->blend(&context->base_draw, &descriptor);
    lv_draw_sw_blend_basic(&reference_context, &descriptor);
    if (memcmp(actual, reference, sizeof(actual)) != 0) {
        (void)fprintf(stderr, "masked fill differs from upstream: case=%lu opa=%u mask=%d\n",
                      (unsigned long)sample, (unsigned)opacity, constant_mask);
        exit(EXIT_FAILURE);
    }
    ++compared_cases;
}

int main(void) {
    static lv_color_t pixels[PIXELS];
    if (LV_COLOR_DEPTH != 16 || LV_COLOR_16_SWAP != 0 || LV_COLOR_MIX_ROUND_OFS != 0) {
        return EXIT_FAILURE;
    }
    lv_init();
    lv_disp_draw_buf_t draw;
    lv_disp_drv_t driver;
    lv_disp_draw_buf_init(&draw, pixels, NULL, PIXELS);
    lv_disp_drv_init(&driver);
    driver.hor_res = WIDTH;
    driver.ver_res = HEIGHT;
    driver.draw_buf = &draw;
    driver.flush_cb = flush_now;
    lv_disp_t *display = lv_disp_drv_register(&driver);
    if (display == NULL) {
        return EXIT_FAILURE;
    }
    _lv_refr_set_disp_refreshing(display);
    lv_draw_sw_ctx_t context;
    companion_u5_lvgl_sw_draw_ctx_init(display->driver, &context.base_draw);
    for (unsigned opacity = 0U; opacity < 256U; ++opacity) {
        for (unsigned mask = 0U; mask < 256U; ++mask) {
            compare_fill(display, &context, opacity * 256U + mask, (lv_opa_t)opacity, (int)mask);
        }
    }
    for (uint32_t sample = 0U; sample < 30000U; ++sample) {
        compare_fill(display, &context, sample, (lv_opa_t)random_word(), -1);
    }
    _lv_refr_set_disp_refreshing(NULL);
    (void)printf("PASS: %lu guarded upstream fills; all 65536 opacity/mask pairs, odd strides, "
                 "clipping, unaligned masks and fallback modes\n",
                 (unsigned long)compared_cases);
    return EXIT_SUCCESS;
}
