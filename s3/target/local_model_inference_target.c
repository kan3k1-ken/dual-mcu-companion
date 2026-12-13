#include "local_model_inference_target.h"

#include "local_model_utf8.h"

#include <limits.h>
#include <string.h>

static bool checked_add_size(size_t left, size_t right, size_t *result) {
    if (result == NULL || right > SIZE_MAX - left) {
        return false;
    }
    *result = left + right;
    return true;
}

static bool checked_mul_size(size_t left, size_t right, size_t *result) {
    if (result == NULL || (left != 0U && right > SIZE_MAX / left)) {
        return false;
    }
    *result = left * right;
    return true;
}

static bool reserve_image_bytes(const uint8_t **cursor, const uint8_t *end, size_t bytes) {
    if (cursor == NULL || *cursor == NULL || end == NULL || *cursor > end ||
        bytes > (size_t)(end - *cursor)) {
        return false;
    }
    *cursor += bytes;
    return true;
}

static bool reserve_float_tensor(const uint8_t **cursor, const uint8_t *end, size_t count) {
    size_t bytes;

    return checked_mul_size(count, sizeof(float), &bytes) &&
           reserve_image_bytes(cursor, end, bytes);
}

static bool reserve_quant_tensor(const uint8_t **cursor, const uint8_t *end, size_t rows,
                                 size_t cols) {
    const uint8_t *prefix;
    int32_t group;
    size_t row_bytes;
    size_t groups;
    size_t code_bytes;
    size_t scale_count;
    size_t scale_bytes;
    size_t bytes;

    if (cursor == NULL || *cursor == NULL || end == NULL || rows == 0U || cols == 0U ||
        *cursor > end || sizeof(int32_t) > (size_t)(end - *cursor)) {
        return false;
    }
    prefix = *cursor;
    (void)memcpy(&group, prefix, sizeof(group));
    if (group <= 0 || (size_t)group > cols) {
        return false;
    }
    groups = (cols + (size_t)group - 1U) / (size_t)group;
    row_bytes = (cols + 1U) / 2U;
    if (!checked_mul_size(rows, row_bytes, &code_bytes) ||
        !checked_mul_size(rows, groups, &scale_count) ||
        !checked_mul_size(scale_count, sizeof(uint16_t), &scale_bytes) ||
        !checked_add_size(sizeof(int32_t), code_bytes, &bytes) ||
        !checked_add_size(bytes, scale_bytes, &bytes)) {
        return false;
    }
    return reserve_image_bytes(cursor, end, bytes);
}

static bool model_dimensions_valid(uint32_t flags, const uint32_t vocab_info[2],
                                   const int32_t values[7]) {
    const int32_t dim = values[0];
    const int32_t layers = values[1];
    const int32_t heads = values[2];
    const int32_t ffn = values[3];
    const int32_t ple = values[4];
    const int32_t sequence = values[5];
    const int32_t group = values[6];

    if (vocab_info == NULL || values == NULL || vocab_info[0] == 0U || vocab_info[1] == 0U ||
        vocab_info[0] > (uint32_t)INT_MAX || vocab_info[1] > (uint32_t)INT_MAX || dim <= 0 ||
        layers <= 0 || layers > LLM_MAX_LAYERS || heads <= 0 || ffn <= 0 || ple <= 0 ||
        sequence <= 0 || group <= 0 || dim % heads != 0 || (dim / heads) % 2 != 0 ||
        (flags & ~(uint32_t)LLM_FLAGS_KNOWN) != 0U) {
        return false;
    }
#ifdef LLM_INT8_ACT
    if (dim > LLM_Q8_MAX_INPUT || ffn > LLM_Q8_MAX_INPUT || ple > LLM_Q8_MAX_INPUT) {
        return false;
    }
#endif
    return true;
}

