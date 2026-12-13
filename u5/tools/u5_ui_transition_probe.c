#include "lvgl.h"
#include "lvgl_target_view.h"
#include "lvgl_ui.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PROBE_WIDTH 320
#define PROBE_HEIGHT 240
#define PROBE_DRAW_LINES 100

static lv_color_t g_framebuffer[PROBE_WIDTH * PROBE_HEIGHT];
static lv_color_t g_draw_buffer[PROBE_WIDTH * PROBE_DRAW_LINES];

static void flush_to_framebuffer(lv_disp_drv_t *driver, const lv_area_t *area,
                                 lv_color_t *colors) {
    if (driver == NULL || area == NULL || colors == NULL)
        return;
    for (lv_coord_t y = area->y1; y <= area->y2; y++) {
        for (lv_coord_t x = area->x1; x <= area->x2; x++) {
            if (x >= 0 && x < PROBE_WIDTH && y >= 0 && y < PROBE_HEIGHT)
                g_framebuffer[(size_t)y * PROBE_WIDTH + (size_t)x] = *colors;
            colors++;
        }
    }
    lv_disp_flush_ready(driver);
}

static void settle(void) {
    for (unsigned i = 0U; i < 8U; i++) {
        lv_tick_inc(16U);
        (void)lv_timer_handler();
    }
}

static companion_u5_lvgl_frame_t menu_frame(companion_u5_lvgl_menu_item_t item) {
    companion_u5_lvgl_frame_t frame = {0};
    frame.valid = true;
    frame.mode = COMPANION_U5_LVGL_MODE_STATUS;
    frame.page = COMPANION_U5_LVGL_PAGE_MENU;
    frame.menu_item = item;
    frame.language = COMPANION_U5_LVGL_LANGUAGE_ENGLISH;
    frame.safety_state = COMPANION_SAFETY_ACTIVE;
    frame.device_status = COMPANION_U5_DEVICE_STATUS_NOMINAL;
    frame.environment_sample_valid = true;
    frame.temperature_centi_c = 2375;
    frame.humidity_centipercent = 4810U;
    frame.tof_valid = true;
    frame.tof_distance_mm = 640U;
    frame.imu_valid = true;
    frame.imu_stable = true;
    frame.s3_network_available = true;
    frame.esp12f_network_available = true;
    (void)snprintf(frame.device_text, sizeof(frame.device_text), "READY");
    (void)snprintf(frame.safety_text, sizeof(frame.safety_text), "SAFE");
    (void)snprintf(frame.action_text, sizeof(frame.action_text), "READ_ONLY");
    return frame;
}

static companion_u5_lvgl_frame_t detail_frame(companion_u5_lvgl_menu_item_t item) {
    companion_u5_lvgl_frame_t frame = menu_frame(item);
    frame.page = COMPANION_U5_LVGL_PAGE_DETAIL;
    return frame;
}

static bool fail(const char *message, unsigned value) {
    (void)fprintf(stderr, "FAIL: %s (%u)\n", message, value);
    return false;
}

static bool check_menu_window(const companion_u5_lvgl_target_view_t *view,
                              companion_u5_lvgl_menu_item_t selected) {
    companion_u5_lvgl_menu_item_t previous;
    companion_u5_lvgl_menu_item_t current;
    companion_u5_lvgl_menu_item_t next;
    companion_u5_lvgl_menu_item_t expected[3] = {0};
    unsigned visible_count = 0U;

    if (view == NULL ||
        !companion_u5_lvgl_menu_window(selected, &previous, &current, &next))
        return fail("invalid menu window", (unsigned)selected);
    expected[0] = previous;
    expected[1] = current;
    expected[2] = next;
    for (unsigned item = 0U; item < COMPANION_U5_LVGL_MENU_COUNT; item++) {
        const bool visible = !lv_obj_has_flag((lv_obj_t *)view->menu_cards[item], LV_OBJ_FLAG_HIDDEN);
        bool expected_visible = false;
        for (unsigned slot = 0U; slot < 3U; slot++)
            expected_visible |= expected[slot] == (companion_u5_lvgl_menu_item_t)item;
        if (visible != expected_visible)
            return fail("menu visibility does not match circular window", item);
        if (visible)
            visible_count++;
    }
    return visible_count == 3U ? true : fail("menu window does not contain exactly three cards",
                                             visible_count);
}

static bool same_pixels(const lv_color_t *left, const lv_color_t *right) {
    return memcmp(left, right, sizeof(g_framebuffer)) == 0;
}

