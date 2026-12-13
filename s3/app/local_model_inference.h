#ifndef COMPANION_S3_LOCAL_MODEL_INFERENCE_H
#define COMPANION_S3_LOCAL_MODEL_INFERENCE_H

#include "local_model_provider.h"
#include "local_model_runtime.h"
#include "resource_scheduler.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_LOCAL_MODEL_INFERENCE_MAX_PROMPT_BYTES (512U)

typedef bool (*companion_s3_local_model_execute_fn)(
    void *context, const char *prompt, size_t prompt_bytes, companion_s3_model_output_t *output,
    uint32_t *peak_psram_bytes, uint32_t *peak_heap_bytes, uint32_t *latency_ms);

typedef struct {
    void *context;
    companion_s3_local_model_execute_fn execute;
} companion_s3_local_model_inference_config_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_INFERENCE_IDLE = 0,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_READY,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_ACTIVE,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_FAULT
} companion_s3_local_model_inference_state_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_INFERENCE_OK = 0,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_INVALID_INPUT,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_PROVIDER_UNAVAILABLE,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_INVALID_STATE,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_INPUT_REJECTED,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_EXECUTION_REJECTED,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_RESOURCE_REJECTED,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_OUTPUT_REJECTED
} companion_s3_local_model_inference_reason_t;

typedef struct {
    bool accepted;
    companion_s3_local_model_inference_reason_t reason;
    companion_s3_local_model_runtime_result_t runtime_result;
} companion_s3_local_model_inference_result_t;

typedef struct {
    companion_s3_local_model_inference_config_t config;
    companion_s3_local_model_inference_state_t state;
    companion_s3_local_model_inference_reason_t last_reason;
} companion_s3_local_model_inference_t;

/* Initializes a callback-only inference boundary. No model, tokenizer, storage,
 * allocation, or target assumption occurs here. Call only from a service task
 * or host test, never an ISR. */
bool companion_s3_local_model_inference_init(
    companion_s3_local_model_inference_t *inference,
    const companion_s3_local_model_inference_config_t *config);

/* Requires the existing provider activation evidence to be available before an
 * executor can be used. It does not reserve the high-load scheduler service. */
companion_s3_local_model_inference_result_t
companion_s3_local_model_inference_prepare(companion_s3_local_model_inference_t *inference,
                                           const companion_s3_local_model_provider_t *provider);

/* Runs one bounded UTF-8 prompt. The existing local-model runtime owns the
 * scheduler reservation, output validation, and resource accounting. A target
 * executor reports measured resource facts and never gains U5 authority. */
companion_s3_local_model_inference_result_t companion_s3_local_model_inference_run(
    companion_s3_local_model_inference_t *inference, companion_s3_local_model_runtime_t *runtime,
    companion_s3_scheduler_state_t *scheduler, companion_s3_local_model_provider_t *provider,
    const char *prompt, size_t prompt_bytes);

#endif
