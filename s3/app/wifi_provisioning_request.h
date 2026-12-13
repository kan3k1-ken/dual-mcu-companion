#ifndef COMPANION_S3_WIFI_PROVISIONING_REQUEST_H
#define COMPANION_S3_WIFI_PROVISIONING_REQUEST_H

#include "wifi_credentials.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_WIFI_HTTP_BODY_CAPACITY (160U)

/* The LAN/BLE transport may only submit this bounded, already parsed value to
 * the main-loop provisioning owner. It never contains a session or role. */
typedef struct {
    char ssid[COMPANION_S3_WIFI_SSID_MAX_BYTES + 1U];
    char password[COMPANION_S3_WIFI_PASSWORD_MAX_BYTES + 1U];
} companion_s3_wifi_http_config_request_t;

bool companion_s3_wifi_http_parse_config(const uint8_t *body, size_t body_length,
                                         companion_s3_wifi_http_config_request_t *request);

/* DELETE accepts exactly {"action":"revoke"}; no credential is carried. */
bool companion_s3_wifi_http_parse_revoke(const uint8_t *body, size_t body_length);

#endif
