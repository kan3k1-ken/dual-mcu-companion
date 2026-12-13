#ifndef COMPANION_S3_BLE_GATT_PROTOCOL_H
#define COMPANION_S3_BLE_GATT_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Transport-neutral BLE control protocol.  The NimBLE owner is allowed to
 * carry these bounded bytes, but it never receives a secret, a pointer to a
 * peripheral, or an executable payload. */
#define COMPANION_S3_BLE_GATT_PROTOCOL_VERSION (1U)
#define COMPANION_S3_BLE_GATT_CHALLENGE_SIZE (16U)
#define COMPANION_S3_BLE_GATT_POP_TAG_SIZE (32U)
#define COMPANION_S3_BLE_GATT_MAX_PAYLOAD_SIZE (192U)
#define COMPANION_S3_BLE_GATT_MAX_FRAME_SIZE (256U)
#define COMPANION_S3_BLE_GATT_FRAME_HEADER_SIZE (50U)
#define COMPANION_S3_BLE_GATT_DEFAULT_CHALLENGE_TTL_MS (30000U)
#define COMPANION_S3_BLE_GATT_MAX_CLOCK_SKEW_MS (5000U)

typedef enum {
    COMPANION_S3_BLE_GATT_OPERATION_CAPABILITY_READ = 0,
    COMPANION_S3_BLE_GATT_OPERATION_POP_RESPONSE,
    COMPANION_S3_BLE_GATT_OPERATION_PROVISIONING_WRITE,
    COMPANION_S3_BLE_GATT_OPERATION_COUNT
} companion_s3_ble_gatt_operation_t;

typedef enum {
    COMPANION_S3_BLE_GATT_PROTOCOL_OK = 0,
    COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_ARGUMENT,
    COMPANION_S3_BLE_GATT_PROTOCOL_INVALID_FRAME,
    COMPANION_S3_BLE_GATT_PROTOCOL_UNSUPPORTED,
    COMPANION_S3_BLE_GATT_PROTOCOL_STALE,
    COMPANION_S3_BLE_GATT_PROTOCOL_AUTH_REQUIRED,
    COMPANION_S3_BLE_GATT_PROTOCOL_POP_REJECTED,
    COMPANION_S3_BLE_GATT_PROTOCOL_REPLAY,
    COMPANION_S3_BLE_GATT_PROTOCOL_BOUNDS,
    COMPANION_S3_BLE_GATT_PROTOCOL_NOT_CONNECTED
} companion_s3_ble_gatt_protocol_reason_t;

typedef struct {
    companion_s3_ble_gatt_operation_t operation;
    uint16_t flags;
    uint32_t peer_nonce;
    uint32_t timestamp_ms;
    uint32_t request_id;
    uint8_t pop_tag[COMPANION_S3_BLE_GATT_POP_TAG_SIZE];
    uint16_t payload_length;
    uint8_t payload[COMPANION_S3_BLE_GATT_MAX_PAYLOAD_SIZE];
} companion_s3_ble_gatt_frame_t;

typedef bool (*companion_s3_ble_gatt_random_fn)(void *context, uint8_t *bytes, size_t length);

/* The verifier owns the PoP secret and cryptographic implementation.  The
 * protocol layer supplies only the peer id, one target-issued challenge and
 * the received tag. */
typedef bool (*companion_s3_ble_gatt_verify_pop_fn)(void *context, uint32_t peer_id,
                                                    const uint8_t *challenge,
                                                    size_t challenge_length, const uint8_t *tag,
                                                    size_t tag_length);

typedef struct {
    uint32_t peer_id;
    uint32_t challenge_nonce;
    uint32_t challenge_expires_ms;
    uint32_t challenge_ttl_ms;
    uint32_t last_request_nonce;
    uint8_t challenge[COMPANION_S3_BLE_GATT_CHALLENGE_SIZE];
    bool connected;
    bool challenge_valid;
    bool pop_attempted;
    bool authenticated;
    bool has_last_request;
} companion_s3_ble_gatt_session_t;

bool companion_s3_ble_gatt_frame_is_valid(const companion_s3_ble_gatt_frame_t *frame);

/* Wire format is fixed and little-endian: version, operation, flags, peer
 * nonce, timestamp, request id, 32-byte tag, payload length, payload. */
size_t companion_s3_ble_gatt_frame_encode(const companion_s3_ble_gatt_frame_t *frame, uint8_t *wire,
                                          size_t wire_capacity);
bool companion_s3_ble_gatt_frame_decode(const uint8_t *wire, size_t wire_length,
                                        companion_s3_ble_gatt_frame_t *frame);

bool companion_s3_ble_gatt_session_init(companion_s3_ble_gatt_session_t *session,
                                        uint32_t challenge_ttl_ms);
bool companion_s3_ble_gatt_session_connect(companion_s3_ble_gatt_session_t *session,
                                           uint32_t peer_id, uint32_t now_ms,
                                           companion_s3_ble_gatt_random_fn random,
                                           void *random_context);
void companion_s3_ble_gatt_session_disconnect(companion_s3_ble_gatt_session_t *session);
bool companion_s3_ble_gatt_session_get_challenge(const companion_s3_ble_gatt_session_t *session,
                                                 uint8_t *challenge, size_t challenge_capacity,
                                                 uint32_t *challenge_nonce);
bool companion_s3_ble_gatt_session_is_authenticated(const companion_s3_ble_gatt_session_t *session);

companion_s3_ble_gatt_protocol_reason_t companion_s3_ble_gatt_session_accept_pop(
    companion_s3_ble_gatt_session_t *session, const companion_s3_ble_gatt_frame_t *frame,
    uint32_t now_ms, companion_s3_ble_gatt_verify_pop_fn verify, void *verify_context);

companion_s3_ble_gatt_protocol_reason_t companion_s3_ble_gatt_session_accept_request(
    companion_s3_ble_gatt_session_t *session, const companion_s3_ble_gatt_frame_t *frame,
    uint32_t now_ms, uint8_t *payload, size_t payload_capacity, size_t *payload_length);

#endif
