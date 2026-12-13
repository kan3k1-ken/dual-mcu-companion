#ifndef COMPANION_COTA_RUNTIME_H
#define COMPANION_COTA_RUNTIME_H
#include "u5_cota_admit.h"
#include "u5_cota_health.h"
#include "u5_cota_install_owner.h"
#include "u5_cota_session_owner.h"
#include "u5_cota_trust_policy.h"
#include <stdatomic.h>

#define COMPANION_COTA_TX_SLOTS 4U
#define COMPANION_COTA_TX_TIMEOUT_MS 250U
#define COMPANION_COTA_PARTIAL_TIMEOUT_MS 500U
#define COMPANION_COTA_SNAPSHOT_PAYLOAD_BYTES 288U
/* U5DS v1: magic, version/diagnostic, swap type, image/admission/install
 * classifications, and transaction IDs; all multi-byte fields are LE. */
#define COMPANION_COTA_DURABLE_STATE_BYTES 28U
#define COMPANION_COTA_DECISION_ID_BYTES 32U
#define COMPANION_COTA_SOURCE_RETRY_MS 1000U
typedef struct companion_u5_cota_peer_facts_owner companion_u5_cota_peer_facts_owner_t;
typedef struct companion_u5_cota_snapshot companion_u5_cota_snapshot_t;
typedef enum {
    COMPANION_COTA_RNG_WAIT,
    COMPANION_COTA_RNG_WORD,
    COMPANION_COTA_RNG_FAILED
} companion_cota_rng_result_t;
typedef companion_cota_rng_result_t (*companion_cota_rng_word_fn)(void *, uint32_t *);
/* Start asynchronous send retaining the supplied stable bytes until complete.
 * False means nothing was started. Callback must not block or reenter poll. */
typedef bool (*companion_cota_tx_start_fn)(void *, const uint8_t *, size_t);

/* Runtime admission callbacks are all owned by the same serialized runtime
 * task. The policy, hash and workspace remain immutable for the lifetime of
 * the binding. No callback may wait for UART, allocate, install, or reenter
 * companion_cota_runtime_poll(). */
typedef bool (*companion_cota_admit_eligible_fn)(void *, const u5_cota_admit_selection_t *);
typedef bool (*companion_cota_admit_build_body_fn)(void *, const u5_cota_admit_selection_t *,
                                                   const companion_u5_cota_manifest_t *,
                                                   uint8_t body[U5_COTA_ADMIT_BODY_BYTES]);
typedef bool (*companion_cota_admit_publish_fn)(void *, const u5_cota_admit_selection_t *,
                                                const uint8_t *, size_t);
typedef void (*companion_cota_admit_abort_fn)(void *);
/* A target owner supplies a fresh, locally measured and durably reconciled
 * state. False leaves the request unavailable; the runtime never invents it. */
typedef bool (*companion_cota_snapshot_read_fn)(void *, uint32_t transaction, uint32_t now_ms,
                                                companion_u5_cota_snapshot_t *);
/* Only the existing transaction-zero SNAPSHOT error class is refined. The
 * callback may return the established peer error 2 (state mismatch) or 4
 * (unavailable); all other values fail closed to 4. */
typedef uint8_t (*companion_cota_snapshot_error_class_fn)(void *);
/* Authenticated operation 17 returns bounded durable-state classifications;
 * it never exposes record payloads or performs storage writes. */
typedef bool (*companion_cota_durable_state_read_fn)(void *, uint8_t *response, size_t capacity,
                                                     size_t *response_length);
/* A target owner must supply all eight fresh local facts. Unbound or incomplete
 * observations are unavailable; this callback never grants install authority. */
typedef bool (*companion_cota_health_read_fn)(void *, uint32_t transaction, uint32_t now_ms,
                                              companion_u5_cota_health_t *);
/* DECIDE is bound only after independently proving the local health window,
 * exact admitted/running pair and S3's durable decision in the current
 * session. The callback writes and rereads the exact CJD1 body; an admission
 * record or transport ACK alone must never satisfy it. */
typedef bool (*companion_cota_decision_prepare_fn)(
    void *, uint32_t transaction, uint32_t now_ms, const uint8_t proposed[U5_COTA_ADMIT_BODY_BYTES],
    uint8_t durable_readback[U5_COTA_ADMIT_BODY_BYTES]);
/* Zero means exact current rollback authority. This callback is called again
 * immediately before reset; missing independent facts remain unavailable. */
typedef companion_u5_cota_image_error_t (*companion_cota_rollback_prepare_fn)(
    void *, uint32_t transaction, uint32_t now_ms, const companion_u5_cota_image_identity_t *,
    uint8_t *state);
typedef bool (*companion_cota_trust_effect_allowed_fn)(void *, uint32_t now_ms);
/* The owner must authenticate this exact request and current peer/session;
 * a HELLO session ID, CRC or capsule signature alone is not peer proof. */