bool companion_s3_local_model_image_layout_fits(const uint8_t *model_image,
                                                size_t model_image_bytes) {
    uint32_t header[4];
    uint32_t vocab_info[2];
    int32_t values[7];
    uint32_t flags;
    size_t index;
    int32_t vocab;
    int32_t output_vocab;
    int32_t dim;
    int32_t layers;
    int32_t ffn;
    int32_t ple;
    const uint8_t *cursor;
    const uint8_t *end;

    if (model_image == NULL || model_image_bytes < LLM_HEADER_BYTES) {
        return false;
    }
    (void)memcpy(header, model_image, sizeof(header));
    if (header[0] != LLM_MAGIC || header[1] == 0U || header[1] > LLM_FORMAT_VERSION ||
        header[2] < LLM_HEADER_BYTES || header[2] > LLM_HEADER_MAX ||
        (size_t)header[2] > model_image_bytes) {
        return false;
    }
    (void)memcpy(vocab_info, model_image + 16U, sizeof(vocab_info));
    (void)memcpy(values, model_image + 24U, sizeof(values));
    flags = header[3];
    if ((header[3] & ~(uint32_t)LLM_FLAGS_KNOWN) != 0U ||
        !model_dimensions_valid(flags, vocab_info, values)) {
        return false;
    }
    vocab = (int32_t)vocab_info[0];
    output_vocab = (int32_t)vocab_info[1];
    dim = values[0];
    layers = values[1];
    ffn = values[3];
    ple = values[4];
    if ((flags & LLM_FLAG_TIED_HEAD) != 0U && output_vocab > vocab) {
        return false;
    }
    if ((size_t)layers > SIZE_MAX / (size_t)ple || (size_t)layers * (size_t)ple > (size_t)INT_MAX ||
        (size_t)3U > SIZE_MAX / (size_t)dim || (size_t)3U * (size_t)dim > (size_t)INT_MAX) {
        return false;
    }

    cursor = model_image + header[2];
    end = model_image + model_image_bytes;
    if (!reserve_quant_tensor(&cursor, end, (size_t)vocab, (size_t)dim) ||
        !reserve_quant_tensor(&cursor, end, (size_t)layers * (size_t)ple, (size_t)dim) ||
        !reserve_float_tensor(&cursor, end, (size_t)ple) ||
        !reserve_quant_tensor(&cursor, end, (size_t)vocab, (size_t)layers * (size_t)ple)) {
        return false;
    }
    for (index = 0U; index < (size_t)layers; ++index) {
        if (!reserve_float_tensor(&cursor, end, (size_t)dim) ||
            !reserve_quant_tensor(&cursor, end, (size_t)3U * (size_t)dim, (size_t)dim) ||
            !reserve_quant_tensor(&cursor, end, (size_t)dim, (size_t)dim) ||
            !reserve_float_tensor(&cursor, end, (size_t)dim) ||
            !reserve_quant_tensor(&cursor, end, (size_t)ffn, (size_t)dim) ||
            !reserve_quant_tensor(&cursor, end, (size_t)ffn, (size_t)dim) ||
            !reserve_quant_tensor(&cursor, end, (size_t)dim, (size_t)ffn) ||
            !reserve_quant_tensor(&cursor, end, (size_t)ple, (size_t)dim) ||
            !reserve_quant_tensor(&cursor, end, (size_t)dim, (size_t)ple) ||
            !reserve_float_tensor(&cursor, end, (size_t)dim)) {
            return false;
        }
    }
    if (!reserve_float_tensor(&cursor, end, (size_t)dim) ||
        ((flags & LLM_FLAG_TIED_HEAD) == 0U &&
         !reserve_quant_tensor(&cursor, end, (size_t)output_vocab, (size_t)dim))) {
        return false;
    }
    return cursor <= end;
}

