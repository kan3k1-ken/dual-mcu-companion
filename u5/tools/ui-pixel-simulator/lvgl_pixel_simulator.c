#include "lvgl.h"
#include "lvgl_gesture_input.h"
#include "lvgl_color_tokens.h"
#include "lvgl_target_view.h"
#include "lvgl_ui.h"
#include "lvgl_sw_blend.h"
#include "u5_lvgl_port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIMULATOR_WIDTH 320
#define SIMULATOR_HEIGHT 240
#define SIMULATOR_DRAW_LINES COMPANION_U5_LVGL_DRAW_BUFFER_LINES

extern const lv_font_t lv_font_simsun_16_cjk;
extern const lv_font_t lv_font_simsun_settings_16;

static lv_color_t framebuffer[SIMULATOR_WIDTH * SIMULATOR_HEIGHT];
static lv_color_t draw_buffer[SIMULATOR_WIDTH * SIMULATOR_DRAW_LINES];
static uint32_t flushed_pixels;
static uint32_t flush_count;

static bool chinese_settings_are_renderable(const companion_u5_lvgl_target_view_t *view) {
    static const uint32_t required_chinese_glyphs[] = {
        0x8bbeU, 0x7f6eU, 0x9009U, 0x62e9U, 0x754cU, 0x9762U,
        0x8bedU, 0x8a00U, 0x9879U, 0x4e2dU, 0x6587U, 0x82f1U,
        0x53efU, 0x5df2U, 0x4fddU, 0x5b58U, 0x672aU, 0x914dU,
    };
    lv_font_glyph_dsc_t glyph = {0};
    const lv_obj_t *title = (const lv_obj_t *)view->detail_title;
    const lv_obj_t *body = (const lv_obj_t *)view->detail_pill_labels[0];
    const bool title_text_ok = strcmp(lv_label_get_text(title), "设置") == 0;
    const bool body_text_ok = strcmp(lv_label_get_text(body), "语言: 中文") == 0;
    const bool title_font_ok =
        lv_obj_get_style_text_font(title, LV_PART_MAIN) == &lv_font_simsun_settings_16;
    const bool body_font_ok =
        lv_obj_get_style_text_font(body, LV_PART_MAIN) == &lv_font_simsun_settings_16;
    const bool language_button_visible =
        !lv_obj_has_flag((const lv_obj_t *)view->language_chinese_button, LV_OBJ_FLAG_HIDDEN);
    bool glyphs_available = true;
    for (size_t index = 0U;
         index < sizeof(required_chinese_glyphs) / sizeof(required_chinese_glyphs[0]); index++) {
        if (!lv_font_get_glyph_dsc(&lv_font_simsun_settings_16, &glyph,
                                   required_chinese_glyphs[index], 0U)) {
            (void)fprintf(stderr, "Chinese settings glyph missing: U+%04lX\n",
                          (unsigned long)required_chinese_glyphs[index]);
            glyphs_available = false;
        }
    }

    if (!title_text_ok || !body_text_ok || !title_font_ok || !body_font_ok ||
        !language_button_visible || !glyphs_available) {
        (void)fprintf(stderr,
                      "Chinese settings render check failed: title='%s' body='%s' "
                      "title_font=%d body_font=%d language_button_visible=%d glyphs_available=%d\n",
                      lv_label_get_text(title), lv_label_get_text(body), (int)title_font_ok,
                      (int)body_font_ok, (int)language_button_visible, (int)glyphs_available);
        return false;
    }
    return true;
}

typedef struct {
    bool pressed;
    lv_point_t point;
} virtual_touch_t;

static void put_u16_le(FILE *file, unsigned value) {
    (void)fputc((int)(value & 0xffU), file);
    (void)fputc((int)((value >> 8U) & 0xffU), file);
}

static void put_u32_le(FILE *file, unsigned long value) {
    put_u16_le(file, (unsigned)(value & 0xffffUL));
    put_u16_le(file, (unsigned)((value >> 16U) & 0xffffUL));
}

static void flush_to_framebuffer(lv_disp_drv_t *driver, const lv_area_t *area, lv_color_t *colors) {
    lv_coord_t y;
    lv_coord_t x;
    (void)driver;
    flushed_pixels += (uint32_t)lv_area_get_width(area) * (uint32_t)lv_area_get_height(area);
    ++flush_count;
    for (y = area->y1; y <= area->y2; y++) {
        for (x = area->x1; x <= area->x2; x++) {
            if (x >= 0 && x < SIMULATOR_WIDTH && y >= 0 && y < SIMULATOR_HEIGHT) {
                framebuffer[(size_t)y * SIMULATOR_WIDTH + (size_t)x] = *colors;
            }
            colors++;
        }
    }
    lv_disp_flush_ready(driver);
}

