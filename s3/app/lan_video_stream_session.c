#include "lan_video_stream_session.h"

#include <stddef.h>

static uint32_t interval_ms(uint32_t fps) { return 1000U / fps; }

bool companion_lan_video_stream_session_start(companion_lan_video_stream_session_t *session,
                                              const companion_lan_video_stream_request_t *request,
                                              uint32_t now_ms) {
    companion_lan_video_stream_result_t admission;

    if (session == NULL || request == NULL || session->active) {
        return false;
    }
    admission = companion_lan_video_stream_admit(request);
    if (!admission.accepted) {
        return false;
    }
    *session = (companion_lan_video_stream_session_t){
        .fps = admission.fps,
        .frames_total = admission.frames,
        .frames_sent = 0U,
        .next_due_ms = now_ms,
        .active = true,
    };
    return true;
}

bool companion_lan_video_stream_session_due(const companion_lan_video_stream_session_t *session,
                                            uint32_t now_ms) {
    if (session == NULL || !session->active || session->frames_sent >= session->frames_total) {
        return false;
    }
    return (int32_t)(now_ms - session->next_due_ms) >= 0;
}

bool companion_lan_video_stream_session_mark_frame(companion_lan_video_stream_session_t *session,
                                                   uint32_t now_ms) {
    if (session == NULL || !companion_lan_video_stream_session_due(session, now_ms)) {
        return false;
    }
    session->frames_sent++;
    if (session->frames_sent >= session->frames_total) {
        session->active = false;
    } else {
        session->next_due_ms += interval_ms(session->fps);
    }
    return true;
}

bool companion_lan_video_stream_session_finished(
    const companion_lan_video_stream_session_t *session) {
    return session == NULL || !session->active;
}
