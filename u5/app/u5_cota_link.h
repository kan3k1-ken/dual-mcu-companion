#ifndef COMPANION_U5_COTA_LINK_H
#define COMPANION_U5_COTA_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define U5_COTA_HEADER_BYTES 32U
#define U5_COTA_PAYLOAD_BYTES 512U
#define U5_COTA_FRAME_BYTES 548U
#define U5_COTA_MAX_FRAME_BYTES 564U
#define U5_COTA_V2_TAG_BYTES 16U
#define U5_COTA_SESSION_BYTES 16U
#define U5_COTA_OP_SESSION_PROBE 18U
#define U5_COTA_OP_PAIR_AUTH 19U

/* Shared by the transport boundary and envelope codec. */
static inline uint32_t u5_cota_crc32(const uint8_t *data, size_t size) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

typedef struct {
    uint8_t operation;
    uint8_t flags;
    uint32_t transaction;
    uint8_t session[U5_COTA_SESSION_BYTES];
    uint32_t sequence;
    size_t payload_length;
    const uint8_t *payload;
} u5_cota_frame_t;

/* Decode borrows payload from wire until that buffer changes. Encode input and
 * output must not overlap. Failed decode leaves output unchanged. */
bool u5_cota_decode(const uint8_t *wire, size_t length, u5_cota_frame_t *frame);
size_t u5_cota_encode(const u5_cota_frame_t *frame, uint8_t *wire, size_t capacity);
bool u5_cota_response_matches(const u5_cota_frame_t *request, const u5_cota_frame_t *response);

typedef struct {
    uint8_t bytes[U5_COTA_MAX_FRAME_BYTES];
    size_t used;
    size_t expected;
    bool ready;
} u5_cota_stream_t;

/* A single task owns this parser. Feed returns bytes consumed; retain the rest
 * while ready is true. Reset releases a delivered frame; peek borrows storage
 * until reset. UART loss must
 * reset this parser AND invalidate the caller's session/reconcile boot state.
 * Feed only the OTA stream selected by the common UART owner, not legacy frames. */
void u5_cota_stream_reset(u5_cota_stream_t *stream);
size_t u5_cota_stream_feed(u5_cota_stream_t *stream, const uint8_t *bytes, size_t length);
bool u5_cota_stream_peek(const u5_cota_stream_t *stream, u5_cota_frame_t *frame);

typedef enum {
    U5_COTA_REQUEST_REJECT = 0,
    U5_COTA_REQUEST_NEW,
    U5_COTA_REQUEST_PENDING,
    U5_COTA_REQUEST_REPLAY
} u5_cota_request_result_t;

typedef struct {
    uint8_t session[U5_COTA_SESSION_BYTES];
    uint8_t request[U5_COTA_MAX_FRAME_BYTES];
    uint8_t response[U5_COTA_MAX_FRAME_BYTES];
    size_t request_length;
    size_t response_length;
    uint32_t sequence;
    uint8_t rx_key[32];
    uint8_t tx_key[32];
    bool authenticated;
    bool initialized;
} u5_cota_request_window_t;

/* Initialize only after a fresh RNG/SHA handshake. This is one inbound window;
 * the independent outbound direction is owned separately. NEW alone dispatches
 * a handler. PENDING never executes twice; REPLAY exposes identical response
 * bytes until the next NEW/reset. Non-HELLO business admission stays external. */
bool u5_cota_request_init(u5_cota_request_window_t *window, const uint8_t *session);
bool u5_cota_request_init_auth(u5_cota_request_window_t *window, const uint8_t *session,
                               const uint8_t rx_key[32], const uint8_t tx_key[32]);
u5_cota_request_result_t u5_cota_request_receive(u5_cota_request_window_t *window,
                                                 const uint8_t *wire, size_t length);
bool u5_cota_request_finish(u5_cota_request_window_t *window, const uint8_t *wire, size_t length);

#define U5_COTA_TX_ATTEMPTS 4U

typedef enum {
    U5_COTA_TX_IDLE = 0,
    U5_COTA_TX_WAIT,
    U5_COTA_TX_SEND,
    U5_COTA_TX_RECONCILE
} u5_cota_tx_result_t;

typedef struct {
    uint8_t session[U5_COTA_SESSION_BYTES];
    uint8_t request[U5_COTA_MAX_FRAME_BYTES];
    size_t request_length;
    uint32_t sequence;
    uint32_t timeout_ms;
    uint32_t sent_ms;
    uint32_t observed_ms;
    uint8_t attempts;
    uint8_t rx_key[32];
    uint8_t tx_key[32];
    bool authenticated;
    bool clock_started;
    bool pending;
    bool initialized;
} u5_cota_tx_window_t;

/* Single task owner, independent of the inbound window. Init requires a fresh
 * established session; init(NULL session) invalidates on UART loss. Start accepts
 * only the next non-HELLO request. Timeout (1..INT32_MAX ms) must cover bounded
 * TX/queue/Flash work. No handler admission or durable acknowledgement is implied.
 *
 * Next claims a send attempt: call only when the shared TX owner can transmit.
 * SEND borrows exact bytes until receive/start/init; failed or partial physical
 * writes require invalidation/reconciliation. Poll while waiting even when TX
 * is unavailable. RECONCILE is terminal until a fresh session is initialized.
 * Clock observations must be no more than INT32_MAX ms apart; backwards time
 * fails closed, natural uint32 wrap is supported. Output arguments are written
 * only for SEND. Receive accepts a matched success OR error response; caller
 * must inspect and validate the operation payload before accepting business work.
 */
bool u5_cota_tx_init(u5_cota_tx_window_t *window, const uint8_t *session);
bool u5_cota_tx_init_auth(u5_cota_tx_window_t *window, const uint8_t *session,
                          const uint8_t rx_key[32], const uint8_t tx_key[32]);
bool u5_cota_tx_start(u5_cota_tx_window_t *window, const uint8_t *wire, size_t length,
                      uint32_t timeout_ms);
u5_cota_tx_result_t u5_cota_tx_next(u5_cota_tx_window_t *window, uint32_t now_ms,
                                    const uint8_t **wire, size_t *length);
bool u5_cota_tx_receive(u5_cota_tx_window_t *window, const uint8_t *wire, size_t length,
                        uint32_t now_ms);

#endif