static void read_virtual_touch(lv_indev_drv_t *driver, lv_indev_data_t *data) {
    const virtual_touch_t *touch = driver->user_data;
    data->point = touch->point;
    data->state = touch->pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static bool write_bmp(const char *path) {
    FILE *file;
    int y;
    int x;
    const unsigned row_bytes = SIMULATOR_WIDTH * 3U;
    const unsigned image_bytes = row_bytes * SIMULATOR_HEIGHT;
    file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    (void)fputc('B', file);
    (void)fputc('M', file);
    put_u32_le(file, 54UL + image_bytes);
    put_u32_le(file, 0UL);
    put_u32_le(file, 54UL);
    put_u32_le(file, 40UL);
    put_u32_le(file, SIMULATOR_WIDTH);
    put_u32_le(file, SIMULATOR_HEIGHT);
    put_u16_le(file, 1U);
    put_u16_le(file, 24U);
    put_u32_le(file, 0UL);
    put_u32_le(file, image_bytes);
    put_u32_le(file, 2835UL);
    put_u32_le(file, 2835UL);
    put_u32_le(file, 0UL);
    put_u32_le(file, 0UL);
    for (y = SIMULATOR_HEIGHT - 1; y >= 0; y--) {
        for (x = 0; x < SIMULATOR_WIDTH; x++) {
            lv_color32_t color = {
                .full = lv_color_to32(framebuffer[(size_t)y * SIMULATOR_WIDTH + (size_t)x])};
            (void)fputc(LV_COLOR_GET_B32(color), file);
            (void)fputc(LV_COLOR_GET_G32(color), file);
            (void)fputc(LV_COLOR_GET_R32(color), file);
        }
    }
    return fclose(file) == 0;
}

static void settle_ui(void) {
    unsigned tick;
    for (tick = 0U; tick < 6U; tick++) {
        lv_tick_inc(16U);
        (void)lv_timer_handler();
    }
}

static bool language_buttons_are_rendered(const companion_u5_lvgl_target_view_t *view,
                                          bool chinese_selected) {
    const lv_obj_t *english_button = (const lv_obj_t *)view->language_english_button;
    const lv_obj_t *chinese_button = (const lv_obj_t *)view->language_chinese_button;
    const lv_obj_t *english_label = (const lv_obj_t *)view->language_english_label;
    const lv_obj_t *chinese_label = (const lv_obj_t *)view->language_chinese_label;
    const lv_color_t english_fill = lv_obj_get_style_bg_color(english_button, LV_PART_MAIN);
    const lv_color_t chinese_fill = lv_obj_get_style_bg_color(chinese_button, LV_PART_MAIN);
    const lv_color_t english_border =
        lv_obj_get_style_border_color(english_button, LV_PART_MAIN);
    const lv_color_t chinese_border =
        lv_obj_get_style_border_color(chinese_button, LV_PART_MAIN);
    const lv_color_t selected_border = lv_color_hex(COMPANION_U5_UI_COLOR_ACCENT);
    lv_area_t english_area;
    lv_area_t chinese_area;
    const bool english_visible =
        !lv_obj_has_flag(english_button, LV_OBJ_FLAG_HIDDEN) &&
        !lv_obj_has_flag(english_label, LV_OBJ_FLAG_HIDDEN) &&
        strcmp(lv_label_get_text(english_label), "English") == 0 &&
        (english_border.full == selected_border.full) == !chinese_selected &&
        framebuffer[204U * SIMULATOR_WIDTH + 50U].full == english_fill.full;
    const bool chinese_visible =
        !lv_obj_has_flag(chinese_button, LV_OBJ_FLAG_HIDDEN) &&
        !lv_obj_has_flag(chinese_label, LV_OBJ_FLAG_HIDDEN) &&
        strcmp(lv_label_get_text(chinese_label), "中文") == 0 &&
        (chinese_border.full == selected_border.full) == chinese_selected &&
        framebuffer[204U * SIMULATOR_WIDTH + 190U].full == chinese_fill.full;

    lv_obj_get_coords(english_button, &english_area);
    lv_obj_get_coords(chinese_button, &chinese_area);
    if (!english_visible || !chinese_visible) {
        (void)fprintf(stderr,
                      "Language button render check failed: English=%d Chinese=%d areas="
                      "[%d,%d,%d,%d]/[%d,%d,%d,%d] "
                      "button_hidden=%d/%d labels='%s'/'%s' pixel=%04X/%04X "
                      "fills=%04X/%04X borders=%04X/%04X chinese_selected=%d\n",
                      (int)english_visible, (int)chinese_visible,
                      (int)english_area.x1, (int)english_area.y1, (int)english_area.x2,
                      (int)english_area.y2, (int)chinese_area.x1, (int)chinese_area.y1,
                      (int)chinese_area.x2, (int)chinese_area.y2,
                      (int)lv_obj_has_flag(english_button, LV_OBJ_FLAG_HIDDEN),
                      (int)lv_obj_has_flag(chinese_button, LV_OBJ_FLAG_HIDDEN),
                      lv_label_get_text(english_label), lv_label_get_text(chinese_label),
                      (unsigned)framebuffer[204U * SIMULATOR_WIDTH + 50U].full,
                      (unsigned)framebuffer[204U * SIMULATOR_WIDTH + 190U].full,
                      (unsigned)english_fill.full, (unsigned)chinese_fill.full,
                      (unsigned)english_border.full, (unsigned)chinese_border.full,
                      (int)chinese_selected);
        return false;
    }
    return true;
}

static bool replay_swipe(companion_u5_lvgl_gesture_input_t *gesture, companion_u5_lvgl_page_t page,
                         uint16_t start_x, uint16_t start_y, uint16_t finish_x, uint16_t finish_y,
                         companion_u5_lvgl_touch_event_t expected) {
    companion_u5_touch_state_t touch = {.pressed = true, .x = start_x, .y = start_y};
    companion_u5_lvgl_touch_event_t event = COMPANION_U5_LVGL_TOUCH_NONE;
    (void)companion_u5_lvgl_gesture_input_update(gesture, &touch, page, &event);
    touch.x = finish_x;
    touch.y = finish_y;
    (void)companion_u5_lvgl_gesture_input_update(gesture, &touch, page, &event);
    touch.pressed = false;
    return companion_u5_lvgl_gesture_input_update(gesture, &touch, page, &event) &&
           event == expected;
}

static bool initialize_ui(companion_u5_lvgl_ui_t *ui) {
    const companion_u5_ui_normal_state_t normal = {
        .valid = true,
        .safety_state = COMPANION_SAFETY_ACTIVE,
        .camera_privacy_state = COMPANION_PHYSICAL_RESOURCE_ENABLED,
        .microphone_privacy_state = COMPANION_PHYSICAL_RESOURCE_ENABLED,
        .environment_condition = COMPANION_ENVIRONMENT_CONDITION_NONE,
        .network_available = true,
        .s3_network_available = true,
        .esp12f_network_available = true,
        .camera_available = true,
        .microphone_available = true,
        .privacy_attention_required = false,
        .battery_valid = true,
        .battery_per_mille = 735U,
        .external_power_present = false,
        .environment_sample_valid = true,
        .temperature_centi_c = 2375,
        .humidity_centipercent = 4810U,
        .tof_valid = true,
        .tof_distance_mm = 640U,
        .imu_valid = true,
        .imu_stable = false};
    const companion_u5_device_status_result_t device = {.valid = true,
                                                        .status =
                                                            COMPANION_U5_DEVICE_STATUS_NOMINAL,
                                                        .network = COMPANION_U5_NETWORK_BOTH,
                                                        .attention_required = false,
                                                        .camera_available = true,
                                                        .microphone_available = true};
    companion_u5_lvgl_status_snapshot_t status = {
        .valid = true,
        .environment_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .profile_relationship_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .device_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .profile_relationship = COMPANION_U5_LVGL_PROFILE_RECOGNIZED};

    if (ui == NULL) {
        return false;
    }
    companion_u5_lvgl_ui_init(ui);
    return companion_u5_lvgl_ui_update(ui, &normal, &device, false) &&
           companion_u5_lvgl_ui_update_status(ui, &status);
}

static bool capture(companion_u5_lvgl_target_view_t *view, const char *directory, const char *name,
                    const companion_u5_lvgl_ui_t *ui, unsigned animation_ms) {
    char path[512];
    if (ui == NULL || !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
        !companion_u5_lvgl_target_view_animate(view, &ui->frame, animation_ms)) {
        return false;
    }
    settle_ui();
    (void)snprintf(path, sizeof(path), "%s/%s.bmp", directory, name);
    return write_bmp(path);
}

static bool set_emotion(companion_u5_lvgl_ui_t *ui, bool valid, int16_t valence,
                        uint16_t confidence) {
    const companion_u5_lvgl_status_snapshot_t status = {
        .valid = true,
        .environment_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .profile_relationship_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .device_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .profile_relationship = COMPANION_U5_LVGL_PROFILE_RECOGNIZED,
        .emotion_valid = valid,
        .emotion_valence = valence,
        .emotion_confidence = confidence};
    return companion_u5_lvgl_ui_update_status(ui, &status);
}

static bool dispatch_view_click(companion_u5_lvgl_target_view_t *view, companion_u5_lvgl_ui_t *ui,
                                void *object) {
    companion_u5_lvgl_touch_event_t event = COMPANION_U5_LVGL_TOUCH_NONE;

    if (view == NULL || ui == NULL || object == NULL)
        return false;
    lv_event_send((lv_obj_t *)object, LV_EVENT_CLICKED, NULL);
    if (!companion_u5_lvgl_target_view_take_event(view, &event) ||
        !companion_u5_lvgl_ui_touch(ui, event, false)) {
        (void)fprintf(stderr, "view click failed event=%d page=%d menu=%d game=%d\n", (int)event,
                      (int)ui->frame.page, (int)ui->frame.menu_item, (int)ui->frame.game);
        return false;
    }
    return companion_u5_lvgl_target_view_update(view, &ui->frame);
}

static bool dispatch_child_card_click(companion_u5_lvgl_target_view_t *view,
                                      companion_u5_lvgl_ui_t *ui, void *child,
                                      companion_u5_lvgl_menu_item_t expected_item) {
    companion_u5_lvgl_touch_event_t event = COMPANION_U5_LVGL_TOUCH_NONE;
    if (view == NULL || ui == NULL || child == NULL)
        return false;
    lv_event_send((lv_obj_t *)child, LV_EVENT_CLICKED, NULL);
    return companion_u5_lvgl_target_view_take_event(view, &event) &&
           event == companion_u5_lvgl_menu_activation_event(expected_item) &&
           companion_u5_lvgl_ui_touch(ui, event, false) &&
           ui->frame.page == COMPANION_U5_LVGL_PAGE_DETAIL &&
           ui->frame.menu_item == expected_item &&
           companion_u5_lvgl_target_view_update(view, &ui->frame);
}

static bool dispatch_authorized_view_click(companion_u5_lvgl_target_view_t *view,
                                           companion_u5_lvgl_ui_t *ui, void *object) {
    companion_u5_lvgl_touch_event_t event;
    if (view == NULL || ui == NULL || object == NULL)
        return false;
    lv_event_send((lv_obj_t *)object, LV_EVENT_CLICKED, NULL);
    return companion_u5_lvgl_target_view_take_event(view, &event) &&
           companion_u5_lvgl_ui_touch(ui, event, true) &&
           companion_u5_lvgl_target_view_update(view, &ui->frame);
}

static bool publish_simulated_game(companion_u5_lvgl_target_view_t *view,
                                   companion_u5_lvgl_game_t game) {
    companion_u5_ui_game_controller_t controller = {0};
    companion_u5_ui_game_snapshot_t snapshot = {0};

    companion_u5_ui_game_controller_init(&controller);
    return companion_u5_ui_game_controller_select(&controller, game) &&
           companion_u5_ui_game_controller_input(&controller,
                                                 COMPANION_U5_LVGL_TOUCH_GAME_INPUT_UP) &&
           companion_u5_ui_game_controller_tick(&controller, 200U) &&
           companion_u5_ui_game_controller_snapshot(&controller, &snapshot) &&
           companion_u5_lvgl_target_view_set_game_snapshot(view, &snapshot);
}

static bool capture_pin_login(companion_u5_lvgl_target_view_t *view,
                              companion_u5_lvgl_ui_t *ui, const char *directory) {
    static const struct {
        companion_uart_pin_status_t status;
        const char *message;
        const char *name;
    } results[] = {
        {COMPANION_UART_PIN_UNAVAILABLE, "AUTH SERVICE UNAVAILABLE", "pin-unavailable"},
        {COMPANION_UART_PIN_DENIED, "INCORRECT PIN", "pin-denied"},
        {COMPANION_UART_PIN_LOCKED, "TOO MANY ATTEMPTS - WAIT 60S", "pin-locked"},
        {COMPANION_UART_PIN_OWNER_REQUIRED, "SET UP OWNER IN APP", "pin-owner-required"},
        {COMPANION_UART_PIN_ACCEPTED, NULL, "pin-accepted"}
    };
    if (!companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_OPEN_PIN, false) ||
        !capture(view, directory, "pin", ui, 0U))
        return false;
    for (size_t index = 0U; index < sizeof(results) / sizeof(results[0]); ++index) {
        companion_uart_pin_verify_frame_t request;
        for (size_t digit = 0U; digit < COMPANION_UART_PIN_DIGITS; ++digit) {
            if (!dispatch_view_click(view, ui, view->pin_keys[digit]))
                return false;
        }
        if (ui->frame.pin_feedback != COMPANION_U5_LVGL_PIN_FEEDBACK_CHECKING ||
            ui->frame.pin_length != 0U ||
            strcmp(lv_label_get_text((lv_obj_t *)view->pin_hint), "CHECKING PIN...") != 0 ||
            !companion_u5_lvgl_ui_take_pin_request(ui, &request, 100U) ||
            (index == 0U && !capture(view, directory, "pin-checking", ui, 0U)) ||
            !companion_u5_lvgl_ui_pin_result(ui, request.sequence, results[index].status) ||
            !capture(view, directory, results[index].name, ui, 0U))
            return false;
        if (results[index].status == COMPANION_UART_PIN_ACCEPTED) {
            if (!ui->pin_authenticated || ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU ||
                ui->frame.mode != COMPANION_U5_LVGL_MODE_STATUS)
                return false;
        } else if (ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN ||
                   strcmp(lv_label_get_text((lv_obj_t *)view->pin_hint),
                          results[index].message) != 0 ||
                   lv_obj_has_flag((lv_obj_t *)view->pin_hint, LV_OBJ_FLAG_HIDDEN) ||
                   lv_obj_has_flag((lv_obj_t *)view->back_button, LV_OBJ_FLAG_HIDDEN)) {
            return false;
        }
    }
    return dispatch_view_click(view, ui, view->back_button) && !ui->pin_authenticated &&
           ui->frame.page == COMPANION_U5_LVGL_PAGE_FACE;
}

