#include "local_model_resource_catalog.h"

#include <string.h>

#define COMPANION_S3_LOCAL_MODEL_RESOURCE_SLVDEV_COMMIT "8b56d42b0d3cdbcd0692346956fa057a559a32c3"
#define COMPANION_S3_LOCAL_MODEL_RESOURCE_ESP_SR_COMMIT "2f8c4b0459db5bbb39abd77adae27962d6d94bcb"
#define COMPANION_S3_LOCAL_MODEL_RESOURCE_TARGET "esp32s3-n16r8"

static const companion_s3_local_model_resource_record_t catalog[] = {
    {
        .model_id = "slvdev-tinystories",
        .version = "reference",
        .provider = COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_TEXT_LOCAL,
        .language = COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_EN_US,
        .admission = COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_REFERENCE_ONLY,
        .source_commit = COMPANION_S3_LOCAL_MODEL_RESOURCE_SLVDEV_COMMIT,
        .license = "UNVERIFIED",
        .license_verified = false,
        .artifact_path = "",
        .artifact_bytes = 0U,
        .artifact_sha256 = "",
        .tokenizer_path = "",
        .tokenizer_bytes = 0U,
        .tokenizer_sha256 = "",
        .format = "ple-int4-btk1-v2",
        .target = COMPANION_S3_LOCAL_MODEL_RESOURCE_TARGET,
        .evidence_flags = COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_PROVENANCE,
    },
    {
        .model_id = "slvdev-barista",
        .version = "reference",
        .provider = COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_TEXT_LOCAL,
        .language = COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_EN_US,
        .admission = COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_REFERENCE_ONLY,
        .source_commit = COMPANION_S3_LOCAL_MODEL_RESOURCE_SLVDEV_COMMIT,
        .license = "UNVERIFIED",
        .license_verified = false,
        .artifact_path = "",
        .artifact_bytes = 0U,
        .artifact_sha256 = "",
        .tokenizer_path = "",
        .tokenizer_bytes = 0U,
        .tokenizer_sha256 = "",
        .format = "ple-int4-btk1-v2",
        .target = COMPANION_S3_LOCAL_MODEL_RESOURCE_TARGET,
        .evidence_flags = COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_PROVENANCE,
    },
    {
        .model_id = "esp-sr-multinet-mn6-cn",
        .version = "2.4.7",
        .provider = COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_VOICE_LOCAL,
        .language = COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_ZH_CN,
        .admission = COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_SOURCE_BOUND,
        .source_commit = COMPANION_S3_LOCAL_MODEL_RESOURCE_ESP_SR_COMMIT,
        .license = "MIT",
        .license_verified = true,
        .artifact_path =
            "s3/managed_components/espressif__esp-sr/model/multinet_model/mn6_cn/mn6_data",
        .artifact_bytes = 3682928U,
        .artifact_sha256 = "a2fbc1935df3032431f963c01a88bde725d0048e045eaf6b02d8f4495f428671",
        .tokenizer_path =
            "s3/managed_components/espressif__esp-sr/model/multinet_model/mn6_cn/vocab",
        .tokenizer_bytes = 6601U,
        .tokenizer_sha256 = "7505578a7543455554a3d0a45cad7e2fd2f258097ba3b5f381d18d20d3f7ed51",
        .format = "esp-sr-mn6-finite-command",
        .target = COMPANION_S3_LOCAL_MODEL_RESOURCE_TARGET,
        .evidence_flags = COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_PROVENANCE |
                          COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_LICENSE |
                          COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_ARTIFACT_HASH |
                          COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_TOKENIZER_HASH,
    },
};

static const size_t catalog_count = sizeof(catalog) / sizeof(catalog[0]);

static bool nonempty(const char *value) { return value != NULL && value[0] != '\0'; }

static companion_s3_local_model_resource_evaluation_t
rejected(companion_s3_local_model_resource_reason_t reason) {
    companion_s3_local_model_resource_evaluation_t result = {
        .accepted = false,
        .reason = reason,
    };
    return result;
}

size_t companion_s3_local_model_resource_catalog_count(void) { return catalog_count; }

const companion_s3_local_model_resource_record_t *
companion_s3_local_model_resource_catalog_at(size_t index) {
    return index < catalog_count ? &catalog[index] : NULL;
}

const companion_s3_local_model_resource_record_t *
companion_s3_local_model_resource_catalog_find(const char *model_id) {
    size_t index;

    if (!nonempty(model_id)) {
        return NULL;
    }
    for (index = 0U; index < catalog_count; ++index) {
        if (strcmp(catalog[index].model_id, model_id) == 0) {
            return &catalog[index];
        }
    }
    return NULL;
}

