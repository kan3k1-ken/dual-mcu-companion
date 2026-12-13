#ifndef COMPANION_S3_BLE_GATT_TRANSPORT_H
#define COMPANION_S3_BLE_GATT_TRANSPORT_H

#include "ble_gatt_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*companion_s3_ble_gatt_handoff_fn)(void *context, uint32_t peer_id,
                                                 uint32_t received_at_ms, const uint8_t *body,
                                                 size_t body_length);

typedef enum {
    COMPANION_S3_BLE_GATT_TRANSPORT_IDLE = 0,
    COMPANION_S3_BLE_GATT_TRANSPORT_ADVERTISING,
    COMPANION_S3_BLE_GATT_TRANSPORT_CONNECTED,
    COMPANION_S3_BLE_GATT_TRANSPORT_FAULT,
    COMPANION_S3_BLE_GATT_TRANSPORT_STOPPED
} companion_s3_ble_gatt_transport_state_t;

typedef enum {
    COMPANION_S3_BLE_GATT_TRANSPORT_OK = 0,
    COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_ARGUMENT,
    COMPANION_S3_BLE_GATT_TRANSPORT_NOT_INITIALIZED,
    COMPANION_S3_BLE_GATT_TRANSPORT_NOT_STARTED,
    COMPANION_S3_BLE_GATT_TRANSPORT_BUSY,
    COMPANION_S3_BLE_GATT_TRANSPORT_NOT_CONNECTED,
    COMPANION_S3_BLE_GATT_TRANSPORT_SECURITY_REQUIRED,
    COMPANION_S3_BLE_GATT_TRANSPORT_INVALID_FRAME,
    COMPANION_S3_BLE_GATT_TRANSPORT_POP_REJECTED,
    COMPANION_S3_BLE_GATT_TRANSPORT_AUTH_REQUIRED,
    COMPANION_S3_BLE_GATT_TRANSPORT_REPLAY,
    COMPANION_S3_BLE_GATT_TRANSPORT_STALE,
    COMPANION_S3_BLE_GATT_TRANSPORT_BOUNDS,
    COMPANION_S3_BLE_GATT_TRANSPORT_HANDOFF_REJECTED,
    COMPANION_S3_BLE_GATT_TRANSPORT_UNAVAILABLE
} companion_s3_ble_gatt_transport_reason_t;

/* The provider owns the PoP secret and its readiness fact.  A transport may
 * not advertise while the trusted mobile/secure-storage source is absent. */
typedef bool (*companion_s3_ble_gatt_provider_ready_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_ble_gatt_random_fn random;
    companion_s3_ble_gatt_provider_ready_fn provider_ready;
    companion_s3_ble_gatt_verify_pop_fn verify_pop;
    companion_s3_ble_gatt_handoff_fn handoff;
    uint32_t challenge_ttl_ms;
} companion_s3_ble_gatt_transport_config_t;

typedef struct {
    companion_s3_ble_gatt_transport_config_t config;
    companion_s3_ble_gatt_session_t session;
    companion_s3_ble_gatt_transport_state_t state;
    bool initialized;
    bool started;
} companion_s3_ble_gatt_transport_t;

/* All callbacks are task-context callbacks.  GATT access functions copy a
 * bounded mbuf into the fixed local frame and then use these same methods;
 * they never touch NVS, Wi-Fi, UART, GPIO or U5 directly. */
bool companion_s3_ble_gatt_transport_init(companion_s3_ble_gatt_transport_t *transport,
                                          const companion_s3_ble_gatt_transport_config_t *config);
bool companion_s3_ble_gatt_transport_start(companion_s3_ble_gatt_transport_t *transport);
bool companion_s3_ble_gatt_transport_stop(companion_s3_ble_gatt_transport_t *transport);

companion_s3_ble_gatt_transport_reason_t
companion_s3_ble_gatt_transport_connect(companion_s3_ble_gatt_transport_t *transport,
                                        uint32_t peer_id, uint32_t now_ms);
void companion_s3_ble_gatt_transport_disconnect(companion_s3_ble_gatt_transport_t *transport);

companion_s3_ble_gatt_transport_reason_t
companion_s3_ble_gatt_transport_read_challenge(const companion_s3_ble_gatt_transport_t *transport,
                                               uint8_t *challenge, size_t challenge_capacity,
                                               uint32_t *challenge_nonce);

companion_s3_ble_gatt_transport_reason_t companion_s3_ble_gatt_transport_receive_write(
    companion_s3_ble_gatt_transport_t *transport, uint32_t peer_id, uint32_t now_ms,
    bool encrypted_and_authenticated, const uint8_t *wire, size_t wire_length);

/* Bounded lifecycle step.  It expires an unauthenticated challenge and keeps
 * advertising state deterministic; it never performs a network or actuator
 * operation. */
bool companion_s3_ble_gatt_transport_step(companion_s3_ble_gatt_transport_t *transport,
                                          uint32_t now_ms);

companion_s3_ble_gatt_transport_state_t
companion_s3_ble_gatt_transport_state(const companion_s3_ble_gatt_transport_t *transport);

#endif
