#include "local_model_runtime.h"

#include <stddef.h>
#include <string.h>

static companion_s3_local_model_runtime_result_t
rejected(companion_s3_local_model_runtime_reason_t reason,
         companion_s3_model_reason_t provider_reason) {
    return (companion_s3_local_model_runtime_result_t){
        .accepted = false,
        .reason = reason,
        .provider_result = {.accepted = false, .reason = provider_reason},
    };
}

static companion_s3_local_model_runtime_result_t accepted(void) {
    return (companion_s3_local_model_runtime_result_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_MODEL_RUNTIME_OK,
        .provider_result = {.accepted = true, .reason = COMPANION_S3_MODEL_REASON_OK},
    };
}

static bool release_scheduler(void *context) {
    return companion_s3_scheduler_release((companion_s3_scheduler_state_t *)context);
}

static bool owns_scheduler(const companion_s3_scheduler_state_t *scheduler) {
    return scheduler != NULL && scheduler->mode == COMPANION_S3_MODE_LOCAL_MODEL &&
           scheduler->active_service == COMPANION_S3_SERVICE_LOCAL_MODEL_INFERENCE;
}

static bool reservations_pending(const companion_s3_scheduler_state_t *scheduler,
                                 const companion_s3_local_model_provider_t *provider) {
    return (provider != NULL && provider->reservation_active) || owns_scheduler(scheduler);
}

static bool release_reservations(companion_s3_scheduler_state_t *scheduler,
                                 companion_s3_local_model_provider_t *provider) {
    bool released;

    if (scheduler == NULL || provider == NULL || !owns_scheduler(scheduler)) {
        return false;
    }
    released = companion_s3_scheduler_release(scheduler);
    if (released) {
        companion_s3_local_model_provider_set_reservation_active(provider, false);
    }
    return released;
}

bool companion_s3_local_model_runtime_init(companion_s3_local_model_runtime_t *runtime) {
    if (runtime == NULL) {
        return false;
    }
    (void)memset(runtime, 0, sizeof(*runtime));
    runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE;
    return true;
}

