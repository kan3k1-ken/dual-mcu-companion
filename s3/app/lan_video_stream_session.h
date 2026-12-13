#ifndef COMPANION_S3_LAN_VIDEO_STREAM_SESSION_H
#define COMPANION_S3_LAN_VIDEO_STREAM_SESSION_H

#include "lan_video_stream.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t fps;
    uint32_t frames_total;
    uint32_t frames_sent;
    uint32_t next_due_ms;
    bool active;
} companion_lan_video_stream_session_t;

bool companion_lan_video_stream_session_start(companion_lan_video_stream_session_t *session,
                                              const companion_lan_video_stream_request_t *request,
                                              uint32_t now_ms);

bool companion_lan_video_stream_session_due(const companion_lan_video_stream_session_t *session,
                                            uint32_t now_ms);

bool companion_lan_video_stream_session_mark_frame(companion_lan_video_stream_session_t *session,
                                                   uint32_t now_ms);

bool companion_lan_video_stream_session_finished(
    const companion_lan_video_stream_session_t *session);

#endif
