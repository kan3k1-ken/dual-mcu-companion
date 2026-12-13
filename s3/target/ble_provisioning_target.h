#ifndef COMPANION_S3_BLE_PROVISIONING_TARGET_H
#define COMPANION_S3_BLE_PROVISIONING_TARGET_H

#include "ble_provisioning_owner.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    companion_s3_ble_provisioning_owner_t *owner;
    bool initialized;
} companion_s3_ble_provisioning_target_t;

/* This adapter deliberately does not start a GATT server.  The ESP-IDF BLE
 * transport must first provide a verified peer/session fact source. */
bool companion_s3_ble_provisioning_target_init(companion_s3_ble_provisioning_target_t *target,
                                               companion_s3_ble_provisioning_owner_t *owner);

/* Called by a future authenticated NimBLE/ESP-IDF transport after copying a
 * bounded characteristic write.  It only queues the write for the main loop. */
bool companion_s3_ble_provisioning_target_receive_authenticated_write(
    companion_s3_ble_provisioning_target_t *target, uint32_t peer_id, uint32_t received_at_ms,
    const uint8_t *body, size_t body_length);

bool companion_s3_ble_provisioning_target_step(companion_s3_ble_provisioning_target_t *target,
                                               uint32_t now_ms);

#endif
