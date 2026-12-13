#ifndef COMPANION_S3_LOCAL_MODEL_PROVIDER_H
#define COMPANION_S3_LOCAL_MODEL_PROVIDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "companion_contracts.h"

#define COMPANION_S3_MODEL_ID_MAX_BYTES (96U)
#define COMPANION_S3_MODEL_VERSION_MAX_BYTES (24U)
#define COMPANION_S3_MODEL_LICENSE_MAX_BYTES (64U)
#define COMPANION_S3_MODEL_SOURCE_COMMIT_MAX_BYTES (64U)
#define COMPANION_S3_MODEL_PATH_MAX_BYTES (96U)
#define COMPANION_S3_MODEL_FORMAT_MAX_BYTES (24U)
#define COMPANION_S3_MODEL_TARGET_MAX_BYTES (24U)
#define COMPANION_S3_MODEL_RUN_ID_MAX_BYTES (64U)
#define COMPANION_S3_MODEL_LANGUAGE_MAX_BYTES (16U)
#define COMPANION_S3_MODEL_MAX_LANGUAGES (4U)
#define COMPANION_S3_MODEL_SHA256_BYTES (32U)

#define COMPANION_S3_MODEL_DEFAULT_PSRAM_BUDGET_BYTES (8U * 1024U * 1024U)
#define COMPANION_S3_MODEL_DEFAULT_HEAP_BUDGET_BYTES (2U * 1024U * 1024U)
#define COMPANION_S3_MODEL_DEFAULT_FLASH_BUDGET_BYTES (16U * 1024U * 1024U)
#define COMPANION_S3_MODEL_DEFAULT_CONTEXT_TOKENS (2048U)
#define COMPANION_S3_MODEL_DEFAULT_OUTPUT_TOKENS (256U)
#define COMPANION_S3_MODEL_DEFAULT_LATENCY_MS (30000U)
/* Matches the bounded SD tokenizer-file class used by the storage adapter. */
#define COMPANION_S3_MODEL_MAX_TOKENIZER_BYTES (2U * 1024U * 1024U)
#define COMPANION_S3_MODEL_MAX_OUTPUT_BYTES (2048U)

typedef enum {
    COMPANION_S3_MODEL_STATUS_CANDIDATE = 0,
    COMPANION_S3_MODEL_STATUS_VALIDATED,
    COMPANION_S3_MODEL_STATUS_DISABLED
} companion_s3_model_status_t;

typedef enum {
    COMPANION_S3_MODEL_LOAD_STREAM = 0,
    COMPANION_S3_MODEL_LOAD_PAGED,
    COMPANION_S3_MODEL_LOAD_RESIDENT
} companion_s3_model_load_strategy_t;

typedef enum {
    COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE = 0,
    COMPANION_S3_MODEL_AVAILABILITY_DEGRADED,
    COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE
} companion_s3_model_availability_t;

typedef enum {
    COMPANION_S3_MODEL_REASON_OK = 0,
    COMPANION_S3_MODEL_REASON_INVALID_INPUT,
    COMPANION_S3_MODEL_REASON_ID_INVALID,
    COMPANION_S3_MODEL_REASON_PROVIDER_INVALID,
    COMPANION_S3_MODEL_REASON_VERSION_INVALID,
    COMPANION_S3_MODEL_REASON_LICENSE_INVALID,
    COMPANION_S3_MODEL_REASON_PROVENANCE_INVALID,
    COMPANION_S3_MODEL_REASON_PATH_INVALID,
    COMPANION_S3_MODEL_REASON_HASH_INVALID,
    COMPANION_S3_MODEL_REASON_FORMAT_INVALID,
    COMPANION_S3_MODEL_REASON_TARGET_INVALID,
    COMPANION_S3_MODEL_REASON_BUDGET_EXCEEDED,
    COMPANION_S3_MODEL_REASON_CONTEXT_INVALID,
    COMPANION_S3_MODEL_REASON_LANGUAGE_INVALID,
    COMPANION_S3_MODEL_REASON_STATUS_INVALID,
    COMPANION_S3_MODEL_REASON_VALIDATION_EVIDENCE_REQUIRED,
    COMPANION_S3_MODEL_REASON_DISABLED,
    COMPANION_S3_MODEL_REASON_NOT_VALIDATED,
    COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE,
    COMPANION_S3_MODEL_REASON_OUTPUT_INVALID,
    COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_REQUIRED,
    COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_INVALID
} companion_s3_model_reason_t;

