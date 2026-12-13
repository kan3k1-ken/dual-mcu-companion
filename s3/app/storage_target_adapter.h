#ifndef COMPANION_S3_STORAGE_TARGET_ADAPTER_H
#define COMPANION_S3_STORAGE_TARGET_ADAPTER_H

#include "storage_service.h"

#include <stdbool.h>
#include <stddef.h>

/*
 * REQ-S3STORAGE-1, REQ-S3MEMORY-1, REQ-AUDIT-2
 *
 * Owner: the S3 target composition root owns the adapter and its backend
 * context; storage_service owns policy state and committed metadata. The
 * adapter copies the callback table during initialization but does not retain
 * the backend-table object itself. Backend callbacks own no policy memory and
 * must not retain adapter, path, manifest, facts, or evidence pointers after
 * they return.
 *
 * Valid inputs: all public operations require an initialized adapter with a
 * non-NULL storage object. Mount requires a read_mount_facts callback; begin,
 * commit, abort, and recover require their corresponding callback only when a
 * physical operation is pending. Path capacity includes its NUL terminator.
 * Call context: task or host-test only, never an ISR. Calls are synchronous;
 * a production backend must provide its own bounded callback behavior.
 *
 * Return/error: policy rejection never invokes a write callback. A failed or
 * absent callback for a pending operation is ambiguous physical state, so the
 * adapter marks storage recovery-required and rejects further writes. Recovery
 * succeeds only after both backend confirmation and policy recovery. This
 * callback-only contract deliberately selects no ESP-IDF storage API, SPI
 * resource, GPIO, pin configuration, filesystem path, or media device.
 */
typedef bool (*companion_s3_storage_target_mount_facts_fn)(
    void *context, companion_s3_storage_mount_facts_t *facts);
typedef bool (*companion_s3_storage_target_begin_fn)(
    void *context, const char *path, size_t path_capacity,
    const companion_s3_storage_write_manifest_t *manifest);
typedef bool (*companion_s3_storage_target_write_fn)(void *context, const uint8_t *data,
                                                     size_t length);
typedef bool (*companion_s3_storage_target_commit_fn)(
    void *context, companion_s3_storage_commit_evidence_t *evidence);
typedef bool (*companion_s3_storage_target_abort_fn)(void *context);
typedef bool (*companion_s3_storage_target_recover_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_storage_target_mount_facts_fn read_mount_facts;
    companion_s3_storage_target_begin_fn begin_write;
    companion_s3_storage_target_write_fn write_chunk;
    companion_s3_storage_target_commit_fn commit_write;
    companion_s3_storage_target_abort_fn abort_write;
    companion_s3_storage_target_recover_fn recover;
} companion_s3_storage_target_backend_t;

typedef struct {
    companion_s3_storage_t *storage;
    companion_s3_storage_target_backend_t backend;
    uint32_t pending_bytes;
} companion_s3_storage_target_adapter_t;

void companion_s3_storage_target_adapter_init(companion_s3_storage_target_adapter_t *adapter,
                                              companion_s3_storage_t *storage,
                                              const companion_s3_storage_target_backend_t *backend);

companion_s3_storage_result_t
companion_s3_storage_target_adapter_mount(companion_s3_storage_target_adapter_t *adapter);

companion_s3_storage_result_t
companion_s3_storage_target_adapter_begin(companion_s3_storage_target_adapter_t *adapter,
                                          const char *path, size_t path_capacity,
                                          const companion_s3_storage_write_manifest_t *manifest);

companion_s3_storage_result_t
companion_s3_storage_target_adapter_write(companion_s3_storage_target_adapter_t *adapter,
                                          const uint8_t *data, size_t length);

companion_s3_storage_result_t
companion_s3_storage_target_adapter_commit(companion_s3_storage_target_adapter_t *adapter);

companion_s3_storage_result_t
companion_s3_storage_target_adapter_abort(companion_s3_storage_target_adapter_t *adapter);

companion_s3_storage_result_t
companion_s3_storage_target_adapter_recover(companion_s3_storage_target_adapter_t *adapter);

#endif
