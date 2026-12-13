#include "lvgl_gesture_input.h"

#define COMPANION_U5_SWIPE_MIN_DISTANCE 24
#define COMPANION_U5_SWIPE_AXIS_MARGIN 8

static bool valid_page(companion_u5_lvgl_page_t page) {
    return (unsigned)page < (unsigned)COMPANION_U5_LVGL_PAGE_COUNT;
}

void companion_u5_lvgl_gesture_input_init(companion_u5_lvgl_gesture_input_t *input) {
    if (input != NULL) {
        *input = (companion_u5_lvgl_gesture_input_t){0};
    }
}

bool companion_u5_lvgl_gesture_input_update(companion_u5_lvgl_gesture_input_t *input,
                                            const companion_u5_touch_state_t *touch,
                                            companion_u5_lvgl_page_t page,
                                            companion_u5_lvgl_touch_event_t *event) {
    int32_t right_x;
    int32_t left_x;
    int32_t down_y;
    int32_t up_y;
    int32_t horizontal_distance;
    int32_t vertical_distance;

    if (event != NULL) {
        *event = COMPANION_U5_LVGL_TOUCH_NONE;
    }
    if (input == NULL || touch == NULL || event == NULL || !valid_page(page)) {
        return false;
    }
    if (touch->pressed) {
        if (!input->active) {
            input->active = true;
            input->start_x = touch->x;
            input->start_y = touch->y;
            input->min_x = touch->x;
            input->max_x = touch->x;
            input->min_y = touch->y;
            input->max_y = touch->y;
        }
        if (touch->x < input->min_x) {
            input->min_x = touch->x;
        }
        if (touch->x > input->max_x) {
            input->max_x = touch->x;
        }
        if (touch->y < input->min_y) {
            input->min_y = touch->y;
        }
        if (touch->y > input->max_y) {
            input->max_y = touch->y;
        }
        return false;
    }
    if (!input->active) {
        return false;
    }

    right_x = (int32_t)input->max_x - (int32_t)input->start_x;
    left_x = (int32_t)input->start_x - (int32_t)input->min_x;
    down_y = (int32_t)input->max_y - (int32_t)input->start_y;
    up_y = (int32_t)input->start_y - (int32_t)input->min_y;
    horizontal_distance = right_x > left_x ? right_x : left_x;
    vertical_distance = down_y > up_y ? down_y : up_y;
    input->active = false;

    if (vertical_distance >= COMPANION_U5_SWIPE_MIN_DISTANCE &&
        vertical_distance >= horizontal_distance + COMPANION_U5_SWIPE_AXIS_MARGIN) {
        if (up_y >= down_y && page == COMPANION_U5_LVGL_PAGE_FACE) {
            *event = COMPANION_U5_LVGL_TOUCH_OPEN_PIN;
        } else if (down_y > up_y && page != COMPANION_U5_LVGL_PAGE_FACE) {
            *event = COMPANION_U5_LVGL_TOUCH_CLOSE_STATUS;
        }
    } else if (page == COMPANION_U5_LVGL_PAGE_MENU &&
               horizontal_distance >= COMPANION_U5_SWIPE_MIN_DISTANCE &&
               horizontal_distance >= vertical_distance + COMPANION_U5_SWIPE_AXIS_MARGIN) {
        *event = left_x >= right_x ? COMPANION_U5_LVGL_TOUCH_MENU_RIGHT
                                   : COMPANION_U5_LVGL_TOUCH_MENU_LEFT;
    } else if (horizontal_distance < COMPANION_U5_SWIPE_MIN_DISTANCE &&
               vertical_distance < COMPANION_U5_SWIPE_MIN_DISTANCE) {
        if (page == COMPANION_U5_LVGL_PAGE_MENU) {
            *event = COMPANION_U5_LVGL_TOUCH_MENU_ACTIVATE;
        } else if (page == COMPANION_U5_LVGL_PAGE_DETAIL || page == COMPANION_U5_LVGL_PAGE_GAME) {
            *event = COMPANION_U5_LVGL_TOUCH_BACK;
        }
    }
    return *event != COMPANION_U5_LVGL_TOUCH_NONE;
}
