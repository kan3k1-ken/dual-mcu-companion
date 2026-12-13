#ifndef COMPANION_S3_RESOURCE_SCHEDULER_H
#define COMPANION_S3_RESOURCE_SCHEDULER_H

#include <stdbool.h>

typedef enum {
    COMPANION_S3_MODE_STANDBY = 0,
    COMPANION_S3_MODE_CONVERSATION,
    COMPANION_S3_MODE_VISION,
    COMPANION_S3_MODE_LOCAL_MODEL,
    COMPANION_S3_MODE_REMOTE_OBSERVATION,
    COMPANION_S3_MODE_COUNT
} companion_s3_mode_t;

typedef enum {
    COMPANION_S3_SERVICE_NONE = 0,
    COMPANION_S3_SERVICE_VOICE_SESSION,
    COMPANION_S3_SERVICE_VISION_INFERENCE,
    COMPANION_S3_SERVICE_LOCAL_MODEL_INFERENCE,
    COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD,
    COMPANION_S3_SERVICE_COUNT
} companion_s3_service_t;

typedef enum {
    COMPANION_S3_SCHEDULER_OK = 0,
    COMPANION_S3_SCHEDULER_INVALID_INPUT,
    COMPANION_S3_SCHEDULER_MODE_SERVICE_MISMATCH,
    COMPANION_S3_SCHEDULER_HIGH_LOAD_BUSY
} companion_s3_scheduler_reason_t;

typedef struct {
    companion_s3_mode_t mode;
    companion_s3_service_t active_service;
} companion_s3_scheduler_state_t;

typedef struct {
    bool accepted;
    companion_s3_scheduler_reason_t reason;
} companion_s3_scheduler_result_t;

/* Establishes the only safe initial state before a provider owns a reservation. */
bool companion_s3_scheduler_init(companion_s3_scheduler_state_t *state);

/**
 * Owner: S3 service coordinator; caller serializes the scheduler state. Valid input: one
 * declared product mode and its matching high-load service. Return/error: accepts only the
 * profile's mode/service pairs and at most one high-load service; duplicate or conflicting input
 * leaves state unchanged. This function does not access Wi-Fi, I2S, camera, SD, PSRAM, GPIO,
 * UART, allocate, block, or perform I/O. Call context: task or host-test; not an ISR.
 */
companion_s3_scheduler_result_t companion_s3_scheduler_select(companion_s3_scheduler_state_t *state,
                                                              companion_s3_mode_t mode,
                                                              companion_s3_service_t service);

/* Explicitly release the current high-load reservation after cancellation,
 * provider error, resource violation, or invalid output. */
bool companion_s3_scheduler_release(companion_s3_scheduler_state_t *state);

#endif
