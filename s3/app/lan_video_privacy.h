#ifndef COMPANION_S3_LAN_VIDEO_PRIVACY_H
#define COMPANION_S3_LAN_VIDEO_PRIVACY_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_LAN_VIDEO_MAX_FPS (8U)
#define COMPANION_LAN_VIDEO_MAX_FRAME_BYTES (1024U * 1024U)
#define COMPANION_LAN_VIDEO_MAX_AUTH_AGE_MS (30U * 60U * 1000U)

typedef enum {
    COMPANION_LAN_VIDEO_KIND_CURRENT_PHOTO = 0,
    COMPANION_LAN_VIDEO_KIND_LOW_RATE_STREAM,
    COMPANION_LAN_VIDEO_KIND_COUNT
} companion_lan_video_kind_t;

typedef enum {
    COMPANION_LAN_VIDEO_REASON_OK = 0,
    COMPANION_LAN_VIDEO_REASON_INVALID_INPUT,
    COMPANION_LAN_VIDEO_REASON_PRIVACY_DISABLED,
    COMPANION_LAN_VIDEO_REASON_SCOPE_REQUIRED,
    COMPANION_LAN_VIDEO_REASON_AUTH_REQUIRED,
    COMPANION_LAN_VIDEO_REASON_AUTH_EXPIRED,
    COMPANION_LAN_VIDEO_REASON_RATE_LIMIT,
    COMPANION_LAN_VIDEO_REASON_FRAME_TOO_LARGE
} companion_lan_video_reason_t;

typedef struct {
    companion_lan_video_kind_t kind;
    bool physical_camera_enabled;
    bool camera_scope;
    bool authenticated;
    uint32_t authorization_age_ms;
    uint32_t requested_fps;
    uint32_t frame_bytes;
} companion_lan_video_request_t;

typedef struct {
    bool accepted;
    companion_lan_video_reason_t reason;
} companion_lan_video_result_t;

/*
 * Hardware-independent camera admission. This function does not open a
 * socket, access a camera, retain a frame, or alter privacy state.
 */
companion_lan_video_result_t
companion_lan_video_admit(const companion_lan_video_request_t *request);

#endif
