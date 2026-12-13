#ifndef COMPANION_S3_TARGET_RUNTIME_H
#define COMPANION_S3_TARGET_RUNTIME_H

#include "companion_contracts.h"
#include "lan_http_runtime.h"
#include "local_model_provider.h"
#include "local_voice_provider.h"
#include "local_voice_runtime_adapter.h"
#include "storage_service.h"
#include "storage_target_adapter.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_TARGET_STOPPED = 0,
    COMPANION_S3_TARGET_INITIALIZED,
    COMPANION_S3_TARGET_READY,
    COMPANION_S3_TARGET_DEGRADED
} companion_s3_target_state_t;

typedef enum {
    COMPANION_S3_TARGET_REASON_NONE = 0,
    COMPANION_S3_TARGET_REASON_INITIALIZED,
    COMPANION_S3_TARGET_REASON_STARTED,
    COMPANION_S3_TARGET_REASON_TICK,
    COMPANION_S3_TARGET_REASON_FORWARDED,
    COMPANION_S3_TARGET_REASON_COMPLETED,
    COMPANION_S3_TARGET_REASON_INVALID_ARGUMENT,
    COMPANION_S3_TARGET_REASON_INVALID_STATE,
    COMPANION_S3_TARGET_REASON_START_REJECTED,
    COMPANION_S3_TARGET_REASON_STOP_REJECTED,
    COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE,
    COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE,
    COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED,
    COMPANION_S3_TARGET_REASON_TRANSPORT_BUSY
} companion_s3_target_reason_t;

/* A queue adapter must distinguish an empty queue from an adapter failure so
 * shutdown never treats an unavailable queue as safely drained. TAKE_ERROR may
 * still return a nonzero request ID when ownership transferred before the
 * adapter reported its handoff failure; the runtime retains and retries that
 * release until the adapter acknowledges it. TAKE_BUSY is retryable only before
 * ownership transfer and must return zero frame length and request ID. */
typedef enum {
    COMPANION_S3_TARGET_TAKE_ERROR = 0,
    COMPANION_S3_TARGET_TAKE_EMPTY,
    COMPANION_S3_TARGET_TAKE_TAKEN,
    COMPANION_S3_TARGET_TAKE_BUSY
} companion_s3_target_take_result_t;

typedef enum {
    COMPANION_S3_TARGET_DECISION_READ_ERROR = 0,
    COMPANION_S3_TARGET_DECISION_READ_EMPTY,
    COMPANION_S3_TARGET_DECISION_READ_FRAME
} companion_s3_target_decision_read_result_t;

/* Application-facing copy of a U5 safety result. The UART wire type remains
 * private to the target adapter/implementation and is never owned by this
 * lifecycle boundary. */
typedef struct {
    uint32_t sequence;
    uint32_t request_id;
    bool accepted;
    companion_reason_t reason;
} companion_s3_target_decision_t;

typedef enum {
    COMPANION_S3_TARGET_INTENT_SOURCE_NONE = 0,
    COMPANION_S3_TARGET_INTENT_SOURCE_LAN,
    COMPANION_S3_TARGET_INTENT_SOURCE_ONLINE_AI,
    COMPANION_S3_TARGET_INTENT_SOURCE_OFFLINE_VOICE
} companion_s3_target_intent_source_t;

#define COMPANION_S3_TARGET_INJECTED_INTENT_CAPACITY 2U

typedef struct {
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t frame_length;
    uint32_t request_id;
    companion_s3_target_intent_source_t source;
} companion_s3_target_injected_intent_t;

typedef struct {
    bool valid;
    bool lan_started;
    companion_s3_connectivity_t connectivity;
    bool storage_mounted;
    bool storage_degraded;
    companion_s3_model_availability_t local_model_availability;
    companion_local_voice_availability_t local_voice_availability;
    companion_s3_local_voice_runtime_state_t local_voice_state;
    bool high_load_reserved;
    bool admission_quiesced;
    companion_s3_target_state_t target_state;
    companion_s3_target_reason_t reason;
} companion_s3_target_capability_snapshot_t;

