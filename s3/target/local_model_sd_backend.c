#include "local_model_sd_backend.h"

#include "storage_service.h"

#include <string.h>

static bool path_is_valid(const char *path) { return path != NULL && path[0] == '/'; }

bool companion_s3_local_model_sd_backend_init(
    companion_s3_local_model_sd_backend_t *backend,
    const companion_s3_local_model_sd_backend_config_t *config) {
    if (backend == NULL || config == NULL || config->read_file == NULL ||
        config->hash_file == NULL || !path_is_valid(config->manifest_path) ||
        !path_is_valid(config->activation_path) || config->model_asset_max_bytes == 0U) {
        return false;
    }
    (void)memset(backend, 0, sizeof(*backend));
    backend->config = *config;
    return true;
}

bool companion_s3_local_model_sd_backend_read_manifest(void *context,
                                                       companion_s3_model_manifest_t *manifest) {
    companion_s3_local_model_sd_backend_t *const backend = context;
    size_t bytes_read = 0U;

    if (backend == NULL || manifest == NULL || backend->config.read_file == NULL ||
        !backend->config.read_file(backend->config.context, backend->config.manifest_path,
                                   strlen(backend->config.manifest_path) + 1U,
                                   backend->manifest_json, sizeof(backend->manifest_json) - 1U,
                                   &bytes_read) ||
        bytes_read == 0U || bytes_read >= sizeof(backend->manifest_json)) {
        return false;
    }
    backend->manifest_json[bytes_read] = '\0';
    return companion_s3_model_manifest_parse_json((const char *)backend->manifest_json, bytes_read,
                                                  manifest);
}

bool companion_s3_local_model_sd_backend_read_activation_evidence(
    void *context, const companion_s3_model_manifest_t *manifest,
    companion_s3_model_activation_evidence_t *evidence) {
    companion_s3_local_model_sd_backend_t *const backend = context;
    size_t bytes_read = 0U;
    uint8_t artifact_digest[COMPANION_S3_MODEL_SHA256_BYTES];
    uint8_t tokenizer_digest[COMPANION_S3_MODEL_SHA256_BYTES];
    uint32_t artifact_bytes = 0U;
    uint32_t tokenizer_bytes = 0U;
    companion_s3_model_activation_evidence_t parsed;

    if (backend == NULL || manifest == NULL || evidence == NULL ||
        backend->config.read_file == NULL || backend->config.hash_file == NULL ||
        !backend->config.read_file(backend->config.context, backend->config.activation_path,
                                   strlen(backend->config.activation_path) + 1U,
                                   backend->activation_json, sizeof(backend->activation_json) - 1U,
                                   &bytes_read) ||
        bytes_read == 0U || bytes_read >= sizeof(backend->activation_json) ||
        !companion_s3_model_activation_parse_json((const char *)backend->activation_json,
                                                  bytes_read, &parsed) ||
        !backend->config.hash_file(
            backend->config.context, manifest->artifact_path, strlen(manifest->artifact_path) + 1U,
            COMPANION_S3_STORAGE_MODEL_MAX_BYTES, artifact_digest, &artifact_bytes) ||
        artifact_bytes != manifest->flash_bytes ||
        memcmp(artifact_digest, manifest->artifact_sha256, sizeof(artifact_digest)) != 0) {
        return false;
    }
    if (manifest->tokenizer_present &&
        (!backend->config.hash_file(backend->config.context, manifest->tokenizer_path,
                                    strlen(manifest->tokenizer_path) + 1U,
                                    COMPANION_S3_STORAGE_TOKENIZER_MAX_BYTES, tokenizer_digest,
                                    &tokenizer_bytes) ||
         memcmp(tokenizer_digest, manifest->tokenizer_sha256, sizeof(tokenizer_digest)) != 0 ||
         tokenizer_bytes == 0U)) {
        return false;
    }
    parsed.artifact_bytes = artifact_bytes;
    (void)memcpy(parsed.artifact_sha256, artifact_digest, sizeof(parsed.artifact_sha256));
    parsed.artifact_hash_verified = true;
    if (manifest->tokenizer_present) {
        parsed.tokenizer_bytes = tokenizer_bytes;
        (void)memcpy(parsed.tokenizer_sha256, tokenizer_digest, sizeof(parsed.tokenizer_sha256));
        parsed.tokenizer_hash_verified = true;
    }
    *evidence = parsed;
    return true;
}

companion_s3_local_model_target_backend_config_t
companion_s3_local_model_sd_backend_target_config(companion_s3_local_model_sd_backend_t *backend) {
    return (companion_s3_local_model_target_backend_config_t){
        .context = backend,
        .read_manifest = companion_s3_local_model_sd_backend_read_manifest,
        .read_activation_evidence = companion_s3_local_model_sd_backend_read_activation_evidence,
        .model_asset_max_bytes = backend != NULL ? backend->config.model_asset_max_bytes : 0U,
    };
}
