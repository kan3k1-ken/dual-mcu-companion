#ifndef COMPANION_U5_LVGL_FACE_VIEW_MODEL_H
#define COMPANION_U5_LVGL_FACE_VIEW_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#include "uart_protocol.h"

typedef enum {
    COMPANION_U5_LVGL_FACE_NEUTRAL = 0,
    COMPANION_U5_LVGL_FACE_HAPPY,
    COMPANION_U5_LVGL_FACE_CONCERNED,
    COMPANION_U5_LVGL_FACE_ANGRY,
    COMPANION_U5_LVGL_FACE_EXCITED,
    COMPANION_U5_LVGL_FACE_SLEEPY,
    COMPANION_U5_LVGL_FACE_SMIRK,
    COMPANION_U5_LVGL_FACE_SICK,
    COMPANION_U5_LVGL_FACE_POSE_COUNT
} companion_u5_lvgl_face_pose_t;

typedef struct {
    uint8_t eye_width;
    uint8_t eye_height;
    uint8_t eye_y;
    uint8_t eye_radius;
    uint32_t eye_color;
} companion_u5_lvgl_face_geometry_t;

/* Display-only projection. Unknown or low-confidence emotion facts fall back
 * to neutral. It performs no inference, I/O, allocation or state mutation. */
companion_u5_lvgl_face_pose_t
companion_u5_lvgl_face_pose_project(bool emotion_valid, int16_t valence, uint16_t confidence);

companion_u5_lvgl_face_pose_t
companion_u5_lvgl_assistant_face_pose_project(bool emotion_valid,
                                              companion_uart_assistant_emotion_t emotion);

companion_u5_lvgl_face_geometry_t
companion_u5_lvgl_face_geometry(companion_u5_lvgl_face_pose_t pose);

#endif
