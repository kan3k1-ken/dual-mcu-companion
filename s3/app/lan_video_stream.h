#ifndef COMPANION_S3_LAN_VIDEO_STREAM_H
#define COMPANION_S3_LAN_VIDEO_STREAM_H

#include <stdbool.h>
#include <stdint.h>

#include "lan_video_privacy.h"

#define COMPANION_LAN_VIDEO_STREAM_MAX_FRAMES (30U)
#define COMPANION_LAN_VIDEO_STREAM_MIN_FPS (1U)
#define COMPANION_LAN_VIDEO_STREAM_MAX_DURATION_MS (6000U)

typedef enum {
    COMPANION_LAN_VIDEO_STREAM_OK = 0,
    COMPANION_LAN_VIDEO_STREAM_INVALID_INPUT,
    COMPANION_LAN_VIDEO_STREAM_FRAME_COUNT_EXCEEDED,
    COMPANION_LAN_VIDEO_STREAM_RATE_EXCEEDED,
    COMPANION_LAN_VIDEO_STREAM_DURATION_EXCEEDED
} companion_lan_video_stream_reason_t;

typedef struct {
    uint32_t requested_fps;
    uint32_t requested_frames;
} companion_lan_video_stream_request_t;

typedef struct {
    bool accepted;
    companion_lan_video_stream_reason_t reason;
    uint32_t fps;
    uint32_t frames;
} companion_lan_video_stream_result_t;

/* Pure admission contract for a bounded MJPEG session. */
companion_lan_video_stream_result_t
companion_lan_video_stream_admit(const companion_lan_video_stream_request_t *request);

const char *companion_lan_video_stream_reason_name(companion_lan_video_stream_reason_t reason);

#endif
