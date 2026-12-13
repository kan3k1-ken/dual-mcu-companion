#include "lan_video_stream.h"

#include <stddef.h>

static companion_lan_video_stream_result_t reject(companion_lan_video_stream_reason_t reason) {
    return (companion_lan_video_stream_result_t){
        .accepted = false, .reason = reason, .fps = 0U, .frames = 0U};
}

companion_lan_video_stream_result_t
companion_lan_video_stream_admit(const companion_lan_video_stream_request_t *request) {
    if (request == NULL || request->requested_fps < COMPANION_LAN_VIDEO_STREAM_MIN_FPS ||
        request->requested_frames == 0U) {
        return reject(COMPANION_LAN_VIDEO_STREAM_INVALID_INPUT);
    }
    if (request->requested_fps > COMPANION_LAN_VIDEO_MAX_FPS) {
        return reject(COMPANION_LAN_VIDEO_STREAM_RATE_EXCEEDED);
    }
    if (request->requested_frames > COMPANION_LAN_VIDEO_STREAM_MAX_FRAMES) {
        return reject(COMPANION_LAN_VIDEO_STREAM_FRAME_COUNT_EXCEEDED);
    }
    if (request->requested_frames >
        (COMPANION_LAN_VIDEO_STREAM_MAX_DURATION_MS * request->requested_fps) / 1000U + 1U) {
        return reject(COMPANION_LAN_VIDEO_STREAM_DURATION_EXCEEDED);
    }
    return (companion_lan_video_stream_result_t){.accepted = true,
                                                 .reason = COMPANION_LAN_VIDEO_STREAM_OK,
                                                 .fps = request->requested_fps,
                                                 .frames = request->requested_frames};
}

const char *companion_lan_video_stream_reason_name(companion_lan_video_stream_reason_t reason) {
    switch (reason) {
    case COMPANION_LAN_VIDEO_STREAM_OK:
        return "OK";
    case COMPANION_LAN_VIDEO_STREAM_INVALID_INPUT:
        return "INVALID_REQUEST";
    case COMPANION_LAN_VIDEO_STREAM_FRAME_COUNT_EXCEEDED:
        return "FRAME_COUNT_EXCEEDED";
    case COMPANION_LAN_VIDEO_STREAM_RATE_EXCEEDED:
        return "RATE_EXCEEDED";
    case COMPANION_LAN_VIDEO_STREAM_DURATION_EXCEEDED:
        return "DURATION_EXCEEDED";
    default:
        return "INVALID_REQUEST";
    }
}
