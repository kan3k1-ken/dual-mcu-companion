#ifndef COMPANION_S3_LOCAL_MODEL_RESOURCE_CATALOG_H
#define COMPANION_S3_LOCAL_MODEL_RESOURCE_CATALOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_LOCAL_MODEL_RESOURCE_TARGET_MAX_BYTES (24U)

typedef enum {
    COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_TEXT_LOCAL = 0,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_VOICE_LOCAL,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_COUNT
} companion_s3_local_model_resource_provider_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_UNKNOWN = 0,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_ZH_CN,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_EN_US,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_COUNT
} companion_s3_local_model_resource_language_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_REFERENCE_ONLY = 0,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_SOURCE_BOUND,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_VALIDATED,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_DISABLED,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_COUNT
} companion_s3_local_model_resource_admission_t;

enum {
    COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_PROVENANCE = 1U << 0,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_LICENSE = 1U << 1,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_ARTIFACT_HASH = 1U << 2,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_TOKENIZER_HASH = 1U << 3
};

typedef enum {
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_OK = 0,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_INVALID_INPUT,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_NOT_FOUND,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_REFERENCE_ONLY,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_PROVIDER_MISMATCH,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_LANGUAGE_MISMATCH,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_LICENSE_MISSING,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_PROVENANCE_MISSING,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_ARTIFACT_HASH_MISSING,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_ARTIFACT_BYTES_MISSING,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_TOKENIZER_HASH_MISSING,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_TOKENIZER_BYTES_MISSING,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_TARGET_MISMATCH,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_NOT_VALIDATED,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_DISABLED,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_NO_COMPATIBLE_ZH_TEXT_MODEL,
    COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_COUNT
} companion_s3_local_model_resource_reason_t;

typedef struct {
    const char *model_id;
    const char *version;
    companion_s3_local_model_resource_provider_t provider;
    companion_s3_local_model_resource_language_t language;
    companion_s3_local_model_resource_admission_t admission;
    const char *source_commit;
    const char *license;
    bool license_verified;
    const char *artifact_path;
    uint32_t artifact_bytes;
    const char *artifact_sha256;
    const char *tokenizer_path;
    uint32_t tokenizer_bytes;
    const char *tokenizer_sha256;
    const char *format;
    const char *target;
    uint32_t evidence_flags;
} companion_s3_local_model_resource_record_t;

typedef struct {
    bool accepted;
    companion_s3_local_model_resource_reason_t reason;
} companion_s3_local_model_resource_evaluation_t;

typedef struct {
    bool accepted;
    companion_s3_local_model_resource_reason_t reason;
    const companion_s3_local_model_resource_record_t *record;
} companion_s3_local_model_resource_selection_t;

/* Returns the number of entries in the immutable catalog. */
size_t companion_s3_local_model_resource_catalog_count(void);

/* Returns a read-only entry, or NULL when index is outside the table. */
const companion_s3_local_model_resource_record_t *
companion_s3_local_model_resource_catalog_at(size_t index);

/* Returns a read-only entry by its stable ID, or NULL when absent. */
const companion_s3_local_model_resource_record_t *
companion_s3_local_model_resource_catalog_find(const char *model_id);

/* Copies up to capacity pointers into records and returns the total match
 * count. The table and every returned record remain read-only. */
size_t companion_s3_local_model_resource_catalog_filter(
    companion_s3_local_model_resource_provider_t provider,
    companion_s3_local_model_resource_language_t language,
    const companion_s3_local_model_resource_record_t **records, size_t capacity);

/* Evaluates whether one catalog or test-supplied record may be admitted as a
 * text-local zh-CN model for the exact target. This performs fact checks only;
 * it never reads storage or activates a provider. */
companion_s3_local_model_resource_evaluation_t
companion_s3_local_model_resource_evaluate_text_local_zh(
    const companion_s3_local_model_resource_record_t *record, const char *target);

/* Selects an already validated text-local resource for a language/target. The
 * V1 zh-CN result is deliberately negative until a compatible model is added. */
companion_s3_local_model_resource_selection_t companion_s3_local_model_resource_select_text_local(
    companion_s3_local_model_resource_language_t language, const char *target);

const char *
companion_s3_local_model_resource_reason_string(companion_s3_local_model_resource_reason_t reason);

#endif