static bool run_navigation_stress(companion_u5_lvgl_target_view_t *view,
                                  companion_u5_lvgl_ui_t *ui) {
    /* Exercise the same ownership path as the target task without creating or
     * destroying LVGL objects. Repeated transitions are where stale page
     * regions, duplicate events, and animation/object lifetime bugs surface. */
    for (unsigned cycle = 0U; cycle < 64U; cycle++) {
        if (!companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_OPEN_PIN, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame))
            return false;
        for (unsigned digit = 0U; digit < 4U; digit++) {
            const companion_u5_lvgl_touch_event_t event =
                (companion_u5_lvgl_touch_event_t)((unsigned)COMPANION_U5_LVGL_TOUCH_PIN_DIGIT_1 +
                                                  digit);
            if (!companion_u5_lvgl_ui_touch(ui, event, false) ||
                !companion_u5_lvgl_target_view_update(view, &ui->frame))
                return false;
        }
        companion_uart_pin_verify_frame_t request;
        if (!companion_u5_lvgl_ui_take_pin_request(ui, &request, cycle * 100U) ||
            !companion_u5_lvgl_ui_pin_result(ui, request.sequence, COMPANION_UART_PIN_UNAVAILABLE) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
            ui->frame.page != COMPANION_U5_LVGL_PAGE_PIN ||
            ui->frame.pin_feedback !=
                COMPANION_U5_LVGL_PIN_FEEDBACK_AUTH_SERVICE_UNAVAILABLE ||
            ui->frame.pin_length != 0U ||
            strcmp(lv_label_get_text((lv_obj_t *)view->pin_hint),
                   "AUTH SERVICE UNAVAILABLE") != 0 ||
            lv_obj_has_flag((lv_obj_t *)view->pin_hint, LV_OBJ_FLAG_HIDDEN) ||
            lv_obj_has_flag((lv_obj_t *)view->back_button, LV_OBJ_FLAG_HIDDEN) ||
            !dispatch_view_click(view, ui, view->back_button) ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_OPEN_STATUS, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
            ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_RIGHT, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame))
            return false;
        if (ui->frame.page != COMPANION_U5_LVGL_PAGE_DETAIL ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame))
            return false;
        if (ui->frame.page != COMPANION_U5_LVGL_PAGE_FACE ||
            !companion_u5_lvgl_target_view_animate(view, &ui->frame, (cycle * 137U) % 4000U))
            return false;
    }
    return true;
}

