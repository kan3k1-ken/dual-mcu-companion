#ifndef COMPANION_S3_FACE_CAPTURE_GATE_H
#define COMPANION_S3_FACE_CAPTURE_GATE_H
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef enum {
    COMPANION_FACE_CAPTURE_READY = 0,
    COMPANION_FACE_CAPTURE_NO_FACE,
    COMPANION_FACE_CAPTURE_MULTIPLE,
    COMPANION_FACE_CAPTURE_DISTANCE,
    COMPANION_FACE_CAPTURE_CENTER,
    COMPANION_FACE_CAPTURE_POSE,
    COMPANION_FACE_CAPTURE_LIGHT,
    COMPANION_FACE_CAPTURE_DETAIL,
    COMPANION_FACE_CAPTURE_HOLD,
    COMPANION_FACE_CAPTURE_MODEL_ERROR
} companion_face_capture_reason_t;

typedef struct {
    uint16_t width, height, faces;
    int16_t box[4];
    int16_t points[10];
    bool landmarks;
    uint16_t luminance;
    uint16_t detail;
} companion_face_capture_sample_t;

typedef struct {
    companion_face_capture_sample_t previous;
    uint32_t first_ms, last_ms;
    uint8_t consecutive;
} companion_face_capture_gate_t;

static inline const char *companion_face_capture_reason_name(companion_face_capture_reason_t r) {
    switch (r) {
    case COMPANION_FACE_CAPTURE_READY:
        return "READY";
    case COMPANION_FACE_CAPTURE_NO_FACE:
        return "NO_FACE";
    case COMPANION_FACE_CAPTURE_MULTIPLE:
        return "MULTIPLE_FACES";
    case COMPANION_FACE_CAPTURE_DISTANCE:
        return "FACE_DISTANCE";
    case COMPANION_FACE_CAPTURE_CENTER:
        return "CENTER_FACE";
    case COMPANION_FACE_CAPTURE_POSE:
        return "FACE_FORWARD";
    case COMPANION_FACE_CAPTURE_LIGHT:
        return "FACE_LIGHTING";
    case COMPANION_FACE_CAPTURE_DETAIL:
        return "FACE_BLURRED";
    case COMPANION_FACE_CAPTURE_HOLD:
        return "HOLD_STILL";
    default:
        return "MODEL_UNAVAILABLE";
    }
}

static inline companion_face_capture_reason_t
companion_face_capture_quality(const companion_face_capture_sample_t *s) {
    if (s == NULL || s->width == 0 || s->height == 0 || s->width > 1920 || s->height > 1920) {
        return COMPANION_FACE_CAPTURE_MODEL_ERROR;
    }
    if (s->faces == 0) {
        return COMPANION_FACE_CAPTURE_NO_FACE;
    }
    if (s->faces != 1) {
        return COMPANION_FACE_CAPTURE_MULTIPLE;
    }
    const int w = s->box[2] - s->box[0], h = s->box[3] - s->box[1];
    if (s->box[0] < 0 || s->box[1] < 0 || s->box[2] >= s->width || s->box[3] >= s->height ||
        w < 64 || h < 64 || w * 100 < s->width * 15 || w * 100 > s->width * 85 ||
        h * 100 > s->height * 95) {
        return COMPANION_FACE_CAPTURE_DISTANCE;
    }
    if (abs(s->box[0] + s->box[2] - s->width) * 100 > s->width * 45 ||
        abs(s->box[1] + s->box[3] - s->height) * 100 > s->height * 45) {
        return COMPANION_FACE_CAPTURE_CENTER;
    }
    if (!s->landmarks) {
        return COMPANION_FACE_CAPTURE_POSE;
    }
    for (unsigned i = 0; i < 10; i += 2) {
        if (s->points[i] < s->box[0] || s->points[i] > s->box[2] || s->points[i + 1] < s->box[1] ||
            s->points[i + 1] > s->box[3]) {
            return COMPANION_FACE_CAPTURE_POSE;
        }
    }
    /* Official MFN order: left eye, left mouth, nose, right eye, right mouth. */
    const int eye_width = s->points[6] - s->points[0];
    if (eye_width < w / 5 || abs(s->points[7] - s->points[1]) > eye_width / 4 ||
        s->points[4] <= s->points[0] || s->points[4] >= s->points[6] ||
        abs(2 * s->points[4] - s->points[0] - s->points[6]) > eye_width / 2 ||
        s->points[5] <= (s->points[1] + s->points[7]) / 2 || s->points[3] <= s->points[5] ||
        s->points[9] <= s->points[5]) {
        return COMPANION_FACE_CAPTURE_POSE;
    }
    if (s->luminance < 25 || s->luminance > 240) {
        return COMPANION_FACE_CAPTURE_LIGHT;
    }
    /* The OV2640 module has no focus control. Require measurable edge detail,
     * while accepting the module's documented nonzero floor so capture cannot
     * deadlock on a fixed-focus hardware limitation. */
    if (s->detail == 0) {
        return COMPANION_FACE_CAPTURE_DETAIL;
    }
    return COMPANION_FACE_CAPTURE_READY;
}

static inline companion_face_capture_reason_t
companion_face_capture_step(companion_face_capture_gate_t *g,
                            const companion_face_capture_sample_t *s, uint32_t now) {
    if (g == NULL) {
        return COMPANION_FACE_CAPTURE_MODEL_ERROR;
    }
    companion_face_capture_reason_t r = companion_face_capture_quality(s);
    if (r != COMPANION_FACE_CAPTURE_READY) {
        g->consecutive = 0;
        return r;
    }
    bool stable = g->consecutive != 0 && s->width == g->previous.width &&
                  s->height == g->previous.height && now - g->last_ms <= 2500;
    for (unsigned i = 0; i < 4 && stable; ++i) {
        stable = abs(s->box[i] - g->previous.box[i]) <= (i % 2 ? s->height : s->width) / 25;
    }
    if (!stable) {
        g->consecutive = 1;
        g->first_ms = now;
    } else if (now - g->last_ms >= 100 && g->consecutive < 2) {
        ++g->consecutive;
    }
    g->previous = *s;
    g->last_ms = now;
    return g->consecutive >= 2 && now - g->first_ms >= 150 ? COMPANION_FACE_CAPTURE_READY
                                                           : COMPANION_FACE_CAPTURE_HOLD;
}
#endif
