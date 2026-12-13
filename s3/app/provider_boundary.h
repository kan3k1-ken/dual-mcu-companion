#ifndef COMPANION_S3_PROVIDER_BOUNDARY_H
#define COMPANION_S3_PROVIDER_BOUNDARY_H

#include <stdbool.h>
#include <stdint.h>

#include "companion_contracts.h"

typedef enum {
    COMPANION_S3_PROVIDER_LOCAL_MODEL = 0,
    COMPANION_S3_PROVIDER_ASR,
    COMPANION_S3_PROVIDER_TTS,
    COMPANION_S3_PROVIDER_REMOTE,
    COMPANION_S3_PROVIDER_COUNT
} companion_s3_provider_kind_t;

typedef enum {
    COMPANION_S3_PROVIDER_OFFLINE = 0,
    COMPANION_S3_PROVIDER_DEGRADED,
    COMPANION_S3_PROVIDER_ONLINE,
    COMPANION_S3_PROVIDER_AVAILABILITY_COUNT
} companion_s3_provider_availability_t;

typedef enum {
    COMPANION_S3_PROVIDER_OUTPUT_TEXT = 0,
    COMPANION_S3_PROVIDER_OUTPUT_AUDIO,
    COMPANION_S3_PROVIDER_OUTPUT_VISION_EVENT,
    COMPANION_S3_PROVIDER_OUTPUT_DECLARED_INTENT,
    COMPANION_S3_PROVIDER_OUTPUT_ERROR,
    COMPANION_S3_PROVIDER_OUTPUT_COUNT
} companion_s3_provider_output_t;

#define COMPANION_S3_PROVIDER_OUTPUT_BYTES_MAX (2048U)

typedef enum {
    COMPANION_S3_PROVIDER_OK = 0,
    COMPANION_S3_PROVIDER_INVALID_INPUT,
    COMPANION_S3_PROVIDER_OFFLINE_FALLBACK,
    COMPANION_S3_PROVIDER_PRIVACY_REQUIRED,
    COMPANION_S3_PROVIDER_RESOURCE_CONFLICT,
    COMPANION_S3_PROVIDER_OUTPUT_INVALID
} companion_s3_provider_reason_t;

typedef struct {
    companion_s3_provider_kind_t provider;
    companion_s3_provider_availability_t availability;
    companion_s3_provider_output_t output;
    bool model_id_present;
    /* Text output retains its exact text byte count for UTF-8/output checks. */
    uint32_t text_bytes;
    /* Every provider output carries a bounded serialized size. */
    uint32_t output_bytes;
    bool high_load_exclusive;
    bool capture_used;
    /* Vision-event output requires capture_used; capture_allowed must also be
     * true whenever capture_used is true. */
    bool capture_allowed;
    uint32_t deadline_ms;
    /* The normalized shared intent is validated here; a caller-provided
     * boolean is intentionally not part of this boundary. */
    companion_intent_t intent;
} companion_s3_provider_request_t;

typedef struct {
    bool accepted;
    companion_s3_provider_reason_t reason;
} companion_s3_provider_result_t;

companion_s3_provider_result_t
companion_s3_provider_validate(const companion_s3_provider_request_t *request);

#endif
