#ifndef COMPANION_S3_LOCAL_MODEL_RUNTIME_H
#define COMPANION_S3_LOCAL_MODEL_RUNTIME_H

#include "local_model_provider.h"
#include "resource_scheduler.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE = 0,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_ACTIVE,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT
} companion_s3_local_model_runtime_state_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_RUNTIME_OK = 0,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_RESOURCE_BUSY,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_PROVIDER_UNAVAILABLE,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_STATE,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_OUTPUT_REJECTED,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_RESOURCE_VIOLATION,
    COMPANION_S3_LOCAL_MODEL_RUNTIME_RELEASE_FAILED
} companion_s3_local_model_runtime_reason_t;

typedef struct {
    bool accepted;
    companion_s3_local_model_runtime_reason_t reason;
    companion_s3_model_result_t provider_result;
} companion_s3_local_model_runtime_result_t;

typedef struct {
    companion_s3_local_model_runtime_state_t state;
    uint32_t inference_count;
    uint32_t last_latency_ms;
} companion_s3_local_model_runtime_t;

/* Owner: one S3 service task. Calls are synchronous, non-blocking and perform
 * no I/O or allocation; callers serialize access and never call from an ISR. */
bool companion_s3_local_model_runtime_init(companion_s3_local_model_runtime_t *runtime);

/* Claims the LOCAL_MODEL scheduler service and binds provider release to the
 * same scheduler instance. The provider must already be activation-available. */
companion_s3_local_model_runtime_result_t
companion_s3_local_model_runtime_start(companion_s3_local_model_runtime_t *runtime,
                                       companion_s3_scheduler_state_t *scheduler,
                                       companion_s3_local_model_provider_t *provider);

/* Validates one bounded provider result. Invalid output faults the runtime;
 * explicit provider errors return to idle after releasing both reservations. */
companion_s3_local_model_runtime_result_t companion_s3_local_model_runtime_submit_output(
    companion_s3_local_model_runtime_t *runtime, companion_s3_scheduler_state_t *scheduler,
    companion_s3_local_model_provider_t *provider, const companion_s3_model_output_t *output);

/* Records measured inference resources and releases ownership on a violation. */
companion_s3_local_model_runtime_result_t companion_s3_local_model_runtime_record_measurement(
    companion_s3_local_model_runtime_t *runtime, companion_s3_scheduler_state_t *scheduler,
    companion_s3_local_model_provider_t *provider, uint32_t peak_psram_bytes,
    uint32_t peak_heap_bytes, uint32_t latency_ms);

/* Releases the provider and scheduler reservation. This is also the
 * reconciliation path for a FAULT runtime that still owns both reservations;
 * a failed release leaves ownership intact for a later retry. */
bool companion_s3_local_model_runtime_stop(companion_s3_local_model_runtime_t *runtime,
                                           companion_s3_scheduler_state_t *scheduler,
                                           companion_s3_local_model_provider_t *provider);

#endif
