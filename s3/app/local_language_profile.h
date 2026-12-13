#ifndef COMPANION_S3_LOCAL_LANGUAGE_PROFILE_H
#define COMPANION_S3_LOCAL_LANGUAGE_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_FULL_V1 = 0,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_LOCAL_LANGUAGE_SHOWCASE,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_COUNT
} companion_s3_local_language_profile_id_t;

typedef enum {
    COMPANION_S3_LOCAL_LANGUAGE_UNKNOWN = 0,
    COMPANION_S3_LOCAL_LANGUAGE_ZH_CN,
    COMPANION_S3_LOCAL_LANGUAGE_EN_US
} companion_s3_local_language_t;

typedef enum {
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_OK = 0,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_INVALID_INPUT,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_LANGUAGE_UNSUPPORTED,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_ARTIFACT_EVIDENCE_REQUIRED,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_MEMORY_FACT_REQUIRED,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_MODEL_ASSET_LIMIT_EXCEEDED,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_UPDATE_RESERVE_REQUIRED,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_DUAL_OTA_REQUIRED,
    COMPANION_S3_LOCAL_LANGUAGE_PROFILE_DUAL_OTA_REJECTED
} companion_s3_local_language_profile_reason_t;

typedef struct {
    companion_s3_local_language_profile_id_t id;
    uint32_t firmware_bytes;
    uint32_t signed_update_reserve_bytes;
    uint32_t esp_sr_bytes;
    uint32_t tts_bytes;
    /* microSD artifact policy limit; it is not the internal ESP-SR model
     * partition capacity. */
    uint32_t model_asset_max_bytes;
    uint32_t artifact_bytes;
    uint32_t measured_psram_bytes;
    companion_s3_local_language_t tokenizer_language;
    bool has_license;
    bool has_provenance;
    bool has_sha256;
    bool dual_ota;
} companion_s3_local_language_profile_t;

typedef struct {
    bool accepted;
    companion_s3_local_language_profile_reason_t reason;
} companion_s3_local_language_profile_result_t;

/* Validates only immutable supplied resource and artifact facts. This function
 * does not mount storage, load a model, allocate memory, or activate speech. */
bool companion_s3_local_language_profile_validate(
    const companion_s3_local_language_profile_t *profile,
    companion_s3_local_language_profile_result_t *result);

#endif
