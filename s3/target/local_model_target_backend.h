#ifndef COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_H
#define COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_H

#include "local_model_provider.h"

#include <stdbool.h>

/* The target adapter supplies facts obtained from a reviewed storage/hash
 * implementation. This boundary performs no filesystem, SD, crypto or ESP-IDF
 * calls itself, so it remains usable by host tests and cannot infer hardware. */
typedef bool (*companion_s3_local_model_read_manifest_fn)(void *context,
                                                          companion_s3_model_manifest_t *manifest);
typedef bool (*companion_s3_local_model_read_activation_evidence_fn)(
    void *context, const companion_s3_model_manifest_t *manifest,
    companion_s3_model_activation_evidence_t *evidence);

typedef struct {
    void *context;
    companion_s3_local_model_read_manifest_fn read_manifest;
    companion_s3_local_model_read_activation_evidence_fn read_activation_evidence;
    /* Immutable policy limit for one microSD-hosted language-model artifact.
     * This is deliberately distinct from the internal ESP-SR model partition
     * and from total board flash. It must bound a manifest before provider
     * activation or inference asset binding. */
    uint32_t model_asset_max_bytes;
} companion_s3_local_model_target_backend_config_t;

typedef enum {
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_OK = 0,
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_INVALID_INPUT,
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_UNBOUND,
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_MANIFEST_READ_FAILED,
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_MODEL_ASSET_LIMIT_EXCEEDED,
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_EVIDENCE_READ_FAILED,
    COMPANION_S3_LOCAL_MODEL_TARGET_BACKEND_PROVIDER_REJECTED
} companion_s3_local_model_target_backend_reason_t;

typedef struct {
    bool accepted;
    companion_s3_local_model_target_backend_reason_t reason;
    companion_s3_model_result_t provider_result;
} companion_s3_local_model_target_backend_result_t;

typedef struct {
    companion_s3_local_model_target_backend_config_t config;
    companion_s3_model_manifest_t manifest;
    bool initialized;
    bool staged;
} companion_s3_local_model_target_backend_t;

bool companion_s3_local_model_target_backend_init(
    companion_s3_local_model_target_backend_t *backend,
    const companion_s3_local_model_target_backend_config_t *config);

/* Stages metadata only; the provider remains unavailable until activate. */
companion_s3_local_model_target_backend_result_t
companion_s3_local_model_target_backend_load(companion_s3_local_model_target_backend_t *backend,
                                             companion_s3_local_model_provider_t *provider,
                                             const companion_s3_model_budget_t *budget);

/* Binds independently read hash/size/approval/benchmark evidence. */
companion_s3_local_model_target_backend_result_t
companion_s3_local_model_target_backend_activate(companion_s3_local_model_target_backend_t *backend,
                                                 companion_s3_local_model_provider_t *provider);

/* Performs load followed by activation, preserving the unavailable state on
 * either failure. */
companion_s3_local_model_target_backend_result_t
companion_s3_local_model_target_backend_prepare(companion_s3_local_model_target_backend_t *backend,
                                                companion_s3_local_model_provider_t *provider,
                                                const companion_s3_model_budget_t *budget);

/* Disables the provider and drops staged target metadata. */
void companion_s3_local_model_target_backend_reset(
    companion_s3_local_model_target_backend_t *backend,
    companion_s3_local_model_provider_t *provider);

#endif
