#include "local_language_profile.h"

#include <stddef.h>

static void reject(companion_s3_local_language_profile_result_t *result,
                   companion_s3_local_language_profile_reason_t reason) {
    if (result != NULL) {
        *result = (companion_s3_local_language_profile_result_t){
            .accepted = false,
            .reason = reason,
        };
    }
}

bool companion_s3_local_language_profile_validate(
    const companion_s3_local_language_profile_t *profile,
    companion_s3_local_language_profile_result_t *result) {
    if (result != NULL) {
        *result = (companion_s3_local_language_profile_result_t){
            .accepted = false,
            .reason = COMPANION_S3_LOCAL_LANGUAGE_PROFILE_INVALID_INPUT,
        };
    }
    if (profile == NULL || result == NULL ||
        profile->id >= COMPANION_S3_LOCAL_LANGUAGE_PROFILE_COUNT) {
        return false;
    }
    if (profile->tokenizer_language != COMPANION_S3_LOCAL_LANGUAGE_ZH_CN) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_LANGUAGE_UNSUPPORTED);
        return false;
    }
    if (!profile->has_license || !profile->has_provenance || !profile->has_sha256) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_ARTIFACT_EVIDENCE_REQUIRED);
        return false;
    }
    if (profile->firmware_bytes == 0U || profile->esp_sr_bytes == 0U || profile->tts_bytes == 0U ||
        profile->model_asset_max_bytes == 0U || profile->measured_psram_bytes == 0U) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_MEMORY_FACT_REQUIRED);
        return false;
    }
    if (profile->artifact_bytes > profile->model_asset_max_bytes) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_MODEL_ASSET_LIMIT_EXCEEDED);
        return false;
    }
    if (profile->id == COMPANION_S3_LOCAL_LANGUAGE_PROFILE_FULL_V1 &&
        profile->signed_update_reserve_bytes == 0U) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_UPDATE_RESERVE_REQUIRED);
        return false;
    }
    if (profile->id == COMPANION_S3_LOCAL_LANGUAGE_PROFILE_FULL_V1 && !profile->dual_ota) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_DUAL_OTA_REQUIRED);
        return false;
    }
    if (profile->id == COMPANION_S3_LOCAL_LANGUAGE_PROFILE_LOCAL_LANGUAGE_SHOWCASE &&
        profile->dual_ota) {
        reject(result, COMPANION_S3_LOCAL_LANGUAGE_PROFILE_DUAL_OTA_REJECTED);
        return false;
    }
    result->accepted = true;
    result->reason = COMPANION_S3_LOCAL_LANGUAGE_PROFILE_OK;
    return true;
}
