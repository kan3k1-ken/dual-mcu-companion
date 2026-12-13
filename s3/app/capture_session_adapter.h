#ifndef COMPANION_S3_CAPTURE_SESSION_ADAPTER_H
#define COMPANION_S3_CAPTURE_SESSION_ADAPTER_H

#include "privacy_memory.h"
#include "resource_scheduler.h"

#include <stdbool.h>

typedef enum {
    COMPANION_S3_CAPTURE_SESSION_CAMERA = 0,
    COMPANION_S3_CAPTURE_SESSION_MICROPHONE,
    COMPANION_S3_CAPTURE_SESSION_COUNT
} companion_s3_capture_session_kind_t;

typedef enum {
    COMPANION_S3_CAPTURE_SESSION_IDLE = 0,
    COMPANION_S3_CAPTURE_SESSION_ACTIVE,
    COMPANION_S3_CAPTURE_SESSION_FAULT
} companion_s3_capture_session_state_t;

typedef enum {
    COMPANION_S3_CAPTURE_SESSION_OK = 0,
    COMPANION_S3_CAPTURE_SESSION_INVALID_INPUT,
    COMPANION_S3_CAPTURE_SESSION_PRIVACY_REJECTED,
    COMPANION_S3_CAPTURE_SESSION_RESOURCE_BUSY,
    COMPANION_S3_CAPTURE_SESSION_BACKEND_START_FAILED,
    COMPANION_S3_CAPTURE_SESSION_BACKEND_STOP_FAILED,
    COMPANION_S3_CAPTURE_SESSION_INVALID_STATE
} companion_s3_capture_session_reason_t;

typedef bool (*companion_s3_capture_session_backend_start_fn)(void *context,
                                                              companion_s3_capture_t capture);
typedef bool (*companion_s3_capture_session_backend_stop_fn)(void *context,
                                                             companion_s3_capture_t capture);

typedef struct {
    void *context;
    companion_s3_capture_session_backend_start_fn start;
    companion_s3_capture_session_backend_stop_fn stop;
} companion_s3_capture_session_backend_t;

typedef struct {
    companion_s3_capture_session_state_t state;
    companion_s3_capture_session_kind_t kind;
} companion_s3_capture_session_adapter_t;

typedef struct {
    bool accepted;
    companion_s3_capture_session_reason_t reason;
} companion_s3_capture_session_result_t;

/**
 * Owner: one S3 service-coordinator task serializes the adapter and scheduler.
 * Input: the caller supplies a current privacy snapshot and callback table for
 * each operation. The adapter copies no context and retains no callback,
 * privacy, audio, image or frame data after return. Call context: task or host
 * test only, never ISR. It performs no I2S/DVP/GPIO/DMA, allocation, network
 * I/O or blocking. A callback must be bounded and must report failure if the
 * physical interface state is unknown.
 */
bool companion_s3_capture_session_adapter_init(companion_s3_capture_session_adapter_t *adapter,
                                               companion_s3_capture_session_kind_t kind);

companion_s3_capture_session_result_t
companion_s3_capture_session_start(companion_s3_capture_session_adapter_t *adapter,
                                   companion_s3_scheduler_state_t *scheduler,
                                   const companion_s3_privacy_context_t *privacy,
                                   const companion_s3_capture_session_backend_t *backend);

companion_s3_capture_session_result_t
companion_s3_capture_session_stop(companion_s3_capture_session_adapter_t *adapter,
                                  companion_s3_scheduler_state_t *scheduler,
                                  const companion_s3_capture_session_backend_t *backend);

#endif
