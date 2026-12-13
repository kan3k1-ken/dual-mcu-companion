#include "lvgl.h"
#include "src/misc/lv_gc.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void __real__lv_draw_mask_cleanup(void);

static const lv_coord_t working_set[] = {1, 2, 3, 7, 8, 9, 15, 21,
                                        25, 26, 28, 30, 34, 40, 44, 45};

static void require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        exit(EXIT_FAILURE);
    }
}

static void verify_idle_entries(void) {
    for (unsigned i = 0; i < LV_CIRCLE_CACHE_SIZE; ++i) {
        const _lv_draw_mask_radius_circle_dsc_t *entry = &LV_GC_ROOT(_lv_circle_cache[i]);
        require(entry->used_cnt == 0U, "a released mask still owns a cache reference");
        require(entry->life >= 0 && entry->life <= 1000, "cache aging escaped its bound");
    }
}

static void test_reuse(void) {
    const lv_area_t area = {0, 0, 127, 127};
    uint8_t *buffers[LV_CIRCLE_CACHE_SIZE];
    require(sizeof(working_set) / sizeof(working_set[0]) == LV_CIRCLE_CACHE_SIZE,
            "test must cover the complete measured working set");
    for (unsigned pass = 0; pass < 2048U; ++pass) {
        for (unsigned i = 0; i < LV_CIRCLE_CACHE_SIZE; ++i) {
            lv_draw_mask_radius_param_t mask;
            lv_draw_mask_radius_init(&mask, &area, working_set[i], false);
            require(mask.circle != NULL && mask.circle->radius == working_set[i],
                    "radius descriptor mismatch");
            if (pass == 0U) {
                buffers[i] = mask.circle->buf;
            } else {
                require(mask.circle->buf == buffers[i], "same radius was regenerated across frames");
            }
            require(mask.circle->used_cnt == 1U, "new mask did not own exactly one reference");
            lv_draw_mask_free_param(&mask);
        }
        _lv_draw_mask_cleanup();
        verify_idle_entries();
    }
    __real__lv_draw_mask_cleanup();
    for (unsigned i = 0; i < LV_CIRCLE_CACHE_SIZE; ++i) {
        require(LV_GC_ROOT(_lv_circle_cache[i]).buf == NULL, "real cleanup retained a buffer");
    }
}

static void render_mask(lv_coord_t radius, bool outer, uint8_t *output) {
    const lv_area_t area = {7, 11, 134, 106};
    lv_draw_mask_radius_param_t mask;
    lv_draw_mask_radius_init(&mask, &area, radius, outer);
    for (lv_coord_t y = 8; y < 110; ++y) {
        (void)memset(output + 1, 255, 136U);
        output[0] = mask.dsc.cb(output + 1, 3, y, 136, &mask);
        output += 137U;
    }
    lv_draw_mask_free_param(&mask);
}

static void test_alpha_equivalence(void) {
    static uint8_t cold[102U * 137U];
    static uint8_t warm[102U * 137U];
    for (lv_coord_t radius = -1; radius <= 80; ++radius) {
        for (unsigned outer = 0; outer < 2U; ++outer) {
            __real__lv_draw_mask_cleanup();
            render_mask(radius, outer != 0U, cold);
            __real__lv_draw_mask_cleanup();
            for (unsigned pass = 0; pass < 3U; ++pass) {
                render_mask(radius, outer != 0U, warm);
                require(memcmp(cold, warm, sizeof(cold)) == 0,
                        "cached radius changed mask alpha/result bytes");
                _lv_draw_mask_cleanup();
            }
            verify_idle_entries();
        }
    }
    __real__lv_draw_mask_cleanup();
}

static void test_live_references_and_eviction(void) {
    const lv_area_t area = {0, 0, 255, 255};
    lv_draw_mask_radius_param_t held[LV_CIRCLE_CACHE_SIZE];
    for (unsigned i = 0; i < LV_CIRCLE_CACHE_SIZE; ++i) {
        lv_draw_mask_radius_init(&held[i], &area, (lv_coord_t)(i + 1U), false);
    }
    _lv_draw_mask_cleanup();
    lv_draw_mask_radius_param_t shared;
    lv_draw_mask_radius_init(&shared, &area, 1, true);
    require(shared.circle == held[0].circle && shared.circle->used_cnt == 2U,
            "simultaneous masks did not share/recount the existing entry");
    lv_draw_mask_free_param(&shared);

    lv_draw_mask_radius_param_t overflow;
    lv_draw_mask_radius_init(&overflow, &area, 80, false);
    require(overflow.circle->life < 0, "full pinned cache did not use upstream transient fallback");
    for (unsigned i = 0; i < LV_CIRCLE_CACHE_SIZE; ++i) {
        require(held[i].circle->radius == (lv_coord_t)(i + 1U) && held[i].circle->used_cnt == 1U,
                "an active circle was freed or evicted");
        lv_draw_mask_free_param(&held[i]);
    }
    lv_draw_mask_free_param(&overflow);
    verify_idle_entries();
    for (lv_coord_t radius = 17; radius <= 120; ++radius) {
        lv_draw_mask_radius_param_t replacement;
        lv_draw_mask_radius_init(&replacement, &area, radius, false);
        require(replacement.circle->life >= 0, "unused bounded entry was not reused");
        lv_draw_mask_free_param(&replacement);
        _lv_draw_mask_cleanup();
        verify_idle_entries();
    }
    __real__lv_draw_mask_cleanup();
}

static double benchmark(bool retain) {
    const lv_area_t area = {0, 0, 127, 127};
    const clock_t start = clock();
    for (unsigned frame = 0; frame < 1000U; ++frame) {
        for (unsigned i = 0; i < LV_CIRCLE_CACHE_SIZE; ++i) {
            lv_draw_mask_radius_param_t mask;
            lv_draw_mask_radius_init(&mask, &area, working_set[i], false);
            lv_draw_mask_free_param(&mask);
        }
        if (retain) {
            _lv_draw_mask_cleanup();
        } else {
            __real__lv_draw_mask_cleanup();
        }
    }
    const double milliseconds = 1000.0 * (double)(clock() - start) / CLOCKS_PER_SEC;
    __real__lv_draw_mask_cleanup();
    return milliseconds;
}

int main(void) {
    lv_init();
    test_reuse();
    test_alpha_equivalence();
    test_live_references_and_eviction();
    const double cold_ms = benchmark(false);
    const double retained_ms = benchmark(true);
    (void)printf("PASS: real LVGL circle reuse, alpha equivalence, reference lifetime, eviction and cleanup\n");
    (void)printf("Advisory host-only 1000-frame mask initialization: cold %.3f ms, retained %.3f ms\n",
                 cold_ms, retained_ms);
    return EXIT_SUCCESS;
}
