#ifndef COMPANION_S3_LAN_VIDEO_WORKER_LIFECYCLE_H
#define COMPANION_S3_LAN_VIDEO_WORKER_LIFECYCLE_H

#include "companion_contracts.h"
#include "lan_video_stream_session.h"
#include "video_tuning.h"

static inline bool companion_s3_video_role_allowed(companion_role_t role) {
    return role == COMPANION_ROLE_ADMINISTRATOR;
}

/* Runtime authentication, privacy and expiry must still be checked per frame. */
static inline bool companion_s3_video_session_start(companion_lan_video_stream_session_t *session,
                                                    uint32_t fps, uint32_t frames,
                                                    uint32_t request_id, companion_role_t role,
                                                    uint32_t now_ms) {
    if (request_id == 0U || !companion_s3_video_role_allowed(role) || fps == 0U ||
        fps > COMPANION_S3_VIDEO_EXPERIMENT_MAX_FPS) {
        return false;
    }
    const companion_lan_video_stream_request_t request = {
        .requested_fps =
            frames == 0U && fps > COMPANION_LAN_VIDEO_MAX_FPS ? COMPANION_LAN_VIDEO_MAX_FPS : fps,
        .requested_frames = frames == 0U ? 1U : frames};
    if (frames != 0U && request_id > UINT32_MAX - (frames - 1U)) {
        return false;
    }
    if (!companion_lan_video_stream_session_start(session, &request, now_ms)) {
        return false;
    }
    if (frames == 0U) {
        session->fps = fps;
        session->frames_total = UINT32_MAX - request_id + 1U;
    }
    return true;
}

#endif
