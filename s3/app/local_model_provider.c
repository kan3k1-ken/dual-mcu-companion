#include "local_model_provider.h"

#include <string.h>

static companion_s3_model_result_t rejected(companion_s3_model_reason_t reason) {
    return (companion_s3_model_result_t){.accepted = false, .reason = reason};
}

static companion_s3_model_result_t accepted(void) {
    return (companion_s3_model_result_t){.accepted = true, .reason = COMPANION_S3_MODEL_REASON_OK};
}

static void release_active_reservation(companion_s3_local_model_provider_t *provider) {
    if (provider != NULL && provider->reservation_active) {
        provider->reservation_release_attempted = true;
        provider->reservation_released = provider->release_reservation != NULL &&
                                         provider->release_reservation(provider->release_context);
        if (provider->reservation_released) {
            provider->reservation_active = false;
        }
    }
}

static bool bounded_string(const char *value, size_t capacity, bool require_nonempty) {
    size_t index;

    if (value == NULL || capacity == 0U) {
        return false;
    }
    for (index = 0U; index < capacity; ++index) {
        const unsigned char byte = (unsigned char)value[index];
        if (byte == 0U) {
            return !require_nonempty || index != 0U;
        }
        if (byte < 0x20U || byte == 0x7FU) {
            return false;
        }
    }
    return false;
}

static bool hash_present(const uint8_t hash[COMPANION_S3_MODEL_SHA256_BYTES]) {
    size_t index;

    if (hash == NULL) {
        return false;
    }
    for (index = 0U; index < COMPANION_S3_MODEL_SHA256_BYTES; ++index) {
        if (hash[index] != 0U) {
            return true;
        }
    }
    return false;
}

