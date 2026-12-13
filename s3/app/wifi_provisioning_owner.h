#ifndef COMPANION_S3_WIFI_PROVISIONING_OWNER_H
#define COMPANION_S3_WIFI_PROVISIONING_OWNER_H

#include "provisioning_authorization.h"
#include "wifi_credentials.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_s3_wifi_owner_authorize_fn)(
    void *context, const companion_s3_session_grant_t *grant, uint32_t now_ms,
    companion_s3_provisioning_authorization_t *authorization);
typedef bool (*companion_s3_wifi_owner_store_fn)(
    void *context, const companion_s3_wifi_credentials_t *credentials,
    const companion_s3_provisioning_authorization_t *authorization);
typedef bool (*companion_s3_wifi_owner_clear_fn)(
    void *context, const companion_s3_provisioning_authorization_t *authorization);

typedef struct {
    void *context;
    companion_s3_wifi_owner_authorize_fn authorize;
    companion_s3_wifi_owner_store_fn store;
    companion_s3_wifi_owner_clear_fn clear;
} companion_s3_wifi_provisioning_owner_config_t;

typedef enum {
    COMPANION_S3_WIFI_OWNER_IDLE = 0,
    COMPANION_S3_WIFI_OWNER_CONFIGURE_PENDING,
    COMPANION_S3_WIFI_OWNER_REVOKE_PENDING,
    COMPANION_S3_WIFI_OWNER_FAULT
} companion_s3_wifi_provisioning_owner_state_t;

typedef struct companion_s3_wifi_provisioning_owner {
    companion_s3_wifi_provisioning_owner_config_t callbacks;
    companion_s3_session_grant_t pending_grant;
    companion_s3_wifi_credentials_t pending_credentials;
    companion_s3_wifi_provisioning_owner_state_t state;
    bool initialized;
} companion_s3_wifi_provisioning_owner_t;

bool companion_s3_wifi_provisioning_owner_init(
    companion_s3_wifi_provisioning_owner_t *owner,
    const companion_s3_wifi_provisioning_owner_config_t *config);

bool companion_s3_wifi_provisioning_owner_queue_configure(
    companion_s3_wifi_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_wifi_credentials_input_t *credentials);

bool companion_s3_wifi_provisioning_owner_queue_revoke(
    companion_s3_wifi_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator);

/* Only the target main-loop owner calls step(). */
bool companion_s3_wifi_provisioning_owner_step(companion_s3_wifi_provisioning_owner_t *owner,
                                               uint32_t now_ms);

companion_s3_wifi_provisioning_owner_state_t
companion_s3_wifi_provisioning_owner_state(const companion_s3_wifi_provisioning_owner_t *owner);

#endif
