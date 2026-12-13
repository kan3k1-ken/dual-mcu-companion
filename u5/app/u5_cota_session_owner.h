#ifndef COMPANION_U5_COTA_SESSION_OWNER_H
#define COMPANION_U5_COTA_SESSION_OWNER_H
#include <stdatomic.h>
#include "u5_cota_hello.h"
#include "u5_cota_reader.h"
#include "u5_s3_uart_adapter.h"

typedef bool (*u5_cota_owner_send_fn)(void *, const uint8_t *, size_t);
typedef struct {
    uint8_t pair_key[32];
    uint32_t generation;
    uint8_t s3_mac[6];
    uint8_t u5_uid[12];
} u5_cota_pair_record_t;
typedef bool (*u5_cota_pair_record_read_fn)(void *, u5_cota_pair_record_t *);
typedef enum {
    U5_COTA_OWNER_HELLO,
    U5_COTA_OWNER_ACTIVE,
    U5_COTA_OWNER_RECOVERY
} u5_cota_owner_state_t;
typedef enum {
    U5_COTA_SNAPSHOT_IDLE = 0,
    U5_COTA_SNAPSHOT_WAIT,
    U5_COTA_SNAPSHOT_READY,
    U5_COTA_SNAPSHOT_ERROR
} u5_cota_snapshot_state_t;
typedef struct {
    uint8_t session[U5_COTA_SESSION_BYTES];
    uint32_t request_sequence;
    uint32_t received_at_ms;
} u5_cota_snapshot_provenance_t;
typedef struct {
    companion_u5_s3_uart_adapter_t *uart;
    u5_cota_entropy_fn entropy;
    u5_cota_owner_send_fn send;
    u5_cota_pair_record_read_fn pair_record_read;
    void *pair_record_context;
    void *context;
    u5_cota_hello_state_t hello;
    u5_cota_request_window_t incoming;
    u5_cota_tx_window_t outgoing;
    u5_cota_reader_t reader;
    uint8_t hello_request[U5_COTA_HELLO_REQUEST_BYTES];
    uint8_t hello_response[U5_COTA_HELLO_RESPONSE_BYTES];
    size_t hello_response_length;
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES];
    uint8_t snapshot_response[U5_COTA_MAX_FRAME_BYTES];
    uint8_t authenticated_session[U5_COTA_SESSION_BYTES];
    uint8_t key_s3_to_u5[32];
    uint8_t key_u5_to_s3[32];
    uint8_t pair_auth_s3_nonce[16];
    uint8_t pair_auth_u5_nonce[16];
    uint8_t pair_auth_key[32];
    uint32_t pair_auth_generation;
    uint8_t pair_auth_s3_mac[6];
    uint8_t pair_auth_u5_uid[12];
    uint8_t pair_auth_cpa_request[96];
    uint8_t pair_auth_cpa_response[96];
    uint8_t pair_auth_cpc_request[96];
    uint8_t pair_auth_cpd_response[96];
    size_t pair_auth_cpa_request_length;
    size_t pair_auth_cpa_response_length;
    size_t pair_auth_cpc_request_length;
    size_t pair_auth_cpd_response_length;
    size_t snapshot_response_length;
    uint32_t snapshot_transaction;
    uint32_t snapshot_request_sequence;
    uint32_t snapshot_received_at_ms;
    uint32_t generation;
    atomic_uint complete_frame_count;
    atomic_uint hello_accepted_count;
    uint8_t snapshot_error;
    uint8_t pair_auth_stage;
    bool delivered;
    bool pair_authenticated;
    bool pair_record_bound;
    u5_cota_snapshot_state_t snapshot_state;
    u5_cota_owner_state_t state;
} u5_cota_session_owner_t;

/* Startup only, zero-initialized storage; never reinitialize a live owner.
 * One runtime task owns this and UART drain/TX; callbacks cannot reenter or
 * mutate arguments. Genuine local RNG required. Enable only at drained boundary.
 * No task, heap, second reader, business authorization or hardware reset. */
bool u5_cota_session_owner_init(u5_cota_session_owner_t *owner,
                                companion_u5_s3_uart_adapter_t *uart, u5_cota_entropy_fn entropy,
                                u5_cota_owner_send_fn send, void *context);