static bool move_menu_to(companion_u5_lvgl_target_view_t *view, companion_u5_lvgl_ui_t *ui,
                         companion_u5_lvgl_menu_item_t target) {
    unsigned distance;
    if (view == NULL || ui == NULL || ui->frame.page != COMPANION_U5_LVGL_PAGE_MENU)
        return false;
    distance = ((unsigned)target + (unsigned)COMPANION_U5_LVGL_MENU_COUNT -
                (unsigned)ui->frame.menu_item) %
               (unsigned)COMPANION_U5_LVGL_MENU_COUNT;
    while (distance-- > 0U) {
        if (!companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_RIGHT, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame))
            return false;
    }
    return ui->frame.menu_item == target;
}

static bool capture_detail_page(companion_u5_lvgl_target_view_t *view, companion_u5_lvgl_ui_t *ui,
                                const char *directory, companion_u5_lvgl_menu_item_t item,
                                const char *name) {
    if (!move_menu_to(view, ui, item) ||
        !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
        ui->frame.page != COMPANION_U5_LVGL_PAGE_DETAIL ||
        !capture(view, directory, name, ui, 0U)) {
        (void)fprintf(stderr, "detail capture failed: %s page=%d menu=%d\n", name,
                      (int)ui->frame.page, (int)ui->frame.menu_item);
        return false;
    }
    if (item == COMPANION_U5_LVGL_MENU_SETTINGS &&
        !language_buttons_are_rendered(view, false)) {
        return false;
    }
    return companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_BACK, false) &&
           companion_u5_lvgl_target_view_update(view, &ui->frame);
}

static bool capture_menu_card(companion_u5_lvgl_target_view_t *view, companion_u5_lvgl_ui_t *ui,
                              const char *directory, companion_u5_lvgl_menu_item_t item,
                              const char *name) {
    return move_menu_to(view, ui, item) && capture(view, directory, name, ui, 0U);
}