typedef struct {
    char model_id[COMPANION_S3_MODEL_ID_MAX_BYTES + 1U];
    char provider[16U];
    char version[COMPANION_S3_MODEL_VERSION_MAX_BYTES + 1U];
    char license[COMPANION_S3_MODEL_LICENSE_MAX_BYTES + 1U];
    char source_commit[COMPANION_S3_MODEL_SOURCE_COMMIT_MAX_BYTES + 1U];
    char artifact_path[COMPANION_S3_MODEL_PATH_MAX_BYTES + 1U];
    uint8_t artifact_sha256[COMPANION_S3_MODEL_SHA256_BYTES];
    bool tokenizer_present;
    char tokenizer_path[COMPANION_S3_MODEL_PATH_MAX_BYTES + 1U];
    uint8_t tokenizer_sha256[COMPANION_S3_MODEL_SHA256_BYTES];
    char format[COMPANION_S3_MODEL_FORMAT_MAX_BYTES + 1U];
    char target[COMPANION_S3_MODEL_TARGET_MAX_BYTES + 1U];
    uint32_t flash_bytes;
    uint32_t psram_peak_bytes;
    uint32_t heap_peak_bytes;
    companion_s3_model_load_strategy_t load_strategy;
    uint32_t max_context;
    uint32_t max_output_tokens;
    char languages[COMPANION_S3_MODEL_MAX_LANGUAGES][COMPANION_S3_MODEL_LANGUAGE_MAX_BYTES + 1U];
    uint8_t language_count;
    companion_s3_model_status_t status;
    char validated_run_id[COMPANION_S3_MODEL_RUN_ID_MAX_BYTES + 1U];
} companion_s3_model_manifest_t;

typedef struct {
    uint32_t max_flash_bytes;
    uint32_t max_psram_peak_bytes;
    uint32_t max_heap_peak_bytes;
    uint32_t max_context;
    uint32_t max_output_tokens;
    uint32_t max_latency_ms;
} companion_s3_model_budget_t;

typedef enum {
    COMPANION_S3_MODEL_APPROVAL_NONE = 0,
    COMPANION_S3_MODEL_APPROVAL_SIGNED_MANIFEST,
    COMPANION_S3_MODEL_APPROVAL_ADMINISTRATOR,
    COMPANION_S3_MODEL_APPROVAL_COUNT
} companion_s3_model_approval_authority_t;

/* Target/storage adapters construct this only after independently checking the
 * artifact and tokenizer bytes. The provider compares every identity field,
 * validation run ID, and hash before an unavailable loaded manifest can become
 * runnable. */
typedef struct {
    char model_id[COMPANION_S3_MODEL_ID_MAX_BYTES + 1U];
    char version[COMPANION_S3_MODEL_VERSION_MAX_BYTES + 1U];
    char license[COMPANION_S3_MODEL_LICENSE_MAX_BYTES + 1U];
    char source_commit[COMPANION_S3_MODEL_SOURCE_COMMIT_MAX_BYTES + 1U];
    char artifact_path[COMPANION_S3_MODEL_PATH_MAX_BYTES + 1U];
    uint8_t artifact_sha256[COMPANION_S3_MODEL_SHA256_BYTES];
    uint32_t artifact_bytes;
    bool artifact_hash_verified;
    bool tokenizer_present;
    char tokenizer_path[COMPANION_S3_MODEL_PATH_MAX_BYTES + 1U];
    uint8_t tokenizer_sha256[COMPANION_S3_MODEL_SHA256_BYTES];
    uint32_t tokenizer_bytes;
    bool tokenizer_hash_verified;
    char format[COMPANION_S3_MODEL_FORMAT_MAX_BYTES + 1U];
    char target[COMPANION_S3_MODEL_TARGET_MAX_BYTES + 1U];
    companion_s3_model_approval_authority_t approval_authority;
    char evidence_run_id[COMPANION_S3_MODEL_RUN_ID_MAX_BYTES + 1U];
    bool language_behavior_validated;
    bool output_safety_validated;
    bool resource_budget_validated;
    uint32_t measured_psram_peak_bytes;
    uint32_t measured_heap_peak_bytes;
    uint32_t measured_latency_ms;
} companion_s3_model_activation_evidence_t;