/*
 * The target runtime owns lifecycle ordering, not hardware drivers. Adapters
 * are deliberately callback-shaped so a future ESP-IDF task can bind Wi-Fi,
 * UART and the LAN queue without making those facts part of the host contract.
 * A missing or failing transport callback is a fail-closed condition.
 */
typedef bool (*companion_s3_target_start_lan_fn)(void *context,
                                                 companion_s3_lan_http_runtime_t *lan_runtime);
/* Optional failed-start probe; absence conservatively requires cleanup. */
typedef bool (*companion_s3_target_is_lan_attached_fn)(void *context);
typedef bool (*companion_s3_target_begin_stop_lan_fn)(void *context);
typedef bool (*companion_s3_target_stop_lan_fn)(void *context);
typedef bool (*companion_s3_target_read_connectivity_fn)(void *context,
                                                         companion_s3_connectivity_t *connectivity);
typedef companion_s3_target_take_result_t (*companion_s3_target_take_intent_fn)(
    void *context, uint8_t *frame, size_t frame_capacity, size_t *frame_length,
    uint32_t *request_id);
typedef companion_s3_target_decision_read_result_t (*companion_s3_target_read_decision_fn)(
    void *context, uint8_t *frame, size_t frame_capacity, size_t *frame_length);
typedef bool (*companion_s3_target_publish_decision_fn)(
    void *context, uint32_t request_id, const companion_s3_target_decision_t *decision);
/* Cancels every still-queued item without touching a request already taken by downstream.
 * Required when read_connectivity is configured so a revoked snapshot cannot
 * leave stale queued work for a later admission step. */
typedef bool (*companion_s3_target_cancel_queued_intents_fn)(void *context);
typedef bool (*companion_s3_target_complete_intent_fn)(void *context, uint32_t request_id);
typedef bool (*companion_s3_target_forward_intent_fn)(void *context, const uint8_t *frame,
                                                      size_t frame_length, uint32_t request_id);
typedef bool (*companion_s3_target_read_storage_facts_fn)(
    void *context, companion_s3_storage_mount_facts_t *facts);
typedef bool (*companion_s3_target_begin_storage_write_fn)(
    void *context, const char *path, size_t path_capacity,
    const companion_s3_storage_write_manifest_t *manifest);
typedef bool (*companion_s3_target_write_storage_chunk_fn)(void *context, const uint8_t *data,
                                                           size_t length);
typedef bool (*companion_s3_target_commit_storage_write_fn)(
    void *context, companion_s3_storage_commit_evidence_t *evidence);
typedef bool (*companion_s3_target_abort_storage_write_fn)(void *context);
typedef bool (*companion_s3_target_recover_storage_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_target_start_lan_fn start_lan;
    companion_s3_target_is_lan_attached_fn is_lan_attached;
    companion_s3_target_begin_stop_lan_fn begin_stop_lan;
    companion_s3_target_stop_lan_fn stop_lan;
    companion_s3_target_read_connectivity_fn read_connectivity;
    companion_s3_target_take_intent_fn take_intent;
    companion_s3_target_read_decision_fn read_decision;
    companion_s3_target_publish_decision_fn publish_decision;
    companion_s3_target_cancel_queued_intents_fn cancel_queued_intents;
    companion_s3_target_complete_intent_fn complete_intent;
    companion_s3_target_forward_intent_fn forward_intent;
    companion_s3_target_read_storage_facts_fn read_storage_facts;
    companion_s3_target_begin_storage_write_fn begin_storage_write;
    companion_s3_target_write_storage_chunk_fn write_storage_chunk;
    companion_s3_target_commit_storage_write_fn commit_storage_write;
    companion_s3_target_abort_storage_write_fn abort_storage_write;
    companion_s3_target_recover_storage_fn recover_storage;
} companion_s3_target_runtime_config_t;