static bool capture_network_transitions(companion_u5_lvgl_target_view_t *view,
                                        companion_u5_lvgl_ui_t *ui, const char *directory) {
    const companion_u5_s3_link_state_t states[] = {
        COMPANION_U5_S3_LINK_UNKNOWN,
        COMPANION_U5_S3_LINK_HEALTHY,
        COMPANION_U5_S3_LINK_UNAVAILABLE,
        COMPANION_U5_S3_LINK_HEALTHY,
    };
    const char *names[] = {
        "detail-network",
        "detail-network-online",
        "detail-network-offline",
        "detail-network-recovered",
    };
    const char *expected[] = {"UNKNOWN", "ONLINE", "OFFLINE", "ONLINE"};
    companion_u5_lvgl_status_snapshot_t status = {.valid = true};

    if (!move_menu_to(view, ui, COMPANION_U5_LVGL_MENU_NETWORK) ||
        !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false)) {
        return false;
    }
    for (size_t index = 0U; index < sizeof(states) / sizeof(states[0]); index++) {
        status.s3_uart_state = states[index];
        if (!companion_u5_lvgl_ui_update_status(ui, &status) ||
            !capture(view, directory, names[index], ui, 0U) ||
            strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_titles[3]), "UART") != 0 ||
            strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[3]), expected[index]) !=
                0 ||
            lv_obj_has_flag((lv_obj_t *)view->detail_pill_labels[3], LV_OBJ_FLAG_HIDDEN)) {
            (void)fprintf(stderr, "UART network render check failed at state %u\n",
                          (unsigned)index);
            return false;
        }
    }
    if (!companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
        !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
        !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
        !capture(view, directory, "detail-network-reentered", ui, 0U) ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[3]), "ONLINE") != 0) {
        return false;
    }
    return companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_BACK, false) &&
           companion_u5_lvgl_target_view_update(view, &ui->frame);
}

static bool capture_status_values(companion_u5_lvgl_target_view_t *view, companion_u5_lvgl_ui_t *ui,
                                  const char *directory) {
    static const struct {
        int16_t temperature;
        const char *text;
        const char *name;
    } cases[] = {
        {-1, "-0.01 C", "detail-status-negative-small"},
        {-99, "-0.99 C", "detail-status-negative-fraction"},
        {-100, "-1.00 C", "detail-status-negative-whole"},
        {-101, "-1.01 C", "detail-status-negative-mixed"},
        {0, "0.00 C", "detail-status-zero"},
        {1, "0.01 C", "detail-status-positive-small"},
        {2375, "23.75 C", "detail-status-positive"},
        {INT16_MIN, "-327.68 C", "detail-status-minimum"},
        {INT16_MAX, "327.67 C", "detail-status-maximum"},
    };
    static lv_color_t incremental_frame[SIMULATOR_WIDTH * SIMULATOR_HEIGHT];
    const companion_u5_lvgl_frame_t original = ui->frame;
    if (!companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_OPEN_STATUS, false) ||
        !move_menu_to(view, ui, COMPANION_U5_LVGL_MENU_STATUS) ||
        !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false))
        return false;
    ui->frame.environment_sample_valid = true;
    for (size_t index = 0U; index < sizeof(cases) / sizeof(cases[0]); index++) {
        ui->frame.temperature_centi_c = cases[index].temperature;
        if (!capture(view, directory, cases[index].name, ui, 0U) ||
            strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_titles[0]), cases[index].text) !=
                0 ||
            lv_obj_has_flag((lv_obj_t *)view->detail_pill_titles[0], LV_OBJ_FLAG_HIDDEN)) {
            (void)fprintf(stderr, "Temperature render failed: %s\n", cases[index].name);
            return false;
        }
        memcpy(incremental_frame, framebuffer, sizeof(incremental_frame));
        view->frame_cache_valid = false;
        if (!companion_u5_lvgl_target_view_update(view, &ui->frame))
            return false;
        settle_ui();
        if (memcmp(incremental_frame, framebuffer, sizeof(incremental_frame)) != 0) {
            (void)fprintf(stderr, "Detail incremental/full mismatch: %s\n", cases[index].name);
            return false;
        }
    }
    ui->frame.environment_sample_valid = false;
    ui->frame.tof_valid = false;
    ui->frame.imu_valid = false;
    ui->frame.environment_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN;
    ui->frame.tof_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN;
    ui->frame.imu_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN;
    if (!capture(view, directory, "detail-status-unknown", ui, 0U))
        return false;
    for (unsigned index = 0U; index < 4U; index++) {
        if (strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_titles[index]), "UNKNOWN") != 0)
            return false;
    }
    ui->frame.environment_freshness = COMPANION_U5_LVGL_FACT_STALE;
    ui->frame.tof_freshness = COMPANION_U5_LVGL_FACT_STALE;
    ui->frame.imu_freshness = COMPANION_U5_LVGL_FACT_STALE;
    if (!capture(view, directory, "detail-status-stale", ui, 0U))
        return false;
    for (unsigned index = 0U; index < 4U; index++) {
        if (strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_titles[index]), "STALE") != 0)
            return false;
    }
    if (!dispatch_view_click(view, ui, view->back_button) ||
        !move_menu_to(view, ui, COMPANION_U5_LVGL_MENU_DEVICE) ||
        !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
        !capture(view, directory, "detail-device-stale", ui, 0U) ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[2]), "STALE") != 0 ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[3]), "STALE") != 0)
        return false;
    ui->frame.environment_sample_valid = original.environment_sample_valid;
    ui->frame.temperature_centi_c = original.temperature_centi_c;
    ui->frame.humidity_centipercent = original.humidity_centipercent;
    ui->frame.tof_valid = original.tof_valid;
    ui->frame.imu_valid = original.imu_valid;
    ui->frame.environment_freshness = original.environment_freshness;
    ui->frame.tof_freshness = original.tof_freshness;
    ui->frame.imu_freshness = original.imu_freshness;
    if (!capture(view, directory, "detail-device-recovered", ui, 0U) ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[2]), "MOVING") != 0 ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[3]), "AVAILABLE") != 0 ||
        !dispatch_view_click(view, ui, view->back_button) ||
        !move_menu_to(view, ui, COMPANION_U5_LVGL_MENU_STATUS) ||
        !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
        !capture(view, directory, "detail-status-recovered", ui, 0U) ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_titles[0]), "23.75 C") != 0 ||
        strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_titles[2]), "640 mm") != 0)
        return false;
    return dispatch_view_click(view, ui, view->back_button);
}

