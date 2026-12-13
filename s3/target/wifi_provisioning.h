#ifndef COMPANION_S3_WIFI_PROVISIONING_H
#define COMPANION_S3_WIFI_PROVISIONING_H

#include <stdbool.h>

#include "provisioning_authorization.h"
#include "wifi_credentials.h"

/* Wi-Fi credentials are stored in their own namespace. Mutating operations
 * require a current administrator authorization derived from a target-issued
 * session grant; raw HTTP/PWA fields can never satisfy this interface. */
bool companion_s3_wifi_provisioning_init(void);
bool companion_s3_wifi_provisioning_load(companion_s3_wifi_credentials_t *credentials);
bool companion_s3_wifi_provisioning_store(
    const companion_s3_wifi_credentials_t *credentials,
    const companion_s3_provisioning_authorization_t *authorization);
bool companion_s3_wifi_provisioning_clear(
    const companion_s3_provisioning_authorization_t *authorization);

#endif