typedef struct {
    companion_s3_target_runtime_config_t config;
    companion_s3_target_state_t state;
    companion_s3_target_reason_t last_reason;
    companion_s3_agent_state_t agent;
    companion_s3_scheduler_state_t scheduler;
    companion_s3_local_model_provider_t local_model;
    companion_local_voice_provider_t local_voice;
    companion_s3_local_voice_runtime_adapter_t local_voice_runtime;
    companion_s3_storage_t storage;
    companion_s3_storage_target_adapter_t storage_adapter;
    companion_s3_lan_http_runtime_t lan;
    bool initialized;
    bool lan_started;
    /* True after start_lan is entered and until the adapter is detached. */
    bool lan_start_attempted;
    /* True after LAN admission closes and until the adapter fully stops. */
    bool lan_stopping;
    uint32_t step_count;
    uint32_t rejected_intent_count;
    uint32_t in_flight_request_id;
    uint32_t in_flight_sequence;
    companion_s3_target_intent_source_t in_flight_source;
    companion_s3_target_injected_intent_t
        injected_intents[COMPANION_S3_TARGET_INJECTED_INTENT_CAPACITY];
    uint8_t injected_head;
    uint8_t injected_count;
    companion_s3_target_decision_t last_decision;
    bool has_last_decision;
    uint32_t invalid_decision_count;
    /* Retain a taken queued reservation until completion acknowledges it. */
    uint32_t pending_release_request_id;
} companion_s3_target_runtime_t;

/* Initializes every provider in a fail-closed state before any target adapter starts.
 * A connectivity reader must be paired with cancel_queued_intents. */
bool companion_s3_target_runtime_init(companion_s3_target_runtime_t *runtime,
                                      const companion_s3_target_runtime_config_t *config);

/* Local maintenance is independent of ONLINE admission. Requires a completed
 * runtime step, known connectivity, no pending ownership or high-load work,
 * and no runtime fault; the caller must independently enforce freshness. */
bool companion_s3_target_runtime_maintenance_idle(const companion_s3_target_runtime_t *runtime);

/* Starts only the declared LAN adapter; it never configures pins or networking itself. */
bool companion_s3_target_runtime_start(companion_s3_target_runtime_t *runtime);

/* Mounts storage only through explicitly supplied callback facts. A missing
 * backend leaves the policy unmounted and performs no physical operation. */
bool companion_s3_target_runtime_mount_storage(companion_s3_target_runtime_t *runtime);

/* Writes one bounded chunk through the storage policy and target backend. */
bool companion_s3_target_runtime_write_storage(companion_s3_target_runtime_t *runtime,
                                               const uint8_t *data, size_t length);

/* Builds a read-only, sanitized capability snapshot from runtime-owned state. */
bool companion_s3_target_runtime_capability_snapshot(
    const companion_s3_target_runtime_t *runtime,
    companion_s3_target_capability_snapshot_t *snapshot);

/* Executes one nonblocking lifecycle/queue step owned by the S3 service task.
 * A failed or non-online connectivity snapshot invalidates admission before
 * returning. It does not forward speculative work; queued items are cancelled
 * even when another request is in flight, and any remaining LAN-owned staged
 * reservation is released when no request is in flight. */
bool companion_s3_target_runtime_step(companion_s3_target_runtime_t *runtime);

/* Registers one already encoded high-level action from an S3-local source.
 * The frame is decoded and copied; it is not written to UART here. The owning
 * target-runtime step is the sole forwarding path and correlates its U5
 * decision before releasing the source slot. Observation frames are excluded.
 */
bool companion_s3_target_runtime_submit_intent(companion_s3_target_runtime_t *runtime,
                                               companion_s3_target_intent_source_t source,
                                               const uint8_t *frame, size_t frame_length,
                                               uint32_t request_id);

/* Completes a forwarded intent after the downstream transport/decision path returns. */
bool companion_s3_target_runtime_complete_intent(companion_s3_target_runtime_t *runtime,
                                                 uint32_t request_id, bool transport_succeeded);

/* Stops the LAN adapter and releases any queued reservation; idempotent when stopped. */
bool companion_s3_target_runtime_stop(companion_s3_target_runtime_t *runtime);

#endif