static bool capture_details_after_chinese_settings(companion_u5_lvgl_target_view_t *view,
                                                   companion_u5_lvgl_ui_t *ui,
                                                   const char *directory) {
    static const companion_u5_lvgl_menu_item_t items[] = {
        COMPANION_U5_LVGL_MENU_STATUS,  COMPANION_U5_LVGL_MENU_DEVICE,
        COMPANION_U5_LVGL_MENU_NETWORK, COMPANION_U5_LVGL_MENU_PRIVACY,
        COMPANION_U5_LVGL_MENU_CONTROL,
    };
    for (size_t index = 0U; index < sizeof(items) / sizeof(items[0]); index++) {
        if (!move_menu_to(view, ui, COMPANION_U5_LVGL_MENU_SETTINGS) ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame) ||
            !dispatch_view_click(view, ui, view->language_chinese_button) ||
            !chinese_settings_are_renderable(view) ||
            !dispatch_view_click(view, ui, view->back_button) ||
            !move_menu_to(view, ui, items[index]) ||
            !companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame))
            return false;
        settle_ui();
        if (lv_obj_get_style_text_font((lv_obj_t *)view->detail_title, LV_PART_MAIN) !=
                &lv_font_montserrat_16 ||
            lv_obj_get_style_text_font((lv_obj_t *)view->detail_subtitle, LV_PART_MAIN) !=
                &lv_font_montserrat_8 ||
            lv_obj_get_style_text_font((lv_obj_t *)view->detail_heading, LV_PART_MAIN) !=
                &lv_font_montserrat_8 ||
            lv_obj_get_height((lv_obj_t *)view->detail_body) != 92)
            return false;
        for (unsigned pill = 0U; pill < 4U; pill++) {
            if (lv_obj_get_style_text_font((lv_obj_t *)view->detail_pill_labels[pill],
                                           LV_PART_MAIN) != &lv_font_montserrat_8 ||
                lv_obj_has_flag((lv_obj_t *)view->detail_pill_titles[pill], LV_OBJ_FLAG_HIDDEN))
                return false;
        }
        if (items[index] == COMPANION_U5_LVGL_MENU_STATUS &&
            !capture(view, directory, "detail-status-after-chinese", ui, 0U))
            return false;
        if (items[index] == COMPANION_U5_LVGL_MENU_DEVICE &&
            (!capture(view, directory, "detail-device-after-chinese", ui, 0U) ||
             strcmp(lv_label_get_text((lv_obj_t *)view->detail_pill_labels[0]), "NOMINAL") != 0))
            return false;
        if (!dispatch_view_click(view, ui, view->back_button))
            return false;
    }
    return true;
}

static bool capture_game_page(companion_u5_lvgl_target_view_t *view, companion_u5_lvgl_ui_t *ui,
                              const char *directory, unsigned index, const char *name) {
    if (view == NULL || ui == NULL || index >= 1U ||
        !dispatch_view_click(view, ui, view->game_cards[index]) ||
        !publish_simulated_game(view, ui->frame.game) || !capture(view, directory, name, ui, 0U) ||
        !dispatch_view_click(view, ui, view->game_control_buttons[0])) {
        (void)fprintf(stderr, "game capture failed: %s page=%d game=%d\n", name,
                      (int)ui->frame.page, (int)ui->frame.game);
        return false;
    }
    return companion_u5_lvgl_ui_touch(ui, COMPANION_U5_LVGL_TOUCH_BACK, false) &&
           companion_u5_lvgl_target_view_update(view, &ui->frame);
}