companion_s3_local_model_runtime_result_t
companion_s3_local_model_runtime_start(companion_s3_local_model_runtime_t *runtime,
                                       companion_s3_scheduler_state_t *scheduler,
                                       companion_s3_local_model_provider_t *provider) {
    companion_s3_scheduler_result_t scheduler_result;

    if (runtime == NULL || scheduler == NULL || provider == NULL) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (runtime->state != COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_STATE,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (provider->availability != COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_PROVIDER_UNAVAILABLE,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    if (provider->reservation_active) {
        /* A provider reservation is ownership evidence. Starting another
         * runtime instance would make release responsibility ambiguous. */
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_RESOURCE_BUSY,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    scheduler_result = companion_s3_scheduler_select(scheduler, COMPANION_S3_MODE_LOCAL_MODEL,
                                                     COMPANION_S3_SERVICE_LOCAL_MODEL_INFERENCE);
    if (!scheduler_result.accepted) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_RESOURCE_BUSY,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    companion_s3_local_model_provider_bind_reservation_release(provider, release_scheduler,
                                                               scheduler);
    companion_s3_local_model_provider_set_reservation_active(provider, true);
    runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_ACTIVE;
    return accepted();
}

/* cppcheck-suppress constParameterPointer */
companion_s3_local_model_runtime_result_t
companion_s3_local_model_runtime_submit_output(companion_s3_local_model_runtime_t *runtime,
                                               /* cppcheck-suppress constParameterPointer */
                                               companion_s3_scheduler_state_t *scheduler,
                                               companion_s3_local_model_provider_t *provider,
                                               const companion_s3_model_output_t *output) {
    companion_s3_model_result_t provider_result;

    if (runtime == NULL || scheduler == NULL || provider == NULL) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (runtime->state != COMPANION_S3_LOCAL_MODEL_RUNTIME_ACTIVE || !owns_scheduler(scheduler) ||
        !provider->reservation_active) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_STATE,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    if (output == NULL) {
        provider_result = companion_s3_local_model_provider_validate_output(provider, NULL);
        if (reservations_pending(scheduler, provider)) {
            runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT;
            return (companion_s3_local_model_runtime_result_t){
                .accepted = false,
                .reason = COMPANION_S3_LOCAL_MODEL_RUNTIME_RELEASE_FAILED,
                .provider_result = provider_result,
            };
        }
        runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT;
        return (companion_s3_local_model_runtime_result_t){
            .accepted = false,
            .reason = COMPANION_S3_LOCAL_MODEL_RUNTIME_OUTPUT_REJECTED,
            .provider_result = provider_result,
        };
    }
    provider_result = companion_s3_local_model_provider_validate_output(provider, output);
    if (output->kind == COMPANION_S3_MODEL_OUTPUT_ERROR) {
        const bool release_pending = reservations_pending(scheduler, provider);
        if (release_pending) {
            runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT;
        } else {
            runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE;
        }
        return (companion_s3_local_model_runtime_result_t){
            .accepted = false,
            .reason = release_pending ? COMPANION_S3_LOCAL_MODEL_RUNTIME_RELEASE_FAILED
                                      : COMPANION_S3_LOCAL_MODEL_RUNTIME_OUTPUT_REJECTED,
            .provider_result = provider_result,
        };
    }
    if (!provider_result.accepted) {
        const bool release_pending = reservations_pending(scheduler, provider);
        if (provider->reservation_active || !owns_scheduler(scheduler)) {
            runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT;
        } else {
            runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE;
        }
        return (companion_s3_local_model_runtime_result_t){
            .accepted = false,
            .reason = release_pending ? COMPANION_S3_LOCAL_MODEL_RUNTIME_RELEASE_FAILED
                                      : COMPANION_S3_LOCAL_MODEL_RUNTIME_OUTPUT_REJECTED,
            .provider_result = provider_result,
        };
    }
    if (runtime->inference_count < UINT32_MAX) {
        ++runtime->inference_count;
    }
    return (companion_s3_local_model_runtime_result_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_MODEL_RUNTIME_OK,
        .provider_result = provider_result,
    };
}

/* cppcheck-suppress constParameterPointer */
companion_s3_local_model_runtime_result_t companion_s3_local_model_runtime_record_measurement(
    companion_s3_local_model_runtime_t *runtime,
    /* cppcheck-suppress constParameterPointer */
    companion_s3_scheduler_state_t *scheduler, companion_s3_local_model_provider_t *provider,
    uint32_t peak_psram_bytes, uint32_t peak_heap_bytes, uint32_t latency_ms) {
    companion_s3_model_result_t provider_result;

    if (runtime == NULL || scheduler == NULL || provider == NULL || latency_ms == 0U) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (runtime->state != COMPANION_S3_LOCAL_MODEL_RUNTIME_ACTIVE || !owns_scheduler(scheduler) ||
        !provider->reservation_active) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_STATE,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    provider_result = companion_s3_local_model_provider_record_measurement(
        provider, peak_psram_bytes, peak_heap_bytes, latency_ms);
    runtime->last_latency_ms = latency_ms;
    if (!provider_result.accepted) {
        const bool release_pending = reservations_pending(scheduler, provider);
        runtime->state = release_pending ? COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT
                                         : COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE;
        return (companion_s3_local_model_runtime_result_t){
            .accepted = false,
            .reason = release_pending
                          ? COMPANION_S3_LOCAL_MODEL_RUNTIME_RELEASE_FAILED
                          : (provider_result.reason == COMPANION_S3_MODEL_REASON_BUDGET_EXCEEDED
                                 ? COMPANION_S3_LOCAL_MODEL_RUNTIME_RESOURCE_VIOLATION
                                 : COMPANION_S3_LOCAL_MODEL_RUNTIME_PROVIDER_UNAVAILABLE),
            .provider_result = provider_result,
        };
    }
    return (companion_s3_local_model_runtime_result_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_MODEL_RUNTIME_OK,
        .provider_result = provider_result,
    };
}

bool companion_s3_local_model_runtime_stop(companion_s3_local_model_runtime_t *runtime,
                                           companion_s3_scheduler_state_t *scheduler,
                                           companion_s3_local_model_provider_t *provider) {
    if (runtime == NULL) {
        return false;
    }
    if (runtime->state != COMPANION_S3_LOCAL_MODEL_RUNTIME_ACTIVE &&
        runtime->state != COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT) {
        return false;
    }
    if (scheduler == NULL || provider == NULL || !provider->reservation_active) {
        runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT;
        return false;
    }
    if (!release_reservations(scheduler, provider)) {
        runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT;
        return false;
    }
    runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE;
    return true;
}
