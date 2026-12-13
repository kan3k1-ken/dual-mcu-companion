#ifndef COMPANION_S3_COTA_SESSION_OWNER_H
#define COMPANION_S3_COTA_SESSION_OWNER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "s3_cota_link.h"
#include "s3_cota_pair_auth.h"

#define COMPANION_S3_COTA_HELLO_TIMEOUT_MS (1000U)
#define COMPANION_S3_COTA_HELLO_ATTEMPTS (4U)

typedef bool (*companion_s3_cota_entropy_fn)(void *context, uint8_t *bytes, size_t length);
typedef bool (*companion_s3_cota_clock_fn)(void *context, uint32_t *now_ms);
typedef bool (*companion_s3_cota_derive_session_fn)(void *context, const uint8_t s3_nonce[16],
                                                    const uint8_t u5_nonce[16],
                                                    uint8_t session[16]);
typedef bool (*companion_s3_cota_send_fn)(void *context, const uint8_t *wire, size_t length);

typedef enum {
    COMPANION_S3_COTA_SESSION_IDLE = 0,
    COMPANION_S3_COTA_SESSION_WAIT_RESPONSE,
    COMPANION_S3_COTA_SESSION_ESTABLISHED,
    COMPANION_S3_COTA_SESSION_RECOVERY,
    COMPANION_S3_COTA_SESSION_WAIT_OPERATION,
    COMPANION_S3_COTA_SESSION_RESPONSE_READY
} companion_s3_cota_session_state_t;

typedef struct {
    companion_s3_cota_entropy_fn entropy;
    companion_s3_cota_clock_fn clock;
    companion_s3_cota_derive_session_fn derive_session;
    companion_s3_cota_send_fn send;
    const s3_cota_pair_record_t *pair_record;
    void *context;
    uint32_t timeout_ms;
} companion_s3_cota_session_config_t;

typedef struct {
    companion_s3_cota_session_config_t config;
    uint8_t s3_nonce[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t u5_nonce[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t auth_nonce_s3[16];
    uint8_t auth_nonce_u5[16];
    uint8_t auth_pending_session[16];
    uint8_t auth_tx_key[32];
    uint8_t auth_rx_key[32];
    uint8_t auth_peer_proof[32];
    uint8_t request[COMPANION_S3_COTA_FRAME_BYTES];
    size_t request_length;
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    size_t response_length;
    uint32_t next_sequence;
    uint8_t incoming_request[COMPANION_S3_COTA_FRAME_BYTES];
    uint8_t incoming_response[COMPANION_S3_COTA_FRAME_BYTES];
    size_t incoming_length, incoming_response_length;
    uint32_t incoming_next_sequence;
    bool incoming_pending, incoming_delivered;
    uint32_t operation_timeout_ms;
    uint32_t sent_at_ms;
    uint8_t attempts;
    uint8_t auth_step;
    bool authenticated;
    bool legacy_session;
    companion_s3_cota_session_state_t state;
    bool initialized;
} companion_s3_cota_session_owner_t;

/* All callbacks run in the serialized application owner context. No callback
 * may allocate, read UART directly, or mutate this owner. */
bool companion_s3_cota_session_owner_init(companion_s3_cota_session_owner_t *owner,
                                          const companion_s3_cota_session_config_t *config);

/* Starts a fresh S3-initiated HELLO. The exact request is retained for up to
 * three retries; a failed write enters recovery because a partial UART write
 * cannot be distinguished from a complete peer receive. */
bool companion_s3_cota_session_owner_begin(companion_s3_cota_session_owner_t *owner);

/* Submit one operation on an established session. Payload schema, transaction
 * authorization and durable effects belong to the caller, never this framing
 * API. Request bytes are copied before return. A pending/unconsumed response
 * blocks another submission. Timeout is bounded to INT32_MAX; four total sends.
 * Arguments must not alias owner storage. No callback may reenter this owner. */
bool companion_s3_cota_session_owner_request(companion_s3_cota_session_owner_t *owner,
                                             uint8_t operation, uint32_t transaction,
                                             const uint8_t *payload, size_t payload_length,
                                             uint32_t timeout_ms);

/* Copy the exact validated response frame (including error flag) to caller
 * storage. Insufficient capacity leaves it available. Caller must validate the
 * payload and error before treating it as a business result; transport is not
 * durable commit or signature evidence. Arguments must not alias owner. */
bool companion_s3_cota_session_owner_take_response(companion_s3_cota_session_owner_t *owner,
                                                   uint8_t *wire, size_t capacity, size_t *length);

/* Independent reverse-direction dispatch. Take copies one request exactly once;
 * a short destination leaves it available. Caller must validate its payload and
 * current authorization before any side effect. A pending request cannot be
 * displaced by another request. No worker/ISR use or alias with owner buffers. */
bool companion_s3_cota_session_owner_take_request(companion_s3_cota_session_owner_t *owner,
                                                  uint8_t *wire, size_t capacity, size_t *length);

/* Complete only the exact request copied by take_request, including its session.
 * Response flags are 1 (success) or 3 (error). Copies response bytes for exact
 * replay before sending. Failed/uncertain send invalidates the session; a new
 * handshake must reconcile any durable side effect, never execute it blindly.
 * Transport success alone is not durable/authorized operation completion. */
bool companion_s3_cota_session_owner_respond(companion_s3_cota_session_owner_t *owner,
                                             const uint8_t *request, size_t request_length,
                                             uint8_t flags, const uint8_t *payload,
                                             size_t payload_length);

/* Polls the local clock and retries the exact retained HELLO or operation. */
bool companion_s3_cota_session_owner_poll(companion_s3_cota_session_owner_t *owner);

/* Delivers one CRC-validated frame taken by the shared UART multiplexer. Only
 * the exact pending HELLO response can establish a session. Operation replies
 * must match all request identifiers; exact last-response duplicates are ignored.
 * Non-HELLO requests use independent sequence/replay state during any established
 * outgoing state. Business handlers retrieve them via take_request. */
bool companion_s3_cota_session_owner_receive(companion_s3_cota_session_owner_t *owner,
                                             const uint8_t *wire, size_t length);

/* UART loss, parser overflow, or an uncertain write invalidates the session
 * and requires a fresh HELLO/reconciliation before any business operation. */
void companion_s3_cota_session_owner_invalidate(companion_s3_cota_session_owner_t *owner);

companion_s3_cota_session_state_t
companion_s3_cota_session_owner_state(const companion_s3_cota_session_owner_t *owner);
bool companion_s3_cota_session_owner_needs_recovery(const companion_s3_cota_session_owner_t *owner);
bool companion_s3_cota_session_owner_get_session(const companion_s3_cota_session_owner_t *owner,
                                                 uint8_t session[COMPANION_S3_COTA_SESSION_BYTES]);

#endif