static bool run_animation_regression(companion_u5_lvgl_target_view_t *view,
                                     companion_u5_lvgl_ui_t *ui, const char *directory) {
    static lv_color_t partial_frame[SIMULATOR_WIDTH * SIMULATOR_HEIGHT];
    const unsigned times[] = {0U,    600U,  1200U, 1800U, 2400U, 3000U, 3190U,
                              3200U, 3210U, 3490U, 3500U, 3600U, 4800U, 5000U};
    const int16_t valences[] = {0, 700, -700};
    /* 10,000 RGB565 pixels take 4 ms at the configured 40 MHz. This is a
     * traffic limit, not a measured MCU execution or deadline guarantee. */
    const uint32_t pixel_limit = 10000U;
    uint32_t maximum_pixels = 0U;
    unsigned equivalence_failures = 0U;
    unsigned idle_failures = 0U;
    unsigned geometry_failures = 0U;
    unsigned steps = 0U;
    char path[512];
    FILE *report;
    bool passed;

    (void)snprintf(path, sizeof(path), "%s/animation-regression.json", directory);
    report = fopen(path, "wb");
    if (report == NULL) {
        return false;
    }
    (void)fprintf(report, "{\"steps\":[");
    for (size_t pose = 0U; pose < sizeof(valences) / sizeof(valences[0]); ++pose) {
        if (!set_emotion(ui, pose != 0U, valences[pose], 900U) ||
            !companion_u5_lvgl_target_view_update(view, &ui->frame)) {
            (void)fclose(report);
            return false;
        }
        settle_ui();
        for (size_t step = 0U; step < sizeof(times) / sizeof(times[0]); ++step) {
            uint32_t pixels;
            uint32_t flushes;
            bool equivalent;
            uint32_t mismatch_pixels = 0U;
            lv_coord_t mismatch_x1 = SIMULATOR_WIDTH;
            lv_coord_t mismatch_y1 = SIMULATOR_HEIGHT;
            lv_coord_t mismatch_x2 = -1;
            lv_coord_t mismatch_y2 = -1;
            const companion_u5_lvgl_face_geometry_t geometry =
                companion_u5_lvgl_face_geometry(view->face_pose);
            const unsigned phase = times[step] % 3600U;
            const unsigned offset = phase < 1800U ? phase / 600U : (3600U - phase) / 600U;
            const bool blink = times[step] % 5000U >= 3200U && times[step] % 5000U < 3500U;
            const lv_coord_t expected_height = blink ? 6 : (lv_coord_t)geometry.eye_height;
            const lv_coord_t expected_y =
                (lv_coord_t)geometry.eye_y +
                (blink ? ((lv_coord_t)geometry.eye_height - 6) / 2 : (lv_coord_t)offset);
            flushed_pixels = 0U;
            flush_count = 0U;
            if (!companion_u5_lvgl_target_view_animate(view, &ui->frame, times[step])) {
                (void)fclose(report);
                return false;
            }
            settle_ui();
            if (lv_obj_get_height((lv_obj_t *)view->left_eye) != expected_height ||
                lv_obj_get_height((lv_obj_t *)view->right_eye) != expected_height ||
                lv_obj_get_style_y((lv_obj_t *)view->left_eye, LV_PART_MAIN) != expected_y ||
                lv_obj_get_style_y((lv_obj_t *)view->right_eye, LV_PART_MAIN) != expected_y) {
                ++geometry_failures;
            }
            pixels = flushed_pixels;
            flushes = flush_count;
            if (pixels > maximum_pixels) {
                maximum_pixels = pixels;
            }
            memcpy(partial_frame, framebuffer, sizeof(partial_frame));
            lv_obj_invalidate((lv_obj_t *)view->screen);
            settle_ui();
            equivalent = memcmp(partial_frame, framebuffer, sizeof(partial_frame)) == 0;
            if (!equivalent) {
                lv_coord_t y;
                lv_coord_t x;
                for (y = 0; y < SIMULATOR_HEIGHT; ++y) {
                    for (x = 0; x < SIMULATOR_WIDTH; ++x) {
                        const size_t index = (size_t)y * SIMULATOR_WIDTH + (size_t)x;
                        if (partial_frame[index].full != framebuffer[index].full) {
                            ++mismatch_pixels;
                            mismatch_x1 = LV_MIN(mismatch_x1, x);
                            mismatch_y1 = LV_MIN(mismatch_y1, y);
                            mismatch_x2 = LV_MAX(mismatch_x2, x);
                            mismatch_y2 = LV_MAX(mismatch_y2, y);
                        }
                    }
                }
            }
            if (!equivalent) {
                ++equivalence_failures;
            }
            flushed_pixels = 0U;
            flush_count = 0U;
            if (!companion_u5_lvgl_target_view_animate(view, &ui->frame, times[step])) {
                (void)fclose(report);
                return false;
            }
            settle_ui();
            if (flushed_pixels != 0U || flush_count != 0U) {
                ++idle_failures;
            }
            (void)fprintf(report,
                          "%s{\"pose\":%u,\"at_ms\":%u,\"pixels\":%lu,\"flushes\":%lu,"
                          "\"partial_equals_full\":%s,\"mismatch_pixels\":%lu,"
                          "\"mismatch_bbox\":[%d,%d,%d,%d]}",
                          steps == 0U ? "" : ",", (unsigned)pose, times[step],
                          (unsigned long)pixels, (unsigned long)flushes,
                          equivalent ? "true" : "false", (unsigned long)mismatch_pixels,
                          (int)mismatch_x1, (int)mismatch_y1, (int)mismatch_x2, (int)mismatch_y2);
            ++steps;
        }
    }
    passed = maximum_pixels <= pixel_limit && equivalence_failures == 0U && idle_failures == 0U &&
             geometry_failures == 0U;
    (void)fprintf(report,
                  "],\"max_pixels\":%lu,\"pixel_limit\":%lu,\"spi_clock_hz\":%lu,"
                  "\"draw_buffer_lines\":%u,\"equivalence_failures\":%u,\"idle_failures\":%u,"
                  "\"geometry_failures\":%u,\"passed\":%s,\"target_timing_proven\":false}\n",
                  (unsigned long)maximum_pixels, (unsigned long)pixel_limit,
                  (unsigned long)COMPANION_U5_LVGL_SPI_CLOCK_HZ, (unsigned)SIMULATOR_DRAW_LINES,
                  equivalence_failures, idle_failures, geometry_failures,
                  passed ? "true" : "false");
    if (fclose(report) != 0) {
        return false;
    }
    (void)printf("Animation render: %u steps, max %lu/%lu pixels, %u equivalence failures, "
                 "%u idle failures, %u geometry failures; target timing unproved\n",
                 steps, (unsigned long)maximum_pixels, (unsigned long)pixel_limit,
                 equivalence_failures, idle_failures, geometry_failures);
    return passed;
}