typedef bool (*companion_cota_trust_peer_authenticated_fn)(void *, const u5_cota_frame_t *,
                                                           uint32_t now_ms);
/* Production callback: context is the same serialized companion_cota_runtime_t.
 * Verifies exact pending V2 provenance through its session owner. */
bool companion_cota_runtime_trust_peer_authenticated(void *context, const u5_cota_frame_t *request,
                                                     uint32_t now_ms);
typedef struct {
    const companion_u5_cota_trust_storage_t *storage;
    companion_cota_trust_effect_allowed_fn effect_allowed;
    companion_cota_trust_peer_authenticated_fn peer_authenticated;
    void *context;
} companion_cota_runtime_trust_config_t;
typedef struct {
    const companion_u5_cota_policy_t *policy;
    companion_u5_cota_workspace_t *workspace;
    uint8_t policy_sha256[COMPANION_U5_COTA_HASH_BYTES];
    uint32_t policy_epoch;
    uint32_t deadline_ms;
    uint32_t read_timeout_ms;
    companion_cota_admit_eligible_fn eligible;
    companion_cota_admit_build_body_fn build_body;
    companion_cota_admit_publish_fn publish;
    companion_cota_admit_abort_fn abort;
    /* True when the target released a session-derived, pre-journal policy. */
    bool (*release_unpersisted)(void *);
    void *context;
} companion_cota_runtime_admit_config_t;

typedef bool (*companion_cota_source_ready_fn)(void *);
/* Only an exact current-session source SNAPSHOT and its original local RX
 * provenance may supply peer metadata. The target independently derives keys
 * from protected local trust and proves its measured confirmed local source.
 * A false result leaves ADMIT unavailable and has no durable side effects. */
typedef bool (*companion_cota_source_prepare_fn)(void *, const companion_u5_cota_snapshot_t *,
                                                 const u5_cota_snapshot_provenance_t *, uint32_t,
                                                 companion_cota_runtime_admit_config_t *);

typedef struct {
    uint8_t bytes[U5_COTA_MAX_FRAME_BYTES];
    size_t length;
} companion_cota_tx_slot_t;
typedef struct {
    u5_cota_session_owner_t owner;
    companion_cota_rng_word_fn random_word;
    companion_cota_tx_start_fn start_tx;
    void *context;
    companion_cota_tx_slot_t tx[COMPANION_COTA_TX_SLOTS];
    uint8_t nonce[U5_COTA_HELLO_NONCE_BYTES];
    size_t nonce_used;
    unsigned tx_head, tx_count;
    uint32_t tx_started_ms, partial_started_ms, entropy_started_ms;
    atomic_bool tx_complete;
    atomic_bool tx_fault;
    atomic_uint tx_start_success_count;
    atomic_uint tx_start_failure_count;
    atomic_uint tx_complete_count;
    atomic_uint tx_fault_count;
    atomic_uint last_admit_rejection;
    bool tx_active, partial_active, entropy_waiting, entropy_failed;
    u5_cota_admit_t admit;
    companion_u5_cota_install_owner_t install;
    companion_cota_runtime_admit_config_t admit_config;
    companion_cota_snapshot_read_fn snapshot_read;
    void *snapshot_context;
    companion_cota_snapshot_error_class_fn snapshot_error_class;
    companion_cota_durable_state_read_fn durable_state_read;
    void *durable_state_context;
    companion_cota_health_read_fn health_read;
    void *health_context;
    companion_cota_decision_prepare_fn decision_prepare;
    void *decision_context;
    companion_cota_rollback_prepare_fn rollback_prepare;
    void *rollback_context;
    companion_cota_runtime_trust_config_t trust_config;
    companion_u5_cota_image_identity_t rollback_identity;
    uint32_t rollback_transaction;
    uint8_t rollback_session[U5_COTA_SESSION_BYTES];
    companion_u5_cota_stream_t admit_stream;
    companion_u5_cota_manifest_t admit_manifest;
    uint8_t admit_chunk[512];
    uint8_t admit_snapshot[COMPANION_COTA_SNAPSHOT_PAYLOAD_BYTES];
    uint8_t route_request[U5_COTA_MAX_FRAME_BYTES];
    uint8_t route_body[U5_COTA_ADMIT_BODY_BYTES];
    size_t admit_chunk_length;
    size_t admit_snapshot_length;
    uint32_t admit_offset;
    uint32_t admit_now_ms;
    companion_u5_cota_peer_facts_owner_t *peer_facts;
    companion_cota_source_ready_fn source_ready;
    companion_cota_source_prepare_fn source_prepare;
    void *source_context;
    uint32_t source_retry_at_ms;
    bool source_requested, source_retry_wait;
    bool admit_stream_initialized, admit_manifest_ready, admit_read_pending,
        admit_snapshot_requested;
    bool admit_bound, snapshot_bound, health_bound, decision_bound, initialized, recovery;
    bool install_bound, install_admission_bound, install_reset_pending;
    bool install_probe_pending;
    bool install_probe_waiting_slot;
    uint32_t install_probe_since_ms;
    bool install_faulted, install_reset_attempted;
    bool rollback_bound, rollback_restricted, rollback_reset_pending, rollback_reset_attempted;
    /* Diagnostic only; never grants authority. Retained across session rearm. */
    uint32_t trust_observation;
    bool trust_bound;
} companion_cota_runtime_t;

