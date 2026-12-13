#ifndef COMPANION_S3_BLE_PROVISIONING_REQUEST_H
#define COMPANION_S3_BLE_PROVISIONING_REQUEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi_credentials.h"

/* The BLE transport must hand the application one bounded write.  It may not
 * stream an unbounded JSON document or pass a pointer into a GATT buffer. */
#define COMPANION_S3_BLE_PROVISIONING_BODY_CAPACITY (192U)

typedef enum {
    COMPANION_S3_BLE_PROVISIONING_WIFI_CONFIG = 0,
    COMPANION_S3_BLE_PROVISIONING_WIFI_REVOKE
} companion_s3_ble_provisioning_operation_t;

typedef struct {
    companion_s3_ble_provisioning_operation_t operation;
    char ssid[COMPANION_S3_WIFI_SSID_MAX_BYTES + 1U];
    char password[COMPANION_S3_WIFI_PASSWORD_MAX_BYTES + 1U];
} companion_s3_ble_provisioning_request_t;

/*
 * Parses the application-owned BLE maintenance payload.  The payload carries
 * no role, session, proof, or raw peripheral command.  A target-owned BLE
 * session verifier supplies those facts separately before the request reaches
 * the provisioning owner.  This function is allocation-free, does not log
 * secrets, and is safe to call only with a copied transport buffer.
 */
bool companion_s3_ble_provisioning_parse_request(const uint8_t *body, size_t body_length,
                                                 companion_s3_ble_provisioning_request_t *request);

#endif