size_t companion_s3_local_model_resource_catalog_filter(
    companion_s3_local_model_resource_provider_t provider,
    companion_s3_local_model_resource_language_t language,
    const companion_s3_local_model_resource_record_t **records, size_t capacity) {
    size_t index;
    size_t matches = 0U;

    for (index = 0U; index < catalog_count; ++index) {
        if (catalog[index].provider != provider || catalog[index].language != language) {
            continue;
        }
        if (records != NULL && matches < capacity) {
            records[matches] = &catalog[index];
        }
        ++matches;
    }
    return matches;
}

companion_s3_local_model_resource_evaluation_t
companion_s3_local_model_resource_evaluate_text_local_zh(
    const companion_s3_local_model_resource_record_t *record, const char *target) {
    if (record == NULL || !nonempty(target)) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_INVALID_INPUT);
    }
    if (record->admission == COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_REFERENCE_ONLY) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_REFERENCE_ONLY);
    }
    if (record->admission == COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_DISABLED) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_DISABLED);
    }
    if (record->provider != COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_TEXT_LOCAL) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_PROVIDER_MISMATCH);
    }
    if (record->language != COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_ZH_CN) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_LANGUAGE_MISMATCH);
    }
    if (!nonempty(record->target) || strcmp(record->target, target) != 0) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_TARGET_MISMATCH);
    }
    if (record->admission != COMPANION_S3_LOCAL_MODEL_RESOURCE_ADMISSION_VALIDATED) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_NOT_VALIDATED);
    }
    if (!nonempty(record->source_commit) ||
        (record->evidence_flags & COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_PROVENANCE) == 0U) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_PROVENANCE_MISSING);
    }
    if (!record->license_verified ||
        (record->evidence_flags & COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_LICENSE) == 0U) {
        return rejected(COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_LICENSE_MISSING);
    }
    if (record->artifact_bytes == 0U || !nonempty(record->artifact_sha256) ||
        (record->evidence_flags & COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_ARTIFACT_HASH) == 0U) {
        return rejected(record->artifact_bytes == 0U
                            ? COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_ARTIFACT_BYTES_MISSING
                            : COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_ARTIFACT_HASH_MISSING);
    }
    if (record->tokenizer_bytes == 0U || !nonempty(record->tokenizer_sha256) ||
        (record->evidence_flags & COMPANION_S3_LOCAL_MODEL_RESOURCE_EVIDENCE_TOKENIZER_HASH) ==
            0U) {
        return rejected(record->tokenizer_bytes == 0U
                            ? COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_TOKENIZER_BYTES_MISSING
                            : COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_TOKENIZER_HASH_MISSING);
    }
    return (companion_s3_local_model_resource_evaluation_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_OK,
    };
}

companion_s3_local_model_resource_selection_t companion_s3_local_model_resource_select_text_local(
    companion_s3_local_model_resource_language_t language, const char *target) {
    companion_s3_local_model_resource_selection_t selection = {
        .accepted = false,
        .reason = COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_NO_COMPATIBLE_ZH_TEXT_MODEL,
        .record = NULL,
    };
    size_t index;

    if (!nonempty(target) || language == COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_UNKNOWN ||
        language >= COMPANION_S3_LOCAL_MODEL_RESOURCE_LANGUAGE_COUNT) {
        selection.reason = COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_INVALID_INPUT;
        return selection;
    }
    for (index = 0U; index < catalog_count; ++index) {
        companion_s3_local_model_resource_evaluation_t evaluation;

        if (catalog[index].provider != COMPANION_S3_LOCAL_MODEL_RESOURCE_PROVIDER_TEXT_LOCAL ||
            catalog[index].language != language) {
            continue;
        }
        evaluation =
            companion_s3_local_model_resource_evaluate_text_local_zh(&catalog[index], target);
        if (evaluation.accepted) {
            selection.accepted = true;
            selection.reason = COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_OK;
            selection.record = &catalog[index];
            return selection;
        }
    }
    return selection;
}

const char *
companion_s3_local_model_resource_reason_string(companion_s3_local_model_resource_reason_t reason) {
    static const char *const messages[COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_COUNT] = {
        "ok",
        "invalid resource or target input",
        "resource ID was not found",
        "resource is reference-only and cannot be activated",
        "provider class does not match text-local",
        "resource language does not match zh-CN",
        "verified license evidence is missing",
        "source provenance evidence is missing",
        "artifact SHA-256 evidence is missing",
        "artifact byte size is missing",
        "tokenizer SHA-256 evidence is missing",
        "tokenizer byte size is missing",
        "resource target does not match the requested board",
        "resource has not passed validation",
        "resource is disabled",
        "no compatible zh-CN text-local model is present in the catalog",
    };

    if (reason < 0 || reason >= COMPANION_S3_LOCAL_MODEL_RESOURCE_REASON_COUNT) {
        return "unknown resource refusal reason";
    }
    return messages[reason];
}