/* Single runtime task caller, initialized once at drained startup boundary.
 * IRQ callbacks only publish atomic flags. No business/install authority. */
bool companion_cota_runtime_init(companion_cota_runtime_t *, companion_u5_s3_uart_adapter_t *,
                                 companion_cota_rng_word_fn, companion_cota_tx_start_fn, void *);
/* Bind the protected pair-record reader before the runtime accepts HELLO.
 * Missing or invalid local credentials leave the session unauthenticated and
 * state-changing operations unavailable. */
bool companion_cota_runtime_bind_pair_record(companion_cota_runtime_t *,
                                             u5_cota_pair_record_read_fn, void *context);
/* Bind one fixed-memory ADMIT worker before or between sessions. The caller
 * supplies actual policy, boot/source facts and durable publication callbacks;
 * missing callbacks are rejected rather than replaced with permissive stubs. */
bool companion_cota_runtime_bind_admit(companion_cota_runtime_t *,
                                       const companion_cota_runtime_admit_config_t *);
bool companion_cota_runtime_bind_source_policy(companion_cota_runtime_t *,
                                               companion_cota_source_ready_fn,
                                               companion_cota_source_prepare_fn, void *context);
bool companion_cota_runtime_bind_peer_facts(companion_cota_runtime_t *,
                                            companion_u5_cota_peer_facts_owner_t *);
bool companion_cota_runtime_bind_snapshot(companion_cota_runtime_t *,
                                          companion_cota_snapshot_read_fn, void *context);
bool companion_cota_runtime_bind_snapshot_error_class(companion_cota_runtime_t *,
                                                      companion_cota_snapshot_error_class_fn);
bool companion_cota_runtime_bind_durable_state(companion_cota_runtime_t *,
                                               companion_cota_durable_state_read_fn, void *context);
bool companion_cota_runtime_bind_health(companion_cota_runtime_t *, companion_cota_health_read_fn,
                                        void *context);
/* A link loss removes the binding; the target owner must establish fresh
 * session, pair and health facts before binding it again. */
bool companion_cota_runtime_bind_decision(companion_cota_runtime_t *,
                                          companion_cota_decision_prepare_fn, void *context);
/* Binds actual U5 Flash, power, safety, boot validation and trial callbacks.
 * The installer remains unavailable until the regular ADMIT worker has
 * published an exact matching CJD1 body and manifest. */
bool companion_cota_runtime_bind_install(companion_cota_runtime_t *,
                                         const companion_u5_cota_install_owner_config_t *);
bool companion_cota_runtime_bind_rollback(companion_cota_runtime_t *,
                                          companion_cota_rollback_prepare_fn, void *context);
/* Trust commits require protected storage, fresh local power/safety/idle and
 * authenticated request-bound peer proof. A missing peer owner keeps operations
 * unavailable without preventing the rest of the runtime from starting. */
bool companion_cota_runtime_bind_trust(companion_cota_runtime_t *,
                                       const companion_cota_runtime_trust_config_t *);
bool companion_cota_runtime_queue(companion_cota_runtime_t *, const uint8_t *, size_t);
/* Called on the runtime task. An established session also carries ordinary
 * application traffic; only recovery and active update work reserve it. */
bool companion_cota_runtime_application_available(const companion_cota_runtime_t *);
void companion_cota_runtime_tx_complete(companion_cota_runtime_t *);
void companion_cota_runtime_tx_fault(companion_cota_runtime_t *);
void companion_cota_runtime_poll(companion_cota_runtime_t *, uint32_t now_ms);
/* Existing runtime task only: drain already queued TX and observe TX faults,
 * without dispatching RX, storage, admission, install or reset operations.
 * Caller prevents new queue offers. True means no hardware/queued TX remains. */
bool companion_cota_runtime_drain_tx(companion_cota_runtime_t *, uint32_t now_ms);
void companion_cota_runtime_invalidate(companion_cota_runtime_t *);
/* Caller has aborted TX and RX, checked silence, reset parser/generation, and
 * reconciled durable state. Call while producer remains excluded, before RX
 * restart; never frees active DMA/IT buffer before hardware is stopped. */
bool companion_cota_runtime_recovered(companion_cota_runtime_t *);
#endif
