#include "storage_target_adapter.h"

#include <string.h>

static companion_s3_storage_result_t rejected(companion_s3_storage_reason_t reason) {
    return (companion_s3_storage_result_t){.accepted = false, .reason = reason};
}

static companion_s3_storage_result_t accepted(void) {
    return (companion_s3_storage_result_t){.accepted = true,
                                           .reason = COMPANION_S3_STORAGE_REASON_OK};
}

static companion_s3_storage_result_t
require_recovery(companion_s3_storage_target_adapter_t *adapter) {
    if (adapter != NULL && adapter->storage != NULL) {
        /* Do the best bounded physical cleanup while the pending transaction
         * is still
         * visible. The policy transition below deliberately clears
         * it, so a later caller
         * cannot safely discover a partial file. */
        if (companion_s3_storage_has_pending(adapter->storage) &&
            adapter->backend.abort_write != NULL) {
            (void)adapter->backend.abort_write(adapter->backend.context);
        }
        adapter->pending_bytes = 0U;
        (void)companion_s3_storage_mark_recovery_required(adapter->storage);
    }
    return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED);
}

void companion_s3_storage_target_adapter_init(
    companion_s3_storage_target_adapter_t *adapter, companion_s3_storage_t *storage,
    const companion_s3_storage_target_backend_t *backend) {
    if (adapter == NULL) {
        return;
    }
    (void)memset(adapter, 0, sizeof(*adapter));
    adapter->storage = storage;
    if (backend != NULL) {
        adapter->backend = *backend;
    }
}

companion_s3_storage_result_t
companion_s3_storage_target_adapter_mount(companion_s3_storage_target_adapter_t *adapter) {
    companion_s3_storage_mount_facts_t facts;

    if (adapter == NULL || adapter->storage == NULL || adapter->backend.read_mount_facts == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_MOUNT_REJECTED);
    }
    (void)memset(&facts, 0, sizeof(facts));
    if (!adapter->backend.read_mount_facts(adapter->backend.context, &facts)) {
        return rejected(COMPANION_S3_STORAGE_REASON_MOUNT_REJECTED);
    }
    return companion_s3_storage_mount(adapter->storage, &facts);
}

companion_s3_storage_result_t
companion_s3_storage_target_adapter_begin(companion_s3_storage_target_adapter_t *adapter,
                                          const char *path, size_t path_capacity,
                                          const companion_s3_storage_write_manifest_t *manifest) {
    companion_s3_storage_result_t result;

    if (adapter == NULL || adapter->storage == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    result = companion_s3_storage_begin(adapter->storage, path, path_capacity, manifest);
    if (!result.accepted) {
        return result;
    }
    if (adapter->backend.begin_write == NULL ||
        !adapter->backend.begin_write(adapter->backend.context, path, path_capacity, manifest)) {
        return require_recovery(adapter);
    }
    adapter->pending_bytes = 0U;
    return accepted();
}

companion_s3_storage_result_t
companion_s3_storage_target_adapter_write(companion_s3_storage_target_adapter_t *adapter,
                                          const uint8_t *data, size_t length) {
    uint32_t remaining;

    if (adapter == NULL || adapter->storage == NULL || data == NULL || length == 0U) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!companion_s3_storage_has_pending(adapter->storage)) {
        return rejected(COMPANION_S3_STORAGE_REASON_NO_PENDING);
    }
    if (adapter->pending_bytes > adapter->storage->pending_record.byte_count) {
        return require_recovery(adapter);
    }
    remaining = adapter->storage->pending_record.byte_count - adapter->pending_bytes;
    if (length > (size_t)remaining) {
        return rejected(COMPANION_S3_STORAGE_REASON_SIZE_REJECTED);
    }
    if (adapter->backend.write_chunk == NULL ||
        !adapter->backend.write_chunk(adapter->backend.context, data, length)) {
        return require_recovery(adapter);
    }
    adapter->pending_bytes += (uint32_t)length;
    return accepted();
}

companion_s3_storage_result_t
companion_s3_storage_target_adapter_commit(companion_s3_storage_target_adapter_t *adapter) {
    companion_s3_storage_commit_evidence_t evidence;
    companion_s3_storage_result_t result;

    if (adapter == NULL || adapter->storage == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!companion_s3_storage_has_pending(adapter->storage)) {
        (void)memset(&evidence, 0, sizeof(evidence));
        return companion_s3_storage_commit(adapter->storage, &evidence);
    }
    if (adapter->backend.commit_write == NULL) {
        return require_recovery(adapter);
    }
    (void)memset(&evidence, 0, sizeof(evidence));
    if (!adapter->backend.commit_write(adapter->backend.context, &evidence)) {
        return require_recovery(adapter);
    }
    result = companion_s3_storage_commit(adapter->storage, &evidence);
    if (!result.accepted) {
        return require_recovery(adapter);
    }
    adapter->pending_bytes = 0U;
    return result;
}

companion_s3_storage_result_t
companion_s3_storage_target_adapter_abort(companion_s3_storage_target_adapter_t *adapter) {
    companion_s3_storage_result_t result;

    if (adapter == NULL || adapter->storage == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!companion_s3_storage_has_pending(adapter->storage)) {
        return companion_s3_storage_abort(adapter->storage);
    }
    if (adapter->backend.abort_write == NULL ||
        !adapter->backend.abort_write(adapter->backend.context)) {
        return require_recovery(adapter);
    }
    result = companion_s3_storage_abort(adapter->storage);
    adapter->pending_bytes = 0U;
    return result.accepted ? result : require_recovery(adapter);
}

companion_s3_storage_result_t
companion_s3_storage_target_adapter_recover(companion_s3_storage_target_adapter_t *adapter) {
    companion_s3_storage_result_t result;

    if (adapter == NULL || adapter->storage == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (adapter->backend.recover == NULL || !adapter->backend.recover(adapter->backend.context)) {
        return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_FAILED);
    }
    result = companion_s3_storage_recover(adapter->storage, true);
    adapter->pending_bytes = 0U;
    return result.accepted ? result : rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_FAILED);
}
