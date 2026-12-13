#ifndef COMPANION_U5_LVGL_GESTURE_INPUT_H
#define COMPANION_U5_LVGL_GESTURE_INPUT_H

#include "lvgl_ui.h"
#include "u5_touch_port.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool active;
    uint16_t start_x;
    uint16_t start_y;
    uint16_t min_x;
    uint16_t max_x;
    uint16_t min_y;
    uint16_t max_y;
} companion_u5_lvgl_gesture_input_t;

/* Task-context only. The caller supplies the already filtered, landscape
 * touch state shared with LVGL. No hardware access, allocation or I/O occurs
 * here. A true result publishes exactly one navigation event on release. */
void companion_u5_lvgl_gesture_input_init(companion_u5_lvgl_gesture_input_t *input);
bool companion_u5_lvgl_gesture_input_update(companion_u5_lvgl_gesture_input_t *input,
                                            const companion_u5_touch_state_t *touch,
                                            companion_u5_lvgl_page_t page,
                                            companion_u5_lvgl_touch_event_t *event);

#endif
