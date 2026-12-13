#include "pwa_media_api.h"

#include <stddef.h>

static companion_s3_pwa_photo_result_t reject(companion_s3_pwa_photo_reason_t reason) {
    return (companion_s3_pwa_photo_result_t){
        .accepted = false, .reason = reason, .frame_length = 0U};
}

static companion_s3_pwa_photo_reason_t map_video_reason(companion_lan_video_reason_t reason) {
    switch (reason) {
    case COMPANION_LAN_VIDEO_REASON_PRIVACY_DISABLED:
        return COMPANION_S3_PWA_PHOTO_PRIVACY_DISABLED;
    case COMPANION_LAN_VIDEO_REASON_SCOPE_REQUIRED:
        return COMPANION_S3_PWA_PHOTO_SCOPE_REQUIRED;
    case COMPANION_LAN_VIDEO_REASON_AUTH_REQUIRED:
        return COMPANION_S3_PWA_PHOTO_AUTH_REQUIRED;
    case COMPANION_LAN_VIDEO_REASON_AUTH_EXPIRED:
        return COMPANION_S3_PWA_PHOTO_AUTH_EXPIRED;
    case COMPANION_LAN_VIDEO_REASON_FRAME_TOO_LARGE:
        return COMPANION_S3_PWA_PHOTO_FRAME_TOO_LARGE;
    case COMPANION_LAN_VIDEO_REASON_INVALID_INPUT:
    case COMPANION_LAN_VIDEO_REASON_RATE_LIMIT:
    default:
        return COMPANION_S3_PWA_PHOTO_INVALID_INPUT;
    }
}

static companion_s3_pwa_photo_reason_t admit_video(const companion_s3_pwa_photo_request_t *request,
                                                   size_t frame_bytes) {
    const companion_lan_video_request_t video_request = {
        .kind = COMPANION_LAN_VIDEO_KIND_CURRENT_PHOTO,
        .physical_camera_enabled = request->physical_camera_state == COMPANION_S3_PRIVACY_ENABLED,
        .camera_scope = request->camera_scope,
        .authenticated = request->authenticated,
        .authorization_age_ms = request->authorization_age_ms,
        .requested_fps = 0U,
        .frame_bytes = frame_bytes,
    };
    const companion_lan_video_result_t video_result = companion_lan_video_admit(&video_request);

    return video_result.accepted ? COMPANION_S3_PWA_PHOTO_OK
                                 : map_video_reason(video_result.reason);
}

companion_s3_pwa_photo_result_t
companion_s3_pwa_photo_capture(const companion_s3_pwa_photo_request_t *request,
                               companion_s3_pwa_photo_provider_fn provider, void *provider_context,
                               uint8_t *output, size_t output_capacity, size_t *output_length) {
    companion_s3_pwa_photo_reason_t admission_reason;
    size_t frame_length = 0U;

    if (output_length != NULL) {
        *output_length = 0U;
    }
    if (request == NULL || output == NULL || output_length == NULL || request->session_id == 0U ||
        request->request_id == 0U) {
        return reject(COMPANION_S3_PWA_PHOTO_INVALID_INPUT);
    }
    if (output_capacity == 0U) {
        return reject(COMPANION_S3_PWA_PHOTO_OUTPUT_TOO_SMALL);
    }
    if (output_capacity > COMPANION_S3_PWA_PHOTO_FRAME_CAPACITY) {
        return reject(COMPANION_S3_PWA_PHOTO_OUTPUT_CAPACITY_INVALID);
    }
    if (request->physical_camera_state == COMPANION_S3_PRIVACY_UNKNOWN) {
        return reject(COMPANION_S3_PWA_PHOTO_PRIVACY_UNKNOWN);
    }
    admission_reason = admit_video(request, output_capacity);
    if (admission_reason != COMPANION_S3_PWA_PHOTO_OK) {
        return reject(admission_reason);
    }
    if (provider == NULL) {
        return reject(COMPANION_S3_PWA_PHOTO_PROVIDER_UNAVAILABLE);
    }
    if (!provider(provider_context, request->session_id, request->request_id, output,
                  output_capacity, &frame_length)) {
        return reject(COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED);
    }
    if (frame_length == 0U) {
        return reject(COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED);
    }
    if (frame_length > output_capacity || frame_length > COMPANION_S3_PWA_PHOTO_FRAME_CAPACITY) {
        return reject(COMPANION_S3_PWA_PHOTO_FRAME_TOO_LARGE);
    }
    admission_reason = admit_video(request, frame_length);
    if (admission_reason != COMPANION_S3_PWA_PHOTO_OK) {
        return reject(admission_reason);
    }
    *output_length = frame_length;
    return (companion_s3_pwa_photo_result_t){
        .accepted = true, .reason = COMPANION_S3_PWA_PHOTO_OK, .frame_length = frame_length};
}

