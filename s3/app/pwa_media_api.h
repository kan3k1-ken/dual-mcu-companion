#ifndef COMPANION_S3_PWA_MEDIA_API_H
#define COMPANION_S3_PWA_MEDIA_API_H

#include "lan_video_privacy.h"
#include "privacy_memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One-shot QVGA JPEG responses are deliberately bounded to the same 64 KiB
 * caller-owned budget as the reviewed OV2640 target binding. */
#define COMPANION_S3_PWA_PHOTO_FRAME_CAPACITY (64U * 1024U)

typedef enum {
    COMPANION_S3_PWA_PHOTO_OK = 0,
    COMPANION_S3_PWA_PHOTO_INVALID_INPUT,
    COMPANION_S3_PWA_PHOTO_AUTH_REQUIRED,
    COMPANION_S3_PWA_PHOTO_PRIVACY_UNKNOWN,
    COMPANION_S3_PWA_PHOTO_PRIVACY_DISABLED,
    COMPANION_S3_PWA_PHOTO_SCOPE_REQUIRED,
    COMPANION_S3_PWA_PHOTO_AUTH_EXPIRED,
    COMPANION_S3_PWA_PHOTO_PROVIDER_UNAVAILABLE,
    COMPANION_S3_PWA_PHOTO_CAPTURE_FAILED,
    COMPANION_S3_PWA_PHOTO_FRAME_TOO_LARGE,
    COMPANION_S3_PWA_PHOTO_OUTPUT_TOO_SMALL,
    COMPANION_S3_PWA_PHOTO_OUTPUT_CAPACITY_INVALID
} companion_s3_pwa_photo_reason_t;

typedef struct {
    bool authenticated;
    companion_s3_privacy_state_t physical_camera_state;
    bool camera_scope;
    uint32_t authorization_age_ms;
    uint32_t session_id;
    uint32_t request_id;
} companion_s3_pwa_photo_request_t;

typedef bool (*companion_s3_pwa_photo_provider_fn)(void *context, uint32_t session_id,
                                                   uint32_t request_id, uint8_t *output,
                                                   size_t output_capacity, size_t *output_length);

typedef struct {
    bool accepted;
    companion_s3_pwa_photo_reason_t reason;
    size_t frame_length;
} companion_s3_pwa_photo_result_t;

/*
 * Owner: S3 PWA application boundary. The caller supplies a current,
 * server-owned request and a target-owned bounded provider. The provider is
 * invoked at most once and is never retained. Raw media stays in caller-owned
 * storage for the duration of this call; no allocation, persistence, network
 * access, or physical camera operation occurs here.
 */
companion_s3_pwa_photo_result_t
companion_s3_pwa_photo_capture(const companion_s3_pwa_photo_request_t *request,
                               companion_s3_pwa_photo_provider_fn provider, void *provider_context,
                               uint8_t *output, size_t output_capacity, size_t *output_length);

const char *companion_s3_pwa_photo_reason_name(companion_s3_pwa_photo_reason_t reason);
const char *companion_s3_pwa_photo_http_status(companion_s3_pwa_photo_reason_t reason);

#endif
