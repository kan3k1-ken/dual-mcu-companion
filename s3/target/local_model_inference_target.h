#ifndef COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_H
#define COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_H

#include "local_model_inference.h"

#include "bpe_tokenizer.h"
#include "llm.h"
#include "local_model_greedy_decode.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Asset bytes reach this interface only after the storage target backend has
 * independently checked their identity, hashes, sizes and activation evidence.
 * This target does not mount media, calculate hashes, allocate memory, or make
 * a peripheral claim. */
typedef bool (*companion_s3_local_model_read_inference_assets_fn)(void *context,
                                                                  const uint8_t **model_image,
                                                                  size_t *model_image_bytes,
                                                                  const uint8_t **tokenizer_asset,
                                                                  size_t *tokenizer_asset_bytes);

/* Optional target optimization hook. When absent, the portable greedy decoder
 * is used, so model execution never depends on a verification-only callback. */
typedef bool (*companion_s3_local_model_execute_tokens_fn)(
    void *context, Model *model, const uint16_t *tokens, size_t token_count,
    companion_s3_model_output_t *output, uint32_t *peak_psram_bytes, uint32_t *peak_heap_bytes,
    uint32_t *latency_ms);

typedef struct {
    void *context;
    companion_s3_local_model_read_inference_assets_fn read_assets;
    companion_s3_local_model_execute_tokens_fn execute_tokens;
    /* Set only by a reviewed target adapter after provider activation binds the
     * exact model and tokenizer byte facts. It is an assertion boundary, never
     * a replacement for provider activation evidence. */
    bool assets_preverified;
} companion_s3_local_model_inference_target_config_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_OK = 0,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_INVALID_INPUT,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_UNBOUND,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_ASSET_REJECTED,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_TOKEN_REJECTED,
    COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_EXECUTION_REJECTED
} companion_s3_local_model_inference_target_reason_t;

typedef struct {
    companion_s3_local_model_inference_target_config_t config;
    Model model;
    BpeTokenizer tokenizer;
    char output_text[COMPANION_S3_MODEL_MAX_OUTPUT_BYTES + 1U];
    size_t output_text_bytes;
    bool initialized;
    bool prepared;
    companion_s3_local_model_inference_target_reason_t last_reason;
} companion_s3_local_model_inference_target_t;

/* The pinned PLE loader accepts only a base pointer and has no length
 * parameter.  Validate the complete tensor layout against the resident byte
 * span before calling it so a truncated or malformed artifact cannot make the
 * loader walk past the verified allocation. */
bool companion_s3_local_model_image_layout_fits(const uint8_t *model_image,
                                                size_t model_image_bytes);

bool companion_s3_local_model_inference_target_init(
    companion_s3_local_model_inference_target_t *target,
    const companion_s3_local_model_inference_target_config_t *config);

/* Binds the PLE and BTK1 in-memory assets and initializes the generic app
 * boundary. A missing asset reader or invalid asset leaves it unprepared;
 * execute_tokens may be omitted to use the built-in decoder. */
bool companion_s3_local_model_inference_target_prepare(
    companion_s3_local_model_inference_target_t *target,
    companion_s3_local_model_inference_t *inference,
    const companion_s3_local_model_provider_t *provider);

#endif