static bool render_and_compare(companion_u5_lvgl_target_view_t *view,
                               const companion_u5_lvgl_frame_t *before,
                               const companion_u5_lvgl_frame_t *after) {
    lv_color_t transition[PROBE_WIDTH * PROBE_HEIGHT];
    if (view == NULL || before == NULL || after == NULL ||
        !companion_u5_lvgl_target_view_update(view, before))
        return fail("cannot render transition baseline", 0U);
    settle();
    if (!companion_u5_lvgl_target_view_update(view, after))
        return fail("cannot render transition", (unsigned)after->menu_item);
    settle();
    memcpy(transition, g_framebuffer, sizeof(transition));

    /* A forced full redraw is the pixel oracle for the same semantic frame. */
    view->frame_cache_valid = false;
    if (!companion_u5_lvgl_target_view_update(view, after))
        return fail("cannot render full redraw oracle", (unsigned)after->menu_item);
    settle();
    return same_pixels(transition, g_framebuffer)
               ? true
               : fail("partial transition differs from full redraw oracle", (unsigned)after->menu_item);
}

static bool run_menu_transitions(companion_u5_lvgl_target_view_t *view) {
    for (unsigned selected = 0U; selected < COMPANION_U5_LVGL_MENU_COUNT; selected++) {
        const companion_u5_lvgl_menu_item_t current = (companion_u5_lvgl_menu_item_t)selected;
        const companion_u5_lvgl_menu_item_t right = companion_u5_lvgl_menu_step(current, 1);
        const companion_u5_lvgl_menu_item_t left = companion_u5_lvgl_menu_step(current, -1);
        const companion_u5_lvgl_frame_t before = menu_frame(current);
        const companion_u5_lvgl_frame_t right_frame = menu_frame(right);
        const companion_u5_lvgl_frame_t left_frame = menu_frame(left);
        if (!render_and_compare(view, &before, &right_frame) ||
            !check_menu_window(view, right))
            return false;
        if (!render_and_compare(view, &right_frame, &left_frame) ||
            !check_menu_window(view, left))
            return false;
    }
    return true;
}

static bool run_fast_sequence(companion_u5_lvgl_target_view_t *view) {
    const companion_u5_lvgl_frame_t status = menu_frame(COMPANION_U5_LVGL_MENU_STATUS);
    const companion_u5_lvgl_frame_t network = menu_frame(COMPANION_U5_LVGL_MENU_NETWORK);
    const companion_u5_lvgl_frame_t settings = menu_frame(COMPANION_U5_LVGL_MENU_SETTINGS);
    const companion_u5_lvgl_frame_t final = menu_frame(COMPANION_U5_LVGL_MENU_STATUS);
    lv_color_t rapid[PROBE_WIDTH * PROBE_HEIGHT];

    if (!companion_u5_lvgl_target_view_update(view, &status))
        return fail("cannot render rapid sequence baseline", 0U);
    settle();
    if (!companion_u5_lvgl_target_view_update(view, &network) ||
        !companion_u5_lvgl_target_view_update(view, &settings) ||
        !companion_u5_lvgl_target_view_update(view, &final) ||
        !check_menu_window(view, COMPANION_U5_LVGL_MENU_STATUS))
        return false;
    settle();
    memcpy(rapid, g_framebuffer, sizeof(rapid));
    view->frame_cache_valid = false;
    if (!companion_u5_lvgl_target_view_update(view, &final))
        return fail("cannot render rapid sequence oracle", 0U);
    settle();
    return same_pixels(rapid, g_framebuffer) ? true : fail("rapid sequence retained stale pixels", 0U);
}

static bool run_page_transition(companion_u5_lvgl_target_view_t *view) {
    const companion_u5_lvgl_frame_t menu = menu_frame(COMPANION_U5_LVGL_MENU_STATUS);
    const companion_u5_lvgl_frame_t detail = detail_frame(COMPANION_U5_LVGL_MENU_STATUS);
    return render_and_compare(view, &menu, &detail);
}

int main(void) {
    lv_disp_draw_buf_t display_draw_buffer;
    lv_disp_drv_t display_driver;
    companion_u5_lvgl_target_view_t view;

    (void)memset(g_framebuffer, 0, sizeof(g_framebuffer));
    lv_init();
    lv_disp_draw_buf_init(&display_draw_buffer, g_draw_buffer, NULL,
                          PROBE_WIDTH * PROBE_DRAW_LINES);
    lv_disp_drv_init(&display_driver);
    display_driver.hor_res = PROBE_WIDTH;
    display_driver.ver_res = PROBE_HEIGHT;
    display_driver.flush_cb = flush_to_framebuffer;
    display_driver.draw_buf = &display_draw_buffer;
    if (lv_disp_drv_register(&display_driver) == NULL ||
        !companion_u5_lvgl_target_view_init(&view) ||
        !run_menu_transitions(&view) ||
        !run_fast_sequence(&view) ||
        !run_page_transition(&view))
        return 1;
    (void)puts("PASS: U5 UI transition pixel probe");
    return 0;
}
