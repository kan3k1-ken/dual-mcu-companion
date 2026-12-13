#ifndef COMPANION_S3_BLE_PROVISIONING_OWNER_H
#define COMPANION_S3_BLE_PROVISIONING_OWNER_H

#include "ble_provisioning_request.h"
#include "session_bootstrap.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>

#define COMPANION_S3_BLE_PROVISIONING_MAX_QUEUE_AGE_MS (5000U)

typedef bool (*companion_s3_ble_authorize_fn)(void *context, uint32_t peer_id, uint32_t now_ms,
                                              companion_s3_session_grant_t *administrator);
typedef bool (*companion_s3_ble_queue_configure_fn)(
    void *context, const companion_s3_session_grant_t *administrator,
    const companion_s3_wifi_credentials_input_t *credentials);
typedef bool (*companion_s3_ble_queue_revoke_fn)(void *context,
                                                 const companion_s3_session_grant_t *administrator);

typedef struct {
    void *context;
    companion_s3_ble_authorize_fn authorize;
    companion_s3_ble_queue_configure_fn queue_configure;
    companion_s3_ble_queue_revoke_fn queue_revoke;
} companion_s3_ble_provisioning_owner_config_t;

typedef enum {
    COMPANION_S3_BLE_PROVISIONING_OWNER_IDLE = 0,
    COMPANION_S3_BLE_PROVISIONING_OWNER_PENDING,
    COMPANION_S3_BLE_PROVISIONING_OWNER_FAULT
} companion_s3_ble_provisioning_owner_state_t;

typedef enum {
    COMPANION_S3_BLE_PROVISIONING_REASON_NONE = 0,
    COMPANION_S3_BLE_PROVISIONING_REASON_QUEUED,
    COMPANION_S3_BLE_PROVISIONING_REASON_INVALID_REQUEST,
    COMPANION_S3_BLE_PROVISIONING_REASON_BUSY,
    COMPANION_S3_BLE_PROVISIONING_REASON_STALE,
    COMPANION_S3_BLE_PROVISIONING_REASON_AUTH_REQUIRED,
    COMPANION_S3_BLE_PROVISIONING_REASON_QUEUE_REJECTED
} companion_s3_ble_provisioning_reason_t;

typedef struct {
    companion_s3_ble_provisioning_owner_config_t callbacks;
    companion_s3_ble_provisioning_request_t pending;
    uint32_t pending_peer_id;
    uint32_t pending_received_ms;
    companion_s3_ble_provisioning_owner_state_t state;
    companion_s3_ble_provisioning_reason_t last_reason;
    atomic_flag gate;
    bool initialized;
} companion_s3_ble_provisioning_owner_t;

bool companion_s3_ble_provisioning_owner_init(
    companion_s3_ble_provisioning_owner_t *owner,
    const companion_s3_ble_provisioning_owner_config_t *config);

/* Called by the target BLE transport after it has copied one bounded write.
 * It never authenticates, writes NVS, changes Wi-Fi, or executes an intent. */
bool companion_s3_ble_provisioning_owner_receive_write(companion_s3_ble_provisioning_owner_t *owner,
                                                       uint32_t peer_id, uint32_t received_at_ms,
                                                       const uint8_t *body, size_t body_length);

/* Only the target main-loop owner calls step().  The authorization callback
 * must return a current target-issued administrator grant for this peer. */
bool companion_s3_ble_provisioning_owner_step(companion_s3_ble_provisioning_owner_t *owner,
                                              uint32_t now_ms);

companion_s3_ble_provisioning_owner_state_t
companion_s3_ble_provisioning_owner_state(const companion_s3_ble_provisioning_owner_t *owner);

companion_s3_ble_provisioning_reason_t
companion_s3_ble_provisioning_owner_last_reason(const companion_s3_ble_provisioning_owner_t *owner);

#endif