int main(int argc, char **argv) {
    lv_disp_draw_buf_t display_draw_buffer;
    lv_disp_drv_t display_driver;
    lv_indev_drv_t touch_driver;
    companion_u5_lvgl_target_view_t view;
    companion_u5_lvgl_ui_t ui;
    companion_u5_lvgl_gesture_input_t gesture;
    virtual_touch_t touch = {0};
    const char *directory;
    if (argc != 2 && (argc != 3 || strcmp(argv[2], "--animation-regression") != 0)) {
        (void)fprintf(stderr, "usage: %s <output-directory> [--animation-regression]\n", argv[0]);
        return EXIT_FAILURE;
    }
    directory = argv[1];
    (void)memset(framebuffer, 0, sizeof(framebuffer));
    lv_init();
    lv_disp_draw_buf_init(&display_draw_buffer, draw_buffer, NULL,
                          SIMULATOR_WIDTH * SIMULATOR_DRAW_LINES);
    lv_disp_drv_init(&display_driver);
    display_driver.draw_ctx_init = companion_u5_lvgl_sw_draw_ctx_init;
    display_driver.hor_res = SIMULATOR_WIDTH;
    display_driver.ver_res = SIMULATOR_HEIGHT;
    display_driver.flush_cb = flush_to_framebuffer;
    display_driver.draw_buf = &display_draw_buffer;
    (void)lv_disp_drv_register(&display_driver);
    lv_indev_drv_init(&touch_driver);
    touch_driver.type = LV_INDEV_TYPE_POINTER;
    touch_driver.read_cb = read_virtual_touch;
    touch_driver.user_data = &touch;
    (void)lv_indev_drv_register(&touch_driver);
    companion_u5_lvgl_gesture_input_init(&gesture);
    if (argc == 3) {
        return initialize_ui(&ui) && companion_u5_lvgl_target_view_init(&view) &&
                       capture(&view, directory, "animation-initial", &ui, 0U) &&
                       run_animation_regression(&view, &ui, directory)
                   ? EXIT_SUCCESS
                   : EXIT_FAILURE;
    }
    if (!initialize_ui(&ui) || !companion_u5_lvgl_target_view_init(&view) ||
        !capture(&view, directory, "face-normal", &ui, 0U) || !set_emotion(&ui, true, 700, 900) ||
        !capture(&view, directory, "face-happy", &ui, 0U) || !set_emotion(&ui, true, -700, 900) ||
        !capture(&view, directory, "face-concerned", &ui, 0U) || !set_emotion(&ui, false, 0, 0) ||
        !capture(&view, directory, "face-unknown", &ui, 0U) ||
        !capture(&view, directory, "face-blink", &ui, 3380U) ||
        !capture_pin_login(&view, &ui, directory) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_OPEN_STATUS, false) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !capture(&view, directory, "menu-status", &ui, 0U) ||
        !dispatch_child_card_click(&view, &ui, view.menu_card_titles[COMPANION_U5_LVGL_MENU_DEVICE],
                                   COMPANION_U5_LVGL_MENU_DEVICE) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !dispatch_child_card_click(&view, &ui, view.menu_card_titles[COMPANION_U5_LVGL_MENU_STATUS],
                                   COMPANION_U5_LVGL_MENU_STATUS) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !capture_menu_card(&view, &ui, directory, COMPANION_U5_LVGL_MENU_DEVICE, "menu-device") ||
        !capture_menu_card(&view, &ui, directory, COMPANION_U5_LVGL_MENU_NETWORK, "menu-network") ||
        !capture_menu_card(&view, &ui, directory, COMPANION_U5_LVGL_MENU_PRIVACY, "menu-privacy") ||
        !capture_menu_card(&view, &ui, directory, COMPANION_U5_LVGL_MENU_CONTROL, "menu-control") ||
        !capture_menu_card(&view, &ui, directory, COMPANION_U5_LVGL_MENU_GAMES, "menu-games") ||
        !capture_menu_card(&view, &ui, directory, COMPANION_U5_LVGL_MENU_SETTINGS,
                           "menu-settings") ||
        !capture_detail_page(&view, &ui, directory, COMPANION_U5_LVGL_MENU_STATUS,
                             "detail-status") ||
        !capture_detail_page(&view, &ui, directory, COMPANION_U5_LVGL_MENU_DEVICE,
                             "detail-device") ||
        !capture_network_transitions(&view, &ui, directory) ||
        !capture_detail_page(&view, &ui, directory, COMPANION_U5_LVGL_MENU_PRIVACY,
                             "detail-privacy") ||
        !capture_detail_page(&view, &ui, directory, COMPANION_U5_LVGL_MENU_CONTROL,
                             "detail-control-readonly") ||
        !capture_detail_page(&view, &ui, directory, COMPANION_U5_LVGL_MENU_SETTINGS,
                             "detail-settings-english") ||
        !move_menu_to(&view, &ui, COMPANION_U5_LVGL_MENU_SETTINGS) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
        !dispatch_view_click(&view, &ui, view.language_chinese_button) ||
        !capture(&view, directory, "detail-settings-chinese", &ui, 0U) ||
        !language_buttons_are_rendered(&view, true) ||
        !chinese_settings_are_renderable(&view) ||
        !dispatch_view_click(&view, &ui, view.language_english_button) ||
        !capture(&view, directory, "detail-settings-english-toggled", &ui, 0U) ||
        !language_buttons_are_rendered(&view, false) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !move_menu_to(&view, &ui, COMPANION_U5_LVGL_MENU_GAMES) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, false) ||
        !capture(&view, directory, "game-menu", &ui, 0U) ||
        !capture_game_page(&view, &ui, directory, 0U, "game-snake") ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_BACK, false) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_OPEN_CONSOLE, true) ||
        !companion_u5_lvgl_target_view_update(&view, &ui.frame) ||
        !move_menu_to(&view, &ui, COMPANION_U5_LVGL_MENU_CONTROL) ||
        !companion_u5_lvgl_ui_touch(&ui, COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE, true) ||
        !capture(&view, directory, "detail-control-authorized", &ui, 0U) ||
        !dispatch_authorized_view_click(&view, &ui, view.control_buttons[0]) ||
        !capture(&view, directory, "detail-control-awaiting-pc9", &ui, 0U)) {
        (void)fprintf(stderr, "LVGL pixel simulation failed\n");
        return EXIT_FAILURE;
    }
    if (!capture_status_values(&view, &ui, directory) ||
        !capture_details_after_chinese_settings(&view, &ui, directory)) {
        (void)fprintf(stderr, "LVGL detail value/transition regression failed\n");
        return EXIT_FAILURE;
    }
    if (!run_navigation_stress(&view, &ui)) {
        (void)fprintf(stderr, "LVGL repeated navigation stress failed\n");
        return EXIT_FAILURE;
    }
    if (!replay_swipe(&gesture, COMPANION_U5_LVGL_PAGE_FACE, 160U, 180U, 160U, 100U,
                      COMPANION_U5_LVGL_TOUCH_OPEN_PIN) ||
        !replay_swipe(&gesture, COMPANION_U5_LVGL_PAGE_MENU, 240U, 120U, 120U, 120U,
                      COMPANION_U5_LVGL_TOUCH_MENU_RIGHT) ||
        !replay_swipe(&gesture, COMPANION_U5_LVGL_PAGE_MENU, 80U, 120U, 200U, 120U,
                      COMPANION_U5_LVGL_TOUCH_MENU_LEFT)) {
        (void)fprintf(stderr, "virtual swipe replay diverged from target gesture rules\n");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
