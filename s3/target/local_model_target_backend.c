#include "local_model_target_backend.h"

#include <stddef.h>
#include <string.h>

static companion_s3_local_model_target_backend_result_t
rejected(companion_s3_local_model_target_backend_reason_t reason,
         companion_s3_model_reason_t provider_reason) {
    return (companion_s3_local_model_target_backend_result_t){
        .accepted = false,
        .reason = reason,
        .provider_result = {.accepted = false, .reason = provider_reason},
    };
}

static companion_s3_local_model_target_backend_result_t accepted(void) {
    return (companion_s3_local_model_target_backend_result_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_OK,
        .provider_result = {.accepted = true, .reason = COMPANION_S3_MODEL_REASON_OK},
    };
}

bool companion_s3_local_model_target_backend_init(
    companion_s3_local_model_target_backend_t *backend,
    const companion_s3_local_model_target_backend_config_t *config) {
    if (backend == NULL) {
        return false;
    }
    (void)memset(backend, 0, sizeof(*backend));
    if (config != NULL) {
        backend->config = *config;
    }
    backend->initialized = true;
    return true;
}

companion_s3_local_model_target_backend_result_t
companion_s3_local_model_target_backend_load(companion_s3_local_model_target_backend_t *backend,
                                             companion_s3_local_model_provider_t *provider,
                                             const companion_s3_model_budget_t *budget) {
    companion_s3_model_manifest_t manifest;
    companion_s3_model_result_t result;

    if (backend == NULL || provider == NULL || !backend->initialized) {
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (backend->config.read_manifest == NULL || backend->config.model_asset_max_bytes == 0U) {
        companion_s3_local_model_provider_disable(provider);
        backend->staged = false;
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_UNBOUND,
                        COMPANION_S3_MODEL_REASON_PROVIDER_UNAVAILABLE);
    }
    (void)memset(&manifest, 0, sizeof(manifest));
    if (!backend->config.read_manifest(backend->config.context, &manifest)) {
        companion_s3_local_model_provider_disable(provider);
        backend->staged = false;
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_MANIFEST_READ_FAILED,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (manifest.flash_bytes > backend->config.model_asset_max_bytes) {
        companion_s3_local_model_provider_disable(provider);
        backend->staged = false;
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_MODEL_ASSET_LIMIT_EXCEEDED,
                        COMPANION_S3_MODEL_REASON_BUDGET_EXCEEDED);
    }
    result = companion_s3_local_model_provider_load(provider, &manifest, budget);
    if (!result.accepted) {
        backend->staged = false;
        return (companion_s3_local_model_target_backend_result_t){
            .accepted = false,
            .reason = COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_PROVIDER_REJECTED,
            .provider_result = result,
        };
    }
    backend->manifest = manifest;
    backend->staged = true;
    return accepted();
}

companion_s3_local_model_target_backend_result_t
companion_s3_local_model_target_backend_activate(companion_s3_local_model_target_backend_t *backend,
                                                 companion_s3_local_model_provider_t *provider) {
    companion_s3_model_activation_evidence_t evidence;
    companion_s3_model_result_t result;

    if (backend == NULL || provider == NULL || !backend->initialized) {
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_INVALID_INPUT);
    }
    if (!backend->staged) {
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_INVALID_INPUT,
                        COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_REQUIRED);
    }
    if (backend->config.read_activation_evidence == NULL) {
        companion_s3_local_model_provider_disable(provider);
        backend->staged = false;
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_UNBOUND,
                        COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_REQUIRED);
    }
    (void)memset(&evidence, 0, sizeof(evidence));
    if (!backend->config.read_activation_evidence(backend->config.context, &backend->manifest,
                                                  &evidence)) {
        companion_s3_local_model_provider_disable(provider);
        backend->staged = false;
        return rejected(COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_EVIDENCE_READ_FAILED,
                        COMPANION_S3_MODEL_REASON_ACTIVATION_EVIDENCE_INVALID);
    }
    result = companion_s3_local_model_provider_activate(provider, &evidence);
    if (!result.accepted) {
        return (companion_s3_local_model_target_backend_result_t){
            .accepted = false,
            .reason = COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_PROVIDER_REJECTED,
            .provider_result = result,
        };
    }
    return accepted();
}

companion_s3_local_model_target_backend_result_t
companion_s3_local_model_target_backend_prepare(companion_s3_local_model_target_backend_t *backend,
                                                companion_s3_local_model_provider_t *provider,
                                                const companion_s3_model_budget_t *budget) {
    companion_s3_local_model_target_backend_result_t result;

    result = companion_s3_local_model_target_backend_load(backend, provider, budget);
    if (!result.accepted) {
        return result;
    }
    return companion_s3_local_model_target_backend_activate(backend, provider);
}

void companion_s3_local_model_target_backend_reset(
    companion_s3_local_model_target_backend_t *backend,
    companion_s3_local_model_provider_t *provider) {
    if (provider != NULL) {
        companion_s3_local_model_provider_disable(provider);
    }
    if (backend != NULL) {
        backend->staged = false;
        (void)memset(&backend->manifest, 0, sizeof(backend->manifest));
    }
}
