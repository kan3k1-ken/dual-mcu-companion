#include "local_model_inference.h"

#include "local_model_utf8.h"

#include <stddef.h>
#include <string.h>

static companion_s3_local_model_inference_result_t
rejected(companion_s3_local_model_inference_reason_t reason,
         companion_s3_local_model_runtime_reason_t runtime_reason,
         companion_s3_model_reason_t provider_reason) {
    return (companion_s3_local_model_inference_result_t){
        .accepted = false,
        .reason = reason,
        .runtime_result =
            {
                .accepted = false,
                .reason = runtime_reason,
                .provider_result = {.accepted = false, .reason = provider_reason},
            },
    };
}

static companion_s3_local_model_inference_result_t accepted(void) {
    return (companion_s3_local_model_inference_result_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_OK,
        .runtime_result =
            {
                .accepted = true,
                .reason = COMPANION_S3_LOCAL_MODEL_RUNTIME_OK,
                .provider_result = {.accepted = true, .reason = COMPANION_S3_MODEL_REASON_OK},
            },
    };
}

static void record_failure(companion_s3_local_model_inference_t *inference,
                           companion_s3_local_model_inference_reason_t reason,
                           const companion_s3_local_model_runtime_t *runtime) {
    inference->last_reason = reason;
    if (runtime != NULL && runtime->state == COMPANION_S3_LOCAL_MODEL_RUNTIME_FAULT) {
        inference->state = COMPANION_S3_LOCAL_MODEL_INFERENCE_FAULT;
    } else {
        inference->state = COMPANION_S3_LOCAL_MODEL_INFERENCE_READY;
    }
}

bool companion_s3_local_model_inference_init(
    companion_s3_local_model_inference_t *inference,
    const companion_s3_local_model_inference_config_t *config) {
    if (inference == NULL || config == NULL || config->execute == NULL) {
        return false;
    }
    (void)memset(inference, 0, sizeof(*inference));
    inference->config = *config;
    inference->state = COMPANION_S3_LOCAL_MODEL_INFERENCE_IDLE;
    inference->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_OK;
    return true;
}

companion_s3_local_model_inference_result_t
companion_s3_local_model_inference_prepare(companion_s3_local_model_inference_t *inference,
                                           const companion_s3_local_model_provider_t *provider) {
    if (inference == NULL || provider == NULL) {
        return rejected(COMPANION_S3_LOCAL_MODEL_INFERENCE_INVALID_INPUT,
                        COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (inference->state != COMPANION_S3_LOCAL_MODEL_INFERENCE_IDLE &&
        inference->state != COMPANION_S3_LOCAL_MODEL_INFERENCE_READY) {
        return rejected(COMPANION_S3_LOCAL_MODEL_INFERENCE_INVALID_STATE,
                        COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_STATE,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (provider->availability != COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE) {
        inference->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_PROVIDER_UNAVAILABLE;
        return rejected(COMPANION_S3_LOCAL_MODEL_INFERENCE_PROVIDER_UNAVAILABLE,
                        COMPANION_S3_LOCAL_MODEL_RUNTIME_PROVIDER_UNAVAILABLE,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    inference->state = COMPANION_S3_LOCAL_MODEL_INFERENCE_READY;
    inference->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_OK;
    return accepted();
}

companion_s3_local_model_inference_result_t companion_s3_local_model_inference_run(
    companion_s3_local_model_inference_t *inference, companion_s3_local_model_runtime_t *runtime,
    companion_s3_scheduler_state_t *scheduler, companion_s3_local_model_provider_t *provider,
    const char *prompt, size_t prompt_bytes) {
    companion_s3_local_model_runtime_result_t runtime_result;
    companion_s3_model_output_t output;
    uint32_t peak_psram_bytes = 0U;
    uint32_t peak_heap_bytes = 0U;
    uint32_t latency_ms = 0U;

    if (inference == NULL || runtime == NULL || scheduler == NULL || provider == NULL) {
        return rejected(COMPANION_S3_LOCAL_MODEL_INFERENCE_INVALID_INPUT,
                        COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (inference->state != COMPANION_S3_LOCAL_MODEL_INFERENCE_READY &&
        inference->state != COMPANION_S3_LOCAL_MODEL_INFERENCE_ACTIVE) {
        return rejected(COMPANION_S3_LOCAL_MODEL_INFERENCE_INVALID_STATE,
                        COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_STATE,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (!companion_s3_local_model_utf8_validate(prompt, prompt_bytes)) {
        inference->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_INPUT_REJECTED;
        return rejected(COMPANION_S3_LOCAL_MODEL_INFERENCE_INPUT_REJECTED,
                        COMPANION_S3_LOCAL_MODEL_RUNTIME_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (inference->state == COMPANION_S3_LOCAL_MODEL_INFERENCE_READY) {
        runtime_result = companion_s3_local_model_runtime_start(runtime, scheduler, provider);
        if (!runtime_result.accepted) {
            record_failure(inference, COMPANION_S3_LOCAL_MODEL_INFERENCE_PROVIDER_UNAVAILABLE,
                           runtime);
            return (companion_s3_local_model_inference_result_t){
                .accepted = false,
                .reason = inference->last_reason,
                .runtime_result = runtime_result,
            };
        }
        inference->state = COMPANION_S3_LOCAL_MODEL_INFERENCE_ACTIVE;
    }

    (void)memset(&output, 0, sizeof(output));
    if (!inference->config.execute(inference->config.context, prompt, prompt_bytes, &output,
                                   &peak_psram_bytes, &peak_heap_bytes, &latency_ms)) {
        output.kind = COMPANION_S3_MODEL_OUTPUT_ERROR;
        runtime_result =
            companion_s3_local_model_runtime_submit_output(runtime, scheduler, provider, &output);
        record_failure(inference, COMPANION_S3_LOCAL_MODEL_INFERENCE_EXECUTION_REJECTED, runtime);
        return (companion_s3_local_model_inference_result_t){
            .accepted = false,
            .reason = inference->last_reason,
            .runtime_result = runtime_result,
        };
    }
    runtime_result = companion_s3_local_model_runtime_record_measurement(
        runtime, scheduler, provider, peak_psram_bytes, peak_heap_bytes, latency_ms);
    if (!runtime_result.accepted) {
        record_failure(inference, COMPANION_S3_LOCAL_MODEL_INFERENCE_RESOURCE_REJECTED, runtime);
        return (companion_s3_local_model_inference_result_t){
            .accepted = false,
            .reason = inference->last_reason,
            .runtime_result = runtime_result,
        };
    }
    runtime_result =
        companion_s3_local_model_runtime_submit_output(runtime, scheduler, provider, &output);
    if (!runtime_result.accepted) {
        /* The provider owns terminal output validation and may have completed
         * both releases before the runtime observes the rejection. Normalize
         * that successful release at this adapter boundary so the next call
         * can retry without a phantom runtime fault. */
        if (runtime_result.reason == COMPANION_S3_LOCAL_MODEL_RUNTIME_OUTPUT_REJECTED &&
            !provider->reservation_active &&
            scheduler->active_service == COMPANION_S3_SERVICE_NONE) {
            runtime->state = COMPANION_S3_LOCAL_MODEL_RUNTIME_IDLE;
        }
        record_failure(inference, COMPANION_S3_LOCAL_MODEL_INFERENCE_OUTPUT_REJECTED, runtime);
        return (companion_s3_local_model_inference_result_t){
            .accepted = false,
            .reason = inference->last_reason,
            .runtime_result = runtime_result,
        };
    }
    inference->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_OK;
    return accepted();
}
