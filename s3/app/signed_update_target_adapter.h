#ifndef COMPANION_S3_SIGNED_UPDATE_TARGET_ADAPTER_H
#define COMPANION_S3_SIGNED_UPDATE_TARGET_ADAPTER_H

#include "signed_update.h"

#include <stdbool.h>

typedef enum {
    COMPANION_S3_UPDATE_TARGET_IDLE = 0,
    COMPANION_S3_UPDATE_TARGET_STAGED,
    COMPANION_S3_UPDATE_TARGET_RECOVERY_REQUIRED
} companion_s3_signed_update_target_state_t;

typedef bool (*companion_s3_signed_update_stage_fn)(void *context,
                                                    const companion_update_manifest_t *manifest);
typedef bool (*companion_s3_signed_update_lifecycle_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_signed_update_stage_fn stage;
    companion_s3_signed_update_lifecycle_fn apply;
    companion_s3_signed_update_lifecycle_fn abort;
    companion_s3_signed_update_lifecycle_fn recover;
} companion_s3_signed_update_target_backend_t;

typedef struct {
    companion_s3_signed_update_target_backend_t backend;
    companion_s3_signed_update_target_state_t state;
} companion_s3_signed_update_target_adapter_t;

/*
 * Owner: S3 target composition task. The owner serializes calls and supplies
 * copied callback bindings for a future physical backend. The adapter first
 * applies signed_update admission, then exposes only stage, apply, abort and
 * recovery lifecycle transitions. It performs no flash, OTA, boot, reset,
 * network, allocation, blocking, GPIO, peripheral or pin operation.
 */
void companion_s3_signed_update_target_adapter_init(
    companion_s3_signed_update_target_adapter_t *adapter,
    const companion_s3_signed_update_target_backend_t *backend);

companion_update_result_t
companion_s3_signed_update_target_stage(companion_s3_signed_update_target_adapter_t *adapter,
                                        const companion_update_manifest_t *manifest);

companion_update_result_t
companion_s3_signed_update_target_apply(companion_s3_signed_update_target_adapter_t *adapter);

companion_update_result_t
companion_s3_signed_update_target_abort(companion_s3_signed_update_target_adapter_t *adapter);

companion_update_result_t
companion_s3_signed_update_target_recover(companion_s3_signed_update_target_adapter_t *adapter);

#endif