void u5_cota_session_owner_invalidate(u5_cota_session_owner_t *owner);
/* Explicit owner-only rearm AFTER physical drain/parser reset and durable
 * reconciliation. This does not perform either action. Prior challenge retained
 * to reject stale HELLO. Never clears durable trial/binding/confirmation state. */
bool u5_cota_session_owner_rearm(u5_cota_session_owner_t *owner);
/* Bind a local, protected pair-record reader before the first HELLO. Missing
 * or invalid records keep all authenticated operation dispatch unavailable. */
bool u5_cota_session_owner_bind_pair_record(u5_cota_session_owner_t *owner,
                                            u5_cota_pair_record_read_fn read_record, void *context);
bool u5_cota_session_owner_enable_pair_auth(u5_cota_session_owner_t *owner,
                                            const uint8_t session[U5_COTA_SESSION_BYTES],
                                            const uint8_t key_s3_to_u5[32],
                                            const uint8_t key_u5_to_s3[32]);
bool u5_cota_session_owner_session(const u5_cota_session_owner_t *owner,
                                   uint8_t session[U5_COTA_SESSION_BYTES]);
bool u5_cota_session_owner_decode(const u5_cota_session_owner_t *owner, const uint8_t *wire,
                                  size_t length, u5_cota_frame_t *frame);
/* Proves the exact delivered, still-pending incoming V2 request under the current
 * mutually authenticated session and intact UART generation. Rechecks its tag
 * and complete decoded identity/payload; a session Boolean alone is insufficient.
 * No business authorization, storage effect or response consumption. */
bool u5_cota_session_owner_request_authenticated(u5_cota_session_owner_t *owner,
                                                 const u5_cota_frame_t *request);
/* Drain at most 256 buffered UART bytes and dispatch at most one frame. Caller
 * services actual DMA producer first. Generation checked before/after dispatch.
 * Reader replies route here; business requests remain pending for take/respond. */
bool u5_cota_session_owner_poll(u5_cota_session_owner_t *owner, uint32_t now_ms);
/* Local owner supplies one reconciled immutable package selection per session.
 * Repeating the identical selection is idempotent; changing it requires session
 * invalidation/reconciliation. This permits reads only, never admission/Flash.
 * All calls share the existing UART task. poll drives at most one read send per
 * call; no synchronous wait, second receive owner, or external reader_next. */
bool u5_cota_session_owner_select_read(u5_cota_session_owner_t *owner, uint32_t transaction,
                                       const uint8_t hash[32], uint32_t bytes);
bool u5_cota_session_owner_read_start(u5_cota_session_owner_t *owner, uint32_t offset, size_t count,
                                      uint32_t timeout_ms);
bool u5_cota_session_owner_read_take(u5_cota_session_owner_t *owner, uint8_t *out, size_t capacity);
/* One typed reverse SNAPSHOT request shares the existing outbound sequence and
 * UART owner. It is permitted only between package reads and retains the exact
 * matched response for duplicate suppression. Transaction zero is read-only
 * source preflight; its payload must never create admission or install facts. */
bool u5_cota_session_owner_snapshot_start(u5_cota_session_owner_t *owner, uint32_t transaction,
                                          uint32_t timeout_ms);
bool u5_cota_session_owner_snapshot_take(u5_cota_session_owner_t *owner, uint32_t transaction,
                                         uint8_t *out, size_t capacity, size_t *length);
/* Like snapshot_take, but atomically exports the exact matched request
 * sequence, established session and original local RX time. A later polling
 * time or remote payload timestamp must never be substituted for RX time. */
bool u5_cota_session_owner_snapshot_take_provenance(u5_cota_session_owner_t *owner,
                                                    uint32_t transaction, uint8_t *out,
                                                    size_t capacity, size_t *length,
                                                    u5_cota_snapshot_provenance_t *provenance);
bool u5_cota_session_owner_snapshot_reject_take(u5_cota_session_owner_t *owner,
                                                uint32_t transaction, uint8_t *reason);
bool u5_cota_session_owner_take(u5_cota_session_owner_t *owner, uint8_t *wire, size_t capacity,
                                size_t *length);
/* Exact take copy required; payload and durable effects must be validated by
 * business handler. flags 1/3 only; response copied for replay before send. */
bool u5_cota_session_owner_respond(u5_cota_session_owner_t *owner, const uint8_t *request,
                                   size_t request_length, uint8_t flags, const uint8_t *payload,
                                   size_t length);
#endif