static bool valid_model_id(const char *model_id) {
    size_t index;

    if (!bounded_string(model_id, COMPANION_S3_MODEL_ID_MAX_BYTES + 1U, true)) {
        return false;
    }
    if (!((model_id[0] >= 'a' && model_id[0] <= 'z') ||
          (model_id[0] >= 'A' && model_id[0] <= 'Z') ||
          (model_id[0] >= '0' && model_id[0] <= '9'))) {
        return false;
    }
    for (index = 0U; model_id[index] != '\0'; ++index) {
        const char byte = model_id[index];
        if (!((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
              (byte >= '0' && byte <= '9') || byte == '.' || byte == '_' || byte == '-')) {
            return false;
        }
    }
    return true;
}

static bool valid_revision(const char *revision) {
    size_t index;
    size_t length;

    if (!bounded_string(revision, COMPANION_S3_MODEL_SOURCE_COMMIT_MAX_BYTES + 1U, true)) {
        return false;
    }
    length = strlen(revision);
    if (length < 7U || length > COMPANION_S3_MODEL_SOURCE_COMMIT_MAX_BYTES) {
        return false;
    }
    for (index = 0U; index < length; ++index) {
        const char byte = revision[index];
        if (!((byte >= 'a' && byte <= 'f') || (byte >= '0' && byte <= '9'))) {
            return false;
        }
    }
    return true;
}

static bool valid_path(const char *path, const char *prefix) {
    size_t index;
    size_t component_start = 0U;
    size_t path_length;
    size_t prefix_length;

    if (!bounded_string(path, COMPANION_S3_MODEL_PATH_MAX_BYTES + 1U, true) || (path[0] != '/')) {
        return false;
    }
    path_length = strlen(path);
    if (path_length == 0U || path[path_length - 1U] == '/') {
        return false;
    }
    for (index = 0U; index < path_length; ++index) {
        const char byte = path[index];
        if (!((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
              (byte >= '0' && byte <= '9') || byte == '/' || byte == '.' || byte == '_' ||
              byte == '-')) {
            return false;
        }
        if ((path[index] == '\\') ||
            ((index > 0U) && (path[index - 1U] == '/') && (path[index] == '/')) ||
            ((index > 0U) && (path[index - 1U] == '.') && (path[index] == '.'))) {
            return false;
        }
    }
    for (index = 0U; index <= path_length; ++index) {
        if ((index == path_length) || (path[index] == '/')) {
            const size_t component_end = index;
            if ((component_end - component_start) == 1U && path[component_start] == '.') {
                return false;
            }
            component_start = index + 1U;
        }
    }
    prefix_length = strlen(prefix);
    return (strncmp(path, prefix, prefix_length) == 0) && (path_length > prefix_length);
}

static bool valid_language(const char *language) {
    return bounded_string(language, COMPANION_S3_MODEL_LANGUAGE_MAX_BYTES + 1U, true) &&
           (strcmp(language, "zh-CN") == 0 || strcmp(language, "en-US") == 0 ||
            strcmp(language, "en") == 0 || strcmp(language, "zh") == 0);
}

static bool valid_semver(const char *version) {
    size_t index = 0U;
    unsigned int components = 0U;
    bool have_digit = false;

    if (!bounded_string(version, COMPANION_S3_MODEL_VERSION_MAX_BYTES + 1U, true)) {
        return false;
    }
    while (version[index] != '\0') {
        const unsigned char byte = (unsigned char)version[index];
        if (byte >= (unsigned char)'0' && byte <= (unsigned char)'9') {
            have_digit = true;
        } else if (byte == (unsigned char)'.' && have_digit && components < 2U) {
            ++components;
            have_digit = false;
        } else {
            return false;
        }
        ++index;
    }
    return components == 2U && have_digit;
}

static bool valid_format(const char *format) {
    return bounded_string(format, COMPANION_S3_MODEL_FORMAT_MAX_BYTES + 1U, true) &&
           (strcmp(format, "ple-int4-btk1-v2") == 0 || strcmp(format, "gguf-q4_0") == 0 ||
            strcmp(format, "gguf-q4_k_m") == 0 || strcmp(format, "ggml-q4_0") == 0 ||
            strcmp(format, "q4_0") == 0);
}

static bool valid_status(companion_s3_model_status_t status) {
    switch (status) {
    case COMPANION_S3_MODEL_STATUS_CANDIDATE:
    case COMPANION_S3_MODEL_STATUS_VALIDATED:
    case COMPANION_S3_MODEL_STATUS_DISABLED:
        return true;
    default:
        return false;
    }
}

static bool valid_load_strategy(companion_s3_model_load_strategy_t strategy) {
    switch (strategy) {
    case COMPANION_S3_MODEL_LOAD_STREAM:
    case COMPANION_S3_MODEL_LOAD_PAGED:
    case COMPANION_S3_MODEL_LOAD_RESIDENT:
        return true;
    default:
        return false;
    }
}

static bool valid_approval_authority(companion_s3_model_approval_authority_t authority) {
    return authority == COMPANION_S3_MODEL_APPROVAL_SIGNED_MANIFEST ||
           authority == COMPANION_S3_MODEL_APPROVAL_ADMINISTRATOR;
}

static bool activation_evidence_matches(const companion_s3_local_model_provider_t *provider,
                                        const companion_s3_model_activation_evidence_t *evidence) {
    const companion_s3_model_manifest_t *manifest = &provider->manifest;

    if (!bounded_string(evidence->model_id, sizeof(evidence->model_id), true) ||
        !bounded_string(evidence->version, sizeof(evidence->version), true) ||
        !bounded_string(evidence->license, sizeof(evidence->license), true) ||
        !bounded_string(evidence->source_commit, sizeof(evidence->source_commit), true) ||
        !bounded_string(evidence->artifact_path, sizeof(evidence->artifact_path), true) ||
        !bounded_string(evidence->format, sizeof(evidence->format), true) ||
        !bounded_string(evidence->target, sizeof(evidence->target), true) ||
        !bounded_string(evidence->evidence_run_id, sizeof(evidence->evidence_run_id), true) ||
        strcmp(evidence->model_id, manifest->model_id) != 0 ||
        strcmp(evidence->version, manifest->version) != 0 ||
        strcmp(evidence->license, manifest->license) != 0 ||
        strcmp(evidence->source_commit, manifest->source_commit) != 0 ||
        strcmp(evidence->artifact_path, manifest->artifact_path) != 0 ||
        strcmp(evidence->format, manifest->format) != 0 ||
        strcmp(evidence->target, manifest->target) != 0 ||
        strcmp(evidence->evidence_run_id, manifest->validated_run_id) != 0 ||
        !evidence->artifact_hash_verified || evidence->artifact_bytes == 0U ||
        evidence->artifact_bytes != manifest->flash_bytes ||
        !hash_present(evidence->artifact_sha256) ||
        memcmp(evidence->artifact_sha256, manifest->artifact_sha256,
               sizeof(evidence->artifact_sha256)) != 0) {
        return false;
    }
    if (evidence->tokenizer_present != manifest->tokenizer_present) {
        return false;
    }
    if (manifest->tokenizer_present) {
        if (!bounded_string(evidence->tokenizer_path, sizeof(evidence->tokenizer_path), true) ||
            strcmp(evidence->tokenizer_path, manifest->tokenizer_path) != 0 ||
            !evidence->tokenizer_hash_verified || evidence->tokenizer_bytes == 0U ||
            evidence->tokenizer_bytes > COMPANION_S3_MODEL_MAX_TOKENIZER_BYTES ||
            !hash_present(evidence->tokenizer_sha256) ||
            memcmp(evidence->tokenizer_sha256, manifest->tokenizer_sha256,
                   sizeof(evidence->tokenizer_sha256)) != 0) {
            return false;
        }
    } else if (evidence->tokenizer_path[0] != '\0' || evidence->tokenizer_bytes != 0U ||
               evidence->tokenizer_hash_verified || hash_present(evidence->tokenizer_sha256)) {
        return false;
    }
    if (!valid_approval_authority(evidence->approval_authority) ||
        !evidence->language_behavior_validated || !evidence->output_safety_validated ||
        !evidence->resource_budget_validated || evidence->measured_latency_ms == 0U ||
        evidence->measured_psram_peak_bytes != manifest->psram_peak_bytes ||
        evidence->measured_heap_peak_bytes != manifest->heap_peak_bytes ||
        evidence->measured_psram_peak_bytes > provider->budget.max_psram_peak_bytes ||
        evidence->measured_heap_peak_bytes > provider->budget.max_heap_peak_bytes ||
        evidence->measured_latency_ms > provider->budget.max_latency_ms) {
        return false;
    }
    return true;
}

static bool valid_budget(const companion_s3_model_budget_t *budget) {
    return budget != NULL && budget->max_flash_bytes != 0U &&
           budget->max_flash_bytes <= COMPANION_S3_MODEL_DEFAULT_FLASH_BUDGET_BYTES &&
           budget->max_psram_peak_bytes != 0U &&
           budget->max_psram_peak_bytes <= COMPANION_S3_MODEL_DEFAULT_PSRAM_BUDGET_BYTES &&
           budget->max_heap_peak_bytes != 0U &&
           budget->max_heap_peak_bytes <= COMPANION_S3_MODEL_DEFAULT_HEAP_BUDGET_BYTES &&
           budget->max_context != 0U &&
           budget->max_context <= COMPANION_S3_MODEL_DEFAULT_CONTEXT_TOKENS &&
           budget->max_output_tokens != 0U &&
           budget->max_output_tokens <= COMPANION_S3_MODEL_DEFAULT_OUTPUT_TOKENS &&
           budget->max_latency_ms != 0U &&
           budget->max_latency_ms <= COMPANION_S3_MODEL_DEFAULT_LATENCY_MS;
}

static bool valid_output_kind(companion_s3_model_output_kind_t kind) {
    switch (kind) {
    case COMPANION_S3_MODEL_OUTPUT_TEXT:
    case COMPANION_S3_MODEL_OUTPUT_DECLARED_INTENT:
    case COMPANION_S3_MODEL_OUTPUT_ERROR:
        return true;
    default:
        return false;
    }
}

static bool valid_intent(companion_intent_t intent) {
    return intent >= COMPANION_INTENT_STOP && intent < COMPANION_INTENT_COUNT;
}

static companion_s3_model_budget_t default_budget(void) {
    return (companion_s3_model_budget_t){
        .max_flash_bytes = COMPANION_S3_MODEL_DEFAULT_FLASH_BUDGET_BYTES,
        .max_psram_peak_bytes = COMPANION_S3_MODEL_DEFAULT_PSRAM_BUDGET_BYTES,
        .max_heap_peak_bytes = COMPANION_S3_MODEL_DEFAULT_HEAP_BUDGET_BYTES,
        .max_context = COMPANION_S3_MODEL_DEFAULT_CONTEXT_TOKENS,
        .max_output_tokens = COMPANION_S3_MODEL_DEFAULT_OUTPUT_TOKENS,
        .max_latency_ms = COMPANION_S3_MODEL_DEFAULT_LATENCY_MS,
    };
}

companion_s3_model_result_t
companion_s3_model_manifest_validate(const companion_s3_model_manifest_t *manifest,
                                     const companion_s3_model_budget_t *budget) {
    companion_s3_model_budget_t effective_budget;
    size_t index;

    if (manifest == NULL) {
        return rejected(COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    effective_budget = budget == NULL ? default_budget() : *budget;
    if (!valid_budget(&effective_budget)) {
        return rejected(COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (!valid_model_id(manifest->model_id)) {
        return rejected(COMPANION_S3_MODEL_REASON_ID_INVALID);
    }
    if (!bounded_string(manifest->provider, sizeof(manifest->provider), true) ||
        strcmp(manifest->provider, "text-local") != 0) {
        return rejected(COMPANION_S3_MODEL_REASON_PROVIDER_INVALID);
    }
    if (!valid_semver(manifest->version)) {
        return rejected(COMPANION_S3_MODEL_REASON_VERSION_INVALID);
    }
    if (!bounded_string(manifest->license, sizeof(manifest->license), true)) {
        return rejected(COMPANION_S3_MODEL_REASON_LICENSE_INVALID);
    }
    if (!valid_revision(manifest->source_commit)) {
        return rejected(COMPANION_S3_MODEL_REASON_PROVENANCE_INVALID);
    }
    if (!valid_path(manifest->artifact_path, "/models/")) {
        return rejected(COMPANION_S3_MODEL_REASON_PATH_INVALID);
    }
    if (!hash_present(manifest->artifact_sha256)) {
        return rejected(COMPANION_S3_MODEL_REASON_HASH_INVALID);
    }
    if (manifest->tokenizer_present != (manifest->tokenizer_path[0] != '\0') ||
        manifest->tokenizer_present != hash_present(manifest->tokenizer_sha256)) {
        return rejected(COMPANION_S3_MODEL_REASON_HASH_INVALID);
    }
    if (manifest->tokenizer_present && !valid_path(manifest->tokenizer_path, "/tokenizers/")) {
        return rejected(COMPANION_S3_MODEL_REASON_PATH_INVALID);
    }
    if (!valid_format(manifest->format)) {
        return rejected(COMPANION_S3_MODEL_REASON_FORMAT_INVALID);
    }
    if (strcmp(manifest->format, "ple-int4-btk1-v2") == 0 && !manifest->tokenizer_present) {
        return rejected(COMPANION_S3_MODEL_REASON_HASH_INVALID);
    }
    if (!bounded_string(manifest->target, sizeof(manifest->target), true) ||
        strcmp(manifest->target, "esp32s3-n16r8") != 0) {
        return rejected(COMPANION_S3_MODEL_REASON_TARGET_INVALID);
    }
    if (!valid_load_strategy(manifest->load_strategy) || manifest->flash_bytes == 0U ||
        manifest->flash_bytes > effective_budget.max_flash_bytes ||
        manifest->psram_peak_bytes > effective_budget.max_psram_peak_bytes ||
        manifest->heap_peak_bytes > effective_budget.max_heap_peak_bytes) {
        return rejected(COMPANION_S3_MODEL_REASON_BUDGET_EXCEEDED);
    }
    if (manifest->max_context == 0U || manifest->max_context > effective_budget.max_context ||
        manifest->max_output_tokens == 0U ||
        manifest->max_output_tokens > effective_budget.max_output_tokens) {
        return rejected(COMPANION_S3_MODEL_REASON_CONTEXT_INVALID);
    }
    if (manifest->language_count == 0U ||
        manifest->language_count > COMPANION_S3_MODEL_MAX_LANGUAGES) {
        return rejected(COMPANION_S3_MODEL_REASON_LANGUAGE_INVALID);
    }
    for (index = 0U; index < manifest->language_count; ++index) {
        if (!valid_language(manifest->languages[index])) {
            return rejected(COMPANION_S3_MODEL_REASON_LANGUAGE_INVALID);
        }
        for (size_t previous = 0U; previous < index; ++previous) {
            if (strcmp(manifest->languages[index], manifest->languages[previous]) == 0) {
                return rejected(COMPANION_S3_MODEL_REASON_LANGUAGE_INVALID);
            }
        }
    }
    if (!valid_status(manifest->status)) {
        return rejected(COMPANION_S3_MODEL_REASON_STATUS_INVALID);
    }
    if (manifest->status == COMPANION_S3_MODEL_STATUS_VALIDATED &&
        !bounded_string(manifest->validated_run_id, sizeof(manifest->validated_run_id), true)) {
        return rejected(COMPANION_S3_MODEL_REASON_VALIDATION_EVIDENCE_REQUIRED);
    }
    return accepted();
}

void companion_s3_local_model_provider_init(companion_s3_local_model_provider_t *provider) {
    if (provider != NULL) {
        (void)memset(provider, 0, sizeof(*provider));
        provider->budget = default_budget();
        provider->availability = COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE;
    }
}

companion_s3_model_result_t
companion_s3_local_model_provider_load(companion_s3_local_model_provider_t *provider,
                                       const companion_s3_model_manifest_t *manifest,
                                       const companion_s3_model_budget_t *budget) {
    companion_s3_model_result_t result;
    companion_s3_model_budget_t effective_budget;

    if (provider == NULL || manifest == NULL) {
        return rejected(COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (provider->reservation_active) {
        /* Loading a new instance cannot discard an outstanding scheduler
         * reservation; the owner must release it before reloading. */
        return rejected(COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    result = companion_s3_model_manifest_validate(manifest, budget);
    if (!result.accepted) {
        provider->availability = COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE;
        provider->activation_pending = false;
        return result;
    }
    if (manifest->status == COMPANION_S3_MODEL_STATUS_DISABLED) {
        provider->availability = COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE;
        provider->activation_pending = false;
        return rejected(COMPANION_S3_MODEL_REASON_DISABLED);
    }
    if (manifest->status != COMPANION_S3_MODEL_STATUS_VALIDATED) {
        provider->availability = COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE;
        provider->activation_pending = false;
        return rejected(COMPANION_S3_MODEL_REASON_NOT_VALIDATED);
    }
    effective_budget = budget == NULL ? default_budget() : *budget;
    provider->manifest = *manifest;
    provider->budget = effective_budget;
    /* A validated metadata record is staged, not executable. Independent
     * artifact, approval, language, output, and measured-resource evidence
     * must pass through activate before availability changes. */
    provider->availability = COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE;
    provider->activation_pending = true;
    provider->peak_psram_observed_bytes = 0U;
    provider->peak_heap_observed_bytes = 0U;
    provider->inference_count = 0U;
    provider->last_latency_ms = 0U;
    provider->reservation_active = false;
    provider->reservation_release_attempted = false;
    provider->reservation_released = false;
    return accepted();
}

companion_s3_model_result_t companion_s3_local_model_provider_activate(
    companion_s3_local_model_provider_t *provider,
    const companion_s3_model_activation_evidence_t *evidence) {
    if (provider == NULL) {
        return rejected(COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (evidence == NULL) {
        return rejected(COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_REQUIRED);
    }
    if (!provider->activation_pending ||
        provider->manifest.status != COMPANION_S3_MODEL_STATUS_VALIDATED) {
        return rejected(COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_REQUIRED);
    }
    if (!activation_evidence_matches(provider, evidence)) {
        return rejected(COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_INVALID);
    }
    provider->availability = COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE;
    provider->peak_psram_observed_bytes = evidence->measured_psram_peak_bytes;
    provider->peak_heap_observed_bytes = evidence->measured_heap_peak_bytes;
    provider->last_latency_ms = evidence->measured_latency_ms;
    provider->inference_count = 0U;
    provider->activation_pending = false;
    provider->reservation_active = false;
    provider->reservation_release_attempted = false;
    provider->reservation_released = false;
    return accepted();
}

companion_s3_model_result_t companion_s3_local_model_provider_record_measurement(
    companion_s3_local_model_provider_t *provider, uint32_t peak_psram_bytes,
    uint32_t peak_heap_bytes, uint32_t latency_ms) {
    if (provider == NULL || latency_ms == 0U) {
        return rejected(COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    /* A budget violation is a terminal admission decision for this loaded
     * instance.  Do not let a later, smaller sample silently restore it. */
    if (provider->availability != COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE) {
        /* A failed release must remain visible to the owner so it can retry
         * without losing the scheduler reservation. */
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    if (peak_psram_bytes > provider->peak_psram_observed_bytes) {
        provider->peak_psram_observed_bytes = peak_psram_bytes;
    }
    if (peak_heap_bytes > provider->peak_heap_observed_bytes) {
        provider->peak_heap_observed_bytes = peak_heap_bytes;
    }
    provider->last_latency_ms = latency_ms;
    if (peak_psram_bytes > provider->budget.max_psram_peak_bytes ||
        peak_heap_bytes > provider->budget.max_heap_peak_bytes ||
        latency_ms > provider->budget.max_latency_ms) {
        provider->availability = COMPANION_S3_MODEL_AVAILABILITY_DEGRADED;
        provider->activation_pending = false;
        /* Keep ownership until the scheduler confirms release. */
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_BUDGET_EXCEEDED);
    }
    if (provider->inference_count < UINT32_MAX) {
        ++provider->inference_count;
    }
    return accepted();
}

void companion_s3_local_model_provider_bind_reservation_release(
    companion_s3_local_model_provider_t *provider,
    companion_s3_model_release_reservation_fn release_reservation, void *context) {
    if (provider != NULL) {
        provider->release_reservation = release_reservation;
        provider->release_context = context;
    }
}

void companion_s3_local_model_provider_set_reservation_active(
    companion_s3_local_model_provider_t *provider, bool active) {
    if (provider != NULL) {
        provider->reservation_active = active;
        if (active) {
            provider->reservation_release_attempted = false;
            provider->reservation_released = false;
        }
    }
}

companion_s3_model_result_t
companion_s3_local_model_provider_validate_output(companion_s3_local_model_provider_t *provider,
                                                  const companion_s3_model_output_t *output) {
    if (provider == NULL) {
        return rejected(COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    if (output == NULL) {
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_OUTPUT_INVALID);
    }
    if (provider->availability != COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE) {
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    if (!valid_output_kind(output->kind) || output->requires_capture) {
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_OUTPUT_INVALID);
    }
    if (output->kind == COMPANION_S3_MODEL_OUTPUT_TEXT &&
        (output->text_bytes == 0U || output->text_bytes > COMPANION_S3_MODEL_MAX_OUTPUT_BYTES ||
         !output->utf8_valid)) {
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_OUTPUT_INVALID);
    }
    if (output->kind == COMPANION_S3_MODEL_OUTPUT_DECLARED_INTENT &&
        (!valid_intent(output->intent) || output->text_bytes != 0U)) {
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_OUTPUT_INVALID);
    }
    if (output->kind == COMPANION_S3_MODEL_OUTPUT_ERROR && output->text_bytes != 0U) {
        release_active_reservation(provider);
        return rejected(COMPANION_S3_MODEL_REASON_OUTPUT_INVALID);
    }
    if (output->kind == COMPANION_S3_MODEL_OUTPUT_ERROR) {
        release_active_reservation(provider);
    }
    return accepted();
}

void companion_s3_local_model_provider_disable(companion_s3_local_model_provider_t *provider) {
    if (provider != NULL) {
        provider->availability = COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE;
        provider->activation_pending = false;
        release_active_reservation(provider);
    }
}
