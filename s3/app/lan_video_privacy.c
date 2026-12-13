#include "lan_video_privacy.h"

#include <stddef.h>

static companion_lan_video_result_t reject(companion_lan_video_reason_t reason) {
    return (companion_lan_video_result_t){.accepted = false, .reason = reason};
}

companion_lan_video_result_t
companion_lan_video_admit(const companion_lan_video_request_t *request) {
    if (request == NULL || request->kind < COMPANION_LAN_VIDEO_KIND_CURRENT_PHOTO ||
        request->kind >= COMPANION_LAN_VIDEO_KIND_COUNT) {
        return reject(COMPANION_LAN_VIDEO_REASON_INVALID_INPUT);
    }
    if (!request->physical_camera_enabled) {
        return reject(COMPANION_LAN_VIDEO_REASON_PRIVACY_DISABLED);
    }
    if (!request->camera_scope) {
        return reject(COMPANION_LAN_VIDEO_REASON_SCOPE_REQUIRED);
    }
    if (!request->authenticated) {
        return reject(COMPANION_LAN_VIDEO_REASON_AUTH_REQUIRED);
    }
    /* The grant is valid only while strictly younger than the fixed session age. */
    if (request->authorization_age_ms >= COMPANION_LAN_VIDEO_MAX_AUTH_AGE_MS) {
        return reject(COMPANION_LAN_VIDEO_REASON_AUTH_EXPIRED);
    }
    if (request->frame_bytes == 0U || request->frame_bytes > COMPANION_LAN_VIDEO_MAX_FRAME_BYTES) {
        return reject(COMPANION_LAN_VIDEO_REASON_FRAME_TOO_LARGE);
    }
    if (request->kind == COMPANION_LAN_VIDEO_KIND_LOW_RATE_STREAM &&
        (request->requested_fps == 0U || request->requested_fps > COMPANION_LAN_VIDEO_MAX_FPS)) {
        return reject(COMPANION_LAN_VIDEO_REASON_RATE_LIMIT);
    }
    if (request->kind == COMPANION_LAN_VIDEO_KIND_CURRENT_PHOTO && request->requested_fps != 0U) {
        return reject(COMPANION_LAN_VIDEO_REASON_INVALID_INPUT);
    }
    return (companion_lan_video_result_t){.accepted = true,
                                          .reason = COMPANION_LAN_VIDEO_REASON_OK};
}
