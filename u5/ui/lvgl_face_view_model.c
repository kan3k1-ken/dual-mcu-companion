#include "lvgl_face_view_model.h"

#define COMPANION_U5_LVGL_FACE_MIN_CONFIDENCE (500U)
#define COMPANION_U5_LVGL_FACE_VALENCE_THRESHOLD (150)

companion_u5_lvgl_face_pose_t
companion_u5_lvgl_face_pose_project(bool emotion_valid, int16_t valence, uint16_t confidence) {
    if (!emotion_valid || confidence < COMPANION_U5_LVGL_FACE_MIN_CONFIDENCE)
        return COMPANION_U5_LVGL_FACE_NEUTRAL;
    if (valence >= COMPANION_U5_LVGL_FACE_VALENCE_THRESHOLD)
        return COMPANION_U5_LVGL_FACE_HAPPY;
    if (valence <= -COMPANION_U5_LVGL_FACE_VALENCE_THRESHOLD)
        return COMPANION_U5_LVGL_FACE_CONCERNED;
    return COMPANION_U5_LVGL_FACE_NEUTRAL;
}

companion_u5_lvgl_face_pose_t
companion_u5_lvgl_assistant_face_pose_project(bool emotion_valid,
                                              companion_uart_assistant_emotion_t emotion) {
    if (!emotion_valid || emotion <= COMPANION_UART_ASSISTANT_EMOTION_NONE ||
        emotion >= COMPANION_UART_ASSISTANT_EMOTION_COUNT) {
        return COMPANION_U5_LVGL_FACE_NEUTRAL;
    }
    switch (emotion) {
    case COMPANION_UART_ASSISTANT_EMOTION_HAPPY:
    case COMPANION_UART_ASSISTANT_EMOTION_LAUGHING:
    case COMPANION_UART_ASSISTANT_EMOTION_FUNNY:
    case COMPANION_UART_ASSISTANT_EMOTION_LOVING:
    case COMPANION_UART_ASSISTANT_EMOTION_KISSY:
    case COMPANION_UART_ASSISTANT_EMOTION_CONFIDENT:
        return COMPANION_U5_LVGL_FACE_HAPPY;
    case COMPANION_UART_ASSISTANT_EMOTION_SAD:
    case COMPANION_UART_ASSISTANT_EMOTION_CRYING:
    case COMPANION_UART_ASSISTANT_EMOTION_EMBARRASSED:
    case COMPANION_UART_ASSISTANT_EMOTION_CONFUSED:
        return COMPANION_U5_LVGL_FACE_CONCERNED;
    case COMPANION_UART_ASSISTANT_EMOTION_ANGRY:
    case COMPANION_UART_ASSISTANT_EMOTION_SHOCKED:
        return COMPANION_U5_LVGL_FACE_ANGRY;
    case COMPANION_UART_ASSISTANT_EMOTION_SURPRISED:
        return COMPANION_U5_LVGL_FACE_EXCITED;
    case COMPANION_UART_ASSISTANT_EMOTION_SLEEPY:
        return COMPANION_U5_LVGL_FACE_SLEEPY;
    case COMPANION_UART_ASSISTANT_EMOTION_WINKING:
    case COMPANION_UART_ASSISTANT_EMOTION_COOL:
    case COMPANION_UART_ASSISTANT_EMOTION_SILLY:
        return COMPANION_U5_LVGL_FACE_SMIRK;
    case COMPANION_UART_ASSISTANT_EMOTION_NEUTRAL:
    case COMPANION_UART_ASSISTANT_EMOTION_THINKING:
    case COMPANION_UART_ASSISTANT_EMOTION_RELAXED:
    case COMPANION_UART_ASSISTANT_EMOTION_DELICIOUS:
    case COMPANION_UART_ASSISTANT_EMOTION_NONE:
    case COMPANION_UART_ASSISTANT_EMOTION_COUNT:
    default:
        return COMPANION_U5_LVGL_FACE_NEUTRAL;
    }
}

companion_u5_lvgl_face_geometry_t
companion_u5_lvgl_face_geometry(companion_u5_lvgl_face_pose_t pose) {
    switch (pose) {
    case COMPANION_U5_LVGL_FACE_HAPPY:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 35U,
                                                   .eye_height = 31U,
                                                   .eye_y = 27U,
                                                   .eye_radius = 16U,
                                                   .eye_color = 0x70E6F0U};
    case COMPANION_U5_LVGL_FACE_CONCERNED:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 34U,
                                                   .eye_height = 51U,
                                                   .eye_y = 16U,
                                                   .eye_radius = 9U,
                                                   .eye_color = 0xFFB36BU};
    case COMPANION_U5_LVGL_FACE_ANGRY:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 39U,
                                                   .eye_height = 18U,
                                                   .eye_y = 31U,
                                                   .eye_radius = 9U,
                                                   .eye_color = 0xFF6B5FU};
    case COMPANION_U5_LVGL_FACE_EXCITED:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 43U,
                                                   .eye_height = 52U,
                                                   .eye_y = 14U,
                                                   .eye_radius = 22U,
                                                   .eye_color = 0xFFB454U};
    case COMPANION_U5_LVGL_FACE_SLEEPY:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 39U,
                                                   .eye_height = 8U,
                                                   .eye_y = 35U,
                                                   .eye_radius = 8U,
                                                   .eye_color = 0xAAB7C9U};
    case COMPANION_U5_LVGL_FACE_SMIRK:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 39U,
                                                   .eye_height = 47U,
                                                   .eye_y = 19U,
                                                   .eye_radius = 15U,
                                                   .eye_color = 0xB995FFU};
    case COMPANION_U5_LVGL_FACE_SICK:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 30U,
                                                   .eye_height = 18U,
                                                   .eye_y = 31U,
                                                   .eye_radius = 14U,
                                                   .eye_color = 0xA7D66BU};
    case COMPANION_U5_LVGL_FACE_NEUTRAL:
    default:
        return (companion_u5_lvgl_face_geometry_t){.eye_width = 39U,
                                                   .eye_height = 47U,
                                                   .eye_y = 19U,
                                                   .eye_radius = 15U,
                                                   .eye_color = 0x77B6FFU};
    }
}