static bool dispatch_tokens(void *context, const char *prompt, size_t prompt_bytes,
                            companion_s3_model_output_t *output, uint32_t *peak_psram_bytes,
                            uint32_t *peak_heap_bytes, uint32_t *latency_ms) {
    companion_s3_local_model_inference_target_t *target = context;
    char text[COMPANION_S3_LOCAL_MODEL_INFERENCE_MAX_PROMPT_BYTES + 1U];
    uint16_t tokens[COMPANION_S3_LOCAL_MODEL_INFERENCE_MAX_PROMPT_BYTES];
    int token_count;

    if (target == NULL || !target->prepared || prompt == NULL ||
        prompt_bytes > COMPANION_S3_LOCAL_MODEL_INFERENCE_MAX_PROMPT_BYTES || output == NULL ||
        peak_psram_bytes == NULL || peak_heap_bytes == NULL || latency_ms == NULL) {
        if (target != NULL) {
            target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_INVALID_INPUT;
        }
        return false;
    }
    (void)memcpy(text, prompt, prompt_bytes);
    text[prompt_bytes] = '\0';
    token_count =
        companion_s3_local_model_utf8_encode(&target->tokenizer, text, prompt_bytes, tokens,
                                             COMPANION_S3_LOCAL_MODEL_INFERENCE_MAX_PROMPT_BYTES);
    if (token_count <= 0) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_TOKEN_REJECTED;
        return false;
    }
    bool executed;
    if (target->config.execute_tokens != NULL) {
        executed = target->config.execute_tokens(target->config.context, &target->model, tokens,
                                                 (size_t)token_count, output, peak_psram_bytes,
                                                 peak_heap_bytes, latency_ms);
    } else {
        size_t output_bytes = 0U;
        uint32_t generated_tokens = 0U;
        executed = companion_s3_local_model_greedy_decode(
            &target->model, tokens, (size_t)token_count, 32U, 0U, target->output_text,
            sizeof(target->output_text), &output_bytes, &generated_tokens, peak_heap_bytes);
        target->output_text_bytes = output_bytes;
        if (executed) {
            output->kind = COMPANION_S3_MODEL_OUTPUT_TEXT;
            output->text_bytes = (uint32_t)output_bytes;
            output->utf8_valid = true;
            (void)memcpy(output->text, target->output_text, output_bytes + 1U);
        }
        (void)generated_tokens;
        *peak_psram_bytes = 0U;
        *latency_ms = 1U;
    }
    if (!executed) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_EXECUTION_REJECTED;
        return false;
    }
    target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_OK;
    return true;
}

bool companion_s3_local_model_inference_target_init(
    companion_s3_local_model_inference_target_t *target,
    const companion_s3_local_model_inference_target_config_t *config) {
    if (target == NULL) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    if (config != NULL) {
        target->config = *config;
    }
    target->initialized = true;
    target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_OK;
    return true;
}

bool companion_s3_local_model_inference_target_prepare(
    companion_s3_local_model_inference_target_t *target,
    companion_s3_local_model_inference_t *inference,
    const companion_s3_local_model_provider_t *provider) {
    const uint8_t *model_image = NULL;
    const uint8_t *tokenizer_asset = NULL;
    size_t model_image_bytes = 0U;
    size_t tokenizer_asset_bytes = 0U;
    companion_s3_local_model_inference_config_t config;

    if (target == NULL || inference == NULL || provider == NULL || !target->initialized) {
        return false;
    }
    target->prepared = false;
    if (provider->availability != COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE ||
        provider->manifest.load_strategy != COMPANION_S3_MODEL_LOAD_RESIDENT ||
        strcmp(provider->manifest.format, "ple-int4-btk1-v2") != 0) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_UNBOUND;
        return false;
    }
    if (target->config.read_assets == NULL || !target->config.assets_preverified) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_UNBOUND;
        return false;
    }
    if (!target->config.read_assets(target->config.context, &model_image, &model_image_bytes,
                                    &tokenizer_asset, &tokenizer_asset_bytes) ||
        model_image == NULL || model_image_bytes < LLM_HEADER_BYTES || tokenizer_asset == NULL ||
        !companion_s3_local_model_image_layout_fits(model_image, model_image_bytes)) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_ASSET_REJECTED;
        return false;
    }
    /* llm_load binds in-place tensors and intentionally has no size parameter.
     * It is reached only after the adapter above presents preverified immutable
     * bytes whose size/hash were bound to the activated provider manifest. */
    if (llm_load(model_image, &target->model) != 0 ||
        target->model.image_bytes > model_image_bytes ||
        bpe_tokenizer_load(tokenizer_asset, tokenizer_asset_bytes, &target->tokenizer) != 0) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_ASSET_REJECTED;
        return false;
    }
    config = (companion_s3_local_model_inference_config_t){
        .context = target,
        .execute = dispatch_tokens,
    };
    if (!companion_s3_local_model_inference_init(inference, &config) ||
        !companion_s3_local_model_inference_prepare(inference, provider).accepted) {
        target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_INVALID_INPUT;
        return false;
    }
    target->prepared = true;
    target->last_reason = COMPANION_S3_LOCAL_MODEL_INFERENCE_TARGET_OK;
    return true;
}