const char *companion_s3_pwa_photo_reason_name(companion_s3_pwa_photo_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_PWA_PHOTO_OK:
        return "OK";
    case COMPANION_S3_PWA_PHOTO_INVALID_INPUT:
        return "INVALID_REQUEST";
    case COMPANION_S3_PWA_PHOTO_AUTH_REQUIRED:
        return "AUTH_REQUIRED";
    case COMPANION_S3_PWA_PHOTO_PRIVACY_UNKNOWN:
        return "PRIVACY_UNKNOWN";
    case COMPANION_S3_PWA_PHOTO_PRIVACY_DISABLED:
        return "PRIVACY_DISABLED";
    case COMPANION_S3_PWA_PHOTO_SCOPE_REQUIRED:
        return "SCOPE_REQUIRED";
    case COMPANION_S3_PWA_PHOTO_AUTH_EXPIRED:
        return "AUTH_EXPIRED";
    case COMPANION_S3_PWA_PHOTO_PROVIDER_UNAVAILABLE:
        return "CAMERA_PROVIDER_UNAVAILABLE";
    case COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED:
        return "CAPTURE_FAILED";
    case COMPANION_S3_PWA_PHOTO_FRAME_TOO_LARGE:
        return "FRAME_TOO_LARGE";
    case COMPANION_S3_PWA_PHOTO_OUTPUT_TOO_SMALL:
        return "OUTPUT_TOO_SMALL";
    case COMPANION_S3_PWA_PHOTO_OUTPUT_CAPACITY_INVALID:
        return "OUTPUT_CAPACITY_INVALID";
    default:
        return "INVALID_REQUEST";
    }
}

const char *companion_s3_pwa_photo_http_status(companion_s3_pwa_photo_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_PWA_PHOTO_OK:
        return "200 OK";
    case COMPANION_S3_PWA_PHOTO_AUTH_REQUIRED:
    case COMPANION_S3_PWA_PHOTO_AUTH_EXPIRED:
        return "401 Unauthorized";
    case COMPANION_S3_PWA_PHOTO_PRIVACY_UNKNOWN:
    case COMPANION_S3_PWA_PHOTO_PRIVACY_DISABLED:
    case COMPANION_S3_PWA_PHOTO_SCOPE_REQUIRED:
        return "403 Forbidden";
    case COMPANION_S3_PWA_PHOTO_PROVIDER_UNAVAILABLE:
        return "503 Service Unavailable";
    case COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED:
        return "502 Bad Gateway";
    case COMPANION_S3_PWA_PHOTO_FRAME_TOO_LARGE:
    case COMPANION_S3_PWA_PHOTO_OUTPUT_TOO_SMALL:
    case COMPANION_S3_PWA_PHOTO_OUTPUT_CAPACITY_INVALID:
    case COMPANION_S3_PWA_PHOTO_INVALID_INPUT:
    default:
        return "400 Bad Request";
    }
}
