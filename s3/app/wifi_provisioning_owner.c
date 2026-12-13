#include "wifi_provisioning_owner.h"

#include <stddef.h>

static void clear_pending(companion_s3_wifi_provisioning_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    owner->pending_grant = (companion_s3_session_grant_t){0};
    companion_s3_wifi_credentials_clear(&owner->pending_credentials);
    owner->state = COMPANION_S3_WIFI_OWNER_IDLE;
}

static bool valid_grant(const companion_s3_session_grant_t *grant) {
    return grant != NULL && grant->role == COMPANION_ROLE_ADMINISTRATOR &&
           grant->session_id != 0U && grant->started_ms != 0U;
}

bool companion_s3_wifi_provisioning_owner_init(
    companion_s3_wifi_provisioning_owner_t *owner,
    const companion_s3_wifi_provisioning_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->authorize == NULL || config->store == NULL ||
        config->clear == NULL) {
        return false;
    }
    *owner = (companion_s3_wifi_provisioning_owner_t){
        .callbacks = *config, .state = COMPANION_S3_WIFI_OWNER_IDLE, .initialized = true};
    companion_s3_wifi_credentials_init(&owner->pending_credentials);
    return true;
}

bool companion_s3_wifi_provisioning_owner_queue_configure(
    companion_s3_wifi_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_wifi_credentials_input_t *credentials) {
    companion_s3_wifi_credentials_t candidate;

    companion_s3_wifi_credentials_init(&candidate);
    if (owner == NULL || !owner->initialized || !valid_grant(administrator) ||
        owner->state != COMPANION_S3_WIFI_OWNER_IDLE ||
        !companion_s3_wifi_credentials_set(&candidate, credentials)) {
        companion_s3_wifi_credentials_clear(&candidate);
        return false;
    }
    owner->pending_grant = *administrator;
    owner->pending_credentials = candidate;
    owner->state = COMPANION_S3_WIFI_OWNER_CONFIGURE_PENDING;
    return true;
}

bool companion_s3_wifi_provisioning_owner_queue_revoke(
    companion_s3_wifi_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator) {
    if (owner == NULL || !owner->initialized || !valid_grant(administrator) ||
        owner->state != COMPANION_S3_WIFI_OWNER_IDLE) {
        return false;
    }
    owner->pending_grant = *administrator;
    owner->state = COMPANION_S3_WIFI_OWNER_REVOKE_PENDING;
    return true;
}

bool companion_s3_wifi_provisioning_owner_step(companion_s3_wifi_provisioning_owner_t *owner,
                                               uint32_t now_ms) {
    companion_s3_provisioning_authorization_t authorization = {0};
    bool completed;

    if (owner == NULL || !owner->initialized || now_ms == 0U ||
        owner->state == COMPANION_S3_WIFI_OWNER_IDLE ||
        owner->state == COMPANION_S3_WIFI_OWNER_FAULT) {
        return owner != NULL && owner->initialized && owner->state == COMPANION_S3_WIFI_OWNER_IDLE;
    }
    if (!owner->callbacks.authorize(owner->callbacks.context, &owner->pending_grant, now_ms,
                                    &authorization) ||
        !companion_s3_provisioning_authorization_is_valid(&authorization)) {
        clear_pending(owner);
        return false;
    }
    if (owner->state == COMPANION_S3_WIFI_OWNER_REVOKE_PENDING) {
        completed = owner->callbacks.clear(owner->callbacks.context, &authorization);
    } else {
        completed = owner->callbacks.store(owner->callbacks.context, &owner->pending_credentials,
                                           &authorization);
    }
    if (!completed) {
        clear_pending(owner);
        owner->state = COMPANION_S3_WIFI_OWNER_FAULT;
        return false;
    }
    clear_pending(owner);
    return true;
}

companion_s3_wifi_provisioning_owner_state_t
companion_s3_wifi_provisioning_owner_state(const companion_s3_wifi_provisioning_owner_t *owner) {
    return owner == NULL ? COMPANION_S3_WIFI_OWNER_FAULT : owner->state;
}
