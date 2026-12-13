#include "signed_update_target_adapter.h"

#include <stddef.h>
#include <string.h>

static companion_update_result_t rejected(companion_update_reason_t reason) {
    return (companion_update_result_t){.accepted = false, .reason = reason};
}

static companion_update_result_t accepted(void) {
    return (companion_update_result_t){.accepted = true, .reason = COMPANION_UPDATE_REASON_OK};
}

static companion_update_result_t
require_recovery(companion_s3_signed_update_target_adapter_t *adapter) {
    adapter->state = COMPANION_S3_UPDATE_TARGET_RECOVERY_REQUIRED;
    return rejected(COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING);
}

void companion_s3_signed_update_target_adapter_init(
    companion_s3_signed_update_target_adapter_t *adapter,
    const companion_s3_signed_update_target_backend_t *backend) {
    if (adapter == NULL) {
        return;
    }

    (void)memset(adapter, 0, sizeof(*adapter));
    if (backend != NULL) {
        adapter->backend = *backend;
    }
    adapter->state = COMPANION_S3_UPDATE_TARGET_IDLE;
}

companion_update_result_t
companion_s3_signed_update_target_stage(companion_s3_signed_update_target_adapter_t *adapter,
                                        const companion_update_manifest_t *manifest) {
    companion_update_result_t admission;

    if (adapter == NULL || manifest == NULL) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    if (adapter->state == COMPANION_S3_UPDATE_TARGET_RECOVERY_REQUIRED) {
        return rejected(COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING);
    }
    if (adapter->state != COMPANION_S3_UPDATE_TARGET_IDLE) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    admission = companion_update_validate(manifest);
    if (!admission.accepted) {
        return admission;
    }
    if (adapter->backend.stage == NULL ||
        !adapter->backend.stage(adapter->backend.context, manifest)) {
        return require_recovery(adapter);
    }
    adapter->state = COMPANION_S3_UPDATE_TARGET_STAGED;
    return accepted();
}

companion_update_result_t
companion_s3_signed_update_target_apply(companion_s3_signed_update_target_adapter_t *adapter) {
    if (adapter == NULL || adapter->state == COMPANION_S3_UPDATE_TARGET_RECOVERY_REQUIRED) {
        return rejected(COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING);
    }
    if (adapter->state != COMPANION_S3_UPDATE_TARGET_STAGED) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    if (adapter->backend.apply == NULL || !adapter->backend.apply(adapter->backend.context)) {
        return require_recovery(adapter);
    }
    adapter->state = COMPANION_S3_UPDATE_TARGET_IDLE;
    return accepted();
}

companion_update_result_t
companion_s3_signed_update_target_abort(companion_s3_signed_update_target_adapter_t *adapter) {
    if (adapter == NULL || adapter->state == COMPANION_S3_UPDATE_TARGET_RECOVERY_REQUIRED) {
        return rejected(COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING);
    }
    if (adapter->state != COMPANION_S3_UPDATE_TARGET_STAGED) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    if (adapter->backend.abort == NULL || !adapter->backend.abort(adapter->backend.context)) {
        return require_recovery(adapter);
    }
    adapter->state = COMPANION_S3_UPDATE_TARGET_IDLE;
    return accepted();
}

companion_update_result_t
companion_s3_signed_update_target_recover(companion_s3_signed_update_target_adapter_t *adapter) {
    if (adapter == NULL) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    if (adapter->state != COMPANION_S3_UPDATE_TARGET_RECOVERY_REQUIRED) {
        return rejected(COMPANION_UPDATE_REASON_INVALID_INPUT);
    }
    if (adapter->backend.recover == NULL || !adapter->backend.recover(adapter->backend.context)) {
        return rejected(COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING);
    }
    adapter->state = COMPANION_S3_UPDATE_TARGET_IDLE;
    return accepted();
}
