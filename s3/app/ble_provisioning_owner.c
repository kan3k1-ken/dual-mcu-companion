#include "ble_provisioning_owner.h"

#include <string.h>

static void wipe(char *buffer, size_t length) {
    volatile char *value = (volatile char *)buffer;

    if (value != NULL) {
        for (size_t index = 0U; index < length; ++index) {
            value[index] = 0;
        }
    }
}

static void clear_pending(companion_s3_ble_provisioning_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    wipe(owner->pending.ssid, sizeof(owner->pending.ssid));
    wipe(owner->pending.password, sizeof(owner->pending.password));
    owner->pending = (companion_s3_ble_provisioning_request_t){0};
    owner->pending_peer_id = 0U;
    owner->pending_received_ms = 0U;
    owner->state = COMPANION_S3_BLE_PROVISIONING_OWNER_IDLE;
}

static bool try_lock(companion_s3_ble_provisioning_owner_t *owner) {
    return owner != NULL && !atomic_flag_test_and_set_explicit(&owner->gate, memory_order_acquire);
}

static void unlock(companion_s3_ble_provisioning_owner_t *owner) {
    if (owner != NULL) {
        atomic_flag_clear_explicit(&owner->gate, memory_order_release);
    }
}

bool companion_s3_ble_provisioning_owner_init(
    companion_s3_ble_provisioning_owner_t *owner,
    const companion_s3_ble_provisioning_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->authorize == NULL ||
        config->queue_configure == NULL || config->queue_revoke == NULL) {
        return false;
    }
    owner->callbacks = *config;
    owner->pending = (companion_s3_ble_provisioning_request_t){0};
    owner->pending_peer_id = 0U;
    owner->pending_received_ms = 0U;
    owner->state = COMPANION_S3_BLE_PROVISIONING_OWNER_IDLE;
    owner->last_reason = COMPANION_S3_BLE_PROVISIONING_REASON_NONE;
    atomic_flag_clear(&owner->gate);
    owner->initialized = true;
    return true;
}

bool companion_s3_ble_provisioning_owner_receive_write(companion_s3_ble_provisioning_owner_t *owner,
                                                       uint32_t peer_id, uint32_t received_at_ms,
                                                       const uint8_t *body, size_t body_length) {
    companion_s3_ble_provisioning_request_t request;

    if (owner == NULL || !owner->initialized || !try_lock(owner)) {
        return false;
    }
    if (peer_id == 0U || received_at_ms == 0U ||
        owner->state != COMPANION_S3_BLE_PROVISIONING_OWNER_IDLE) {
        owner->last_reason = owner->state == COMPANION_S3_BLE_PROVISIONING_OWNER_PENDING
                                 ? COMPANION_S3_BLE_PROVISIONING_REASON_BUSY
                                 : COMPANION_S3_BLE_PROVISIONING_REASON_INVALID_REQUEST;
        unlock(owner);
        return false;
    }
    if (!companion_s3_ble_provisioning_parse_request(body, body_length, &request)) {
        owner->last_reason = COMPANION_S3_BLE_PROVISIONING_REASON_INVALID_REQUEST;
        unlock(owner);
        return false;
    }
    owner->pending = request;
    owner->pending_peer_id = peer_id;
    owner->pending_received_ms = received_at_ms;
    owner->state = COMPANION_S3_BLE_PROVISIONING_OWNER_PENDING;
    owner->last_reason = COMPANION_S3_BLE_PROVISIONING_REASON_QUEUED;
    unlock(owner);
    return true;
}

bool companion_s3_ble_provisioning_owner_step(companion_s3_ble_provisioning_owner_t *owner,
                                              uint32_t now_ms) {
    companion_s3_session_grant_t administrator = {0};
    companion_s3_wifi_credentials_input_t credentials;
    bool queued;

    if (owner == NULL || !owner->initialized || !try_lock(owner)) {
        return false;
    }
    if (now_ms == 0U || owner->state == COMPANION_S3_BLE_PROVISIONING_OWNER_FAULT) {
        const bool owner_idle = owner->state == COMPANION_S3_BLE_PROVISIONING_OWNER_IDLE;

        unlock(owner);
        return owner_idle;
    }
    if (owner->state == COMPANION_S3_BLE_PROVISIONING_OWNER_IDLE) {
        unlock(owner);
        return true;
    }
    if ((uint32_t)(now_ms - owner->pending_received_ms) >
        COMPANION_S3_BLE_PROVISIONING_MAX_QUEUE_AGE_MS) {
        clear_pending(owner);
        owner->last_reason = COMPANION_S3_BLE_PROVISIONING_REASON_STALE;
        unlock(owner);
        return false;
    }
    if (!owner->callbacks.authorize(owner->callbacks.context, owner->pending_peer_id, now_ms,
                                    &administrator) ||
        administrator.role != COMPANION_ROLE_ADMINISTRATOR || administrator.session_id == 0U ||
        administrator.started_ms == 0U) {
        clear_pending(owner);
        owner->last_reason = COMPANION_S3_BLE_PROVISIONING_REASON_AUTH_REQUIRED;
        unlock(owner);
        return false;
    }
    if (owner->pending.operation == COMPANION_S3_BLE_PROVISIONING_WIFI_REVOKE) {
        queued = owner->callbacks.queue_revoke(owner->callbacks.context, &administrator);
    } else {
        credentials = (companion_s3_wifi_credentials_input_t){
            .ssid = owner->pending.ssid,
            .password = owner->pending.password,
        };
        queued = owner->callbacks.queue_configure(owner->callbacks.context, &administrator,
                                                  &credentials);
    }
    clear_pending(owner);
    owner->last_reason = queued ? COMPANION_S3_BLE_PROVISIONING_REASON_NONE
                                : COMPANION_S3_BLE_PROVISIONING_REASON_QUEUE_REJECTED;
    unlock(owner);
    return queued;
}

companion_s3_ble_provisioning_owner_state_t
companion_s3_ble_provisioning_owner_state(const companion_s3_ble_provisioning_owner_t *owner) {
    return owner == NULL ? COMPANION_S3_BLE_PROVISIONING_OWNER_FAULT : owner->state;
}

companion_s3_ble_provisioning_reason_t companion_s3_ble_provisioning_owner_last_reason(
    const companion_s3_ble_provisioning_owner_t *owner) {
    return owner == NULL ? COMPANION_S3_BLE_PROVISIONING_REASON_INVALID_REQUEST
                         : owner->last_reason;
}