typedef struct {
    bool accepted;
    companion_s3_model_reason_t reason;
} companion_s3_model_result_t;

typedef enum {
    COMPANION_S3_MODEL_OUTPUT_TEXT = 0,
    COMPANION_S3_MODEL_OUTPUT_DECLARED_INTENT,
    COMPANION_S3_MODEL_OUTPUT_ERROR
} companion_s3_model_output_kind_t;

typedef struct {
    companion_s3_model_output_kind_t kind;
    uint32_t text_bytes;
    bool utf8_valid;
    char text[COMPANION_S3_MODEL_MAX_OUTPUT_BYTES + 1U];
    /* Parsed shared intent; validity is checked at this boundary. */
    companion_intent_t intent;
    bool requires_capture;
} companion_s3_model_output_t;

typedef bool (*companion_s3_model_release_reservation_fn)(void *context);

typedef struct {
    companion_s3_model_manifest_t manifest;
    companion_s3_model_budget_t budget;
    companion_s3_model_availability_t availability;
    uint32_t peak_psram_observed_bytes;
    uint32_t peak_heap_observed_bytes;
    uint32_t inference_count;
    uint32_t last_latency_ms;
    companion_s3_model_release_reservation_fn release_reservation;
    void *release_context;
    bool reservation_active;
    bool reservation_release_attempted;
    bool reservation_released;
    bool activation_pending;
} companion_s3_local_model_provider_t;

/* Validates only bounded manifest metadata; no filesystem or hash I/O occurs.
 * A supplied budget may tighten, but never expand, the declared S3 ceilings. */
companion_s3_model_result_t
companion_s3_model_manifest_validate(const companion_s3_model_manifest_t *manifest,
                                     const companion_s3_model_budget_t *budget);

void companion_s3_local_model_provider_init(companion_s3_local_model_provider_t *provider);

/* Copies a validated manifest into the provider but leaves it unavailable until
 * companion_s3_local_model_provider_activate verifies independent evidence. */
companion_s3_model_result_t
companion_s3_local_model_provider_load(companion_s3_local_model_provider_t *provider,
                                       const companion_s3_model_manifest_t *manifest,
                                       const companion_s3_model_budget_t *budget);

/*
 * Activates only a loaded validated manifest. The evidence must bind model,
 * source, path, hash and measured size, name a signed/administrator authority,
 * and include completed language, output, and resource checks. No filesystem
 * or cryptographic I/O occurs here; those facts are supplied by the target
 * adapter and are compared at this boundary. Call context: task or host-test;
 * not an ISR. Blocking/timeout: none.
 */
companion_s3_model_result_t companion_s3_local_model_provider_activate(
    companion_s3_local_model_provider_t *provider,
    const companion_s3_model_activation_evidence_t *evidence);

/* Records measured resource evidence, retaining memory peaks for the current
 * loaded run, and degrades the provider on a budget violation. */
companion_s3_model_result_t
companion_s3_local_model_provider_record_measurement(companion_s3_local_model_provider_t *provider,
                                                     uint32_t peak_psram_bytes,
                                                     uint32_t peak_heap_bytes, uint32_t latency_ms);

/* Binds the scheduler release operation used when a loaded instance violates
 * its measured resource budget. */
void companion_s3_local_model_provider_bind_reservation_release(
    companion_s3_local_model_provider_t *provider,
    companion_s3_model_release_reservation_fn release_reservation, void *context);

void companion_s3_local_model_provider_set_reservation_active(
    companion_s3_local_model_provider_t *provider, bool active);

/* Accepts only bounded UTF-8 text, a declared high-level intent, or an error.
 * Invalid output and explicit errors release the active reservation; a failed
 * release remains owned and is retried on the next terminal provider call. */
companion_s3_model_result_t
companion_s3_local_model_provider_validate_output(companion_s3_local_model_provider_t *provider,
                                                  const companion_s3_model_output_t *output);

void companion_s3_local_model_provider_disable(companion_s3_local_model_provider_t *provider);

#endif
