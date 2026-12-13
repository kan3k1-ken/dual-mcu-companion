#include "online_ai_provisioning_owner.h"

#include "online_ai_credentials.h"

#include <string.h>

static void clear_pending(companion_s3_online_ai_provisioning_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    owner->pending_grant = (companion_s3_session_grant_t){0};
    (void)memset(owner->endpoint_url, 0, sizeof(owner->endpoint_url));
    (void)memset(owner->bearer_token, 0, sizeof(owner->bearer_token));
    (void)memset(owner->server_cert_pem, 0, sizeof(owner->server_cert_pem));
    owner->timeout_ms = 0U;
    owner->state = COMPANION_S3_ONLINE_AI_OWNER_IDLE;
}

static bool copy_string(char *destination, size_t capacity, const char *source) {
    size_t bytes;

    if (destination == NULL || source == NULL || capacity == 0U) {
        return false;
    }
    bytes = strnlen(source, capacity);
    if (bytes == 0U || bytes >= capacity) {
        return false;
    }
    (void)memcpy(destination, source, bytes + 1U);
    return true;
}

static bool valid_grant(const companion_s3_session_grant_t *grant) {
    return grant != NULL && grant->role == COMPANION_ROLE_ADMINISTRATOR && grant->session_id != 0U;
}

bool companion_s3_online_ai_provisioning_owner_init(
    companion_s3_online_ai_provisioning_owner_t *owner,
    const companion_s3_online_ai_provisioning_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->authorize == NULL || config->store == NULL ||
        config->clear == NULL) {
        return false;
    }
    (void)memset(owner, 0, sizeof(*owner));
    owner->callbacks = *config;
    owner->state = COMPANION_S3_ONLINE_AI_OWNER_IDLE;
    owner->initialized = true;
    return true;
}

bool companion_s3_online_ai_provisioning_owner_queue_configure(
    companion_s3_online_ai_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_online_ai_target_config_t *config) {
    companion_s3_online_ai_credentials_t validation;
    const companion_s3_online_ai_credentials_input_t input = {
        .endpoint_url = config == NULL ? NULL : config->endpoint_url,
        .bearer_token = config == NULL ? NULL : config->bearer_token,
        .server_cert_pem = config == NULL ? NULL : config->server_cert_pem,
        .timeout_ms = config == NULL ? 0U : config->timeout_ms,
    };

    companion_s3_online_ai_credentials_init(&validation);
    if (owner == NULL || !owner->initialized || !valid_grant(administrator) ||
        owner->state != COMPANION_S3_ONLINE_AI_OWNER_IDLE ||
        !companion_s3_online_ai_credentials_set(&validation, &input)) {
        return false;
    }
    if (!copy_string(owner->endpoint_url, sizeof(owner->endpoint_url), config->endpoint_url) ||
        !copy_string(owner->bearer_token, sizeof(owner->bearer_token), config->bearer_token) ||
        !copy_string(owner->server_cert_pem, sizeof(owner->server_cert_pem),
                     config->server_cert_pem)) {
        companion_s3_online_ai_credentials_clear(&validation);
        clear_pending(owner);
        return false;
    }
    companion_s3_online_ai_credentials_clear(&validation);
    owner->pending_grant = *administrator;
    owner->timeout_ms = config->timeout_ms;
    owner->state = COMPANION_S3_ONLINE_AI_OWNER_CONFIGURE_PENDING;
    return true;
}

bool companion_s3_online_ai_provisioning_owner_queue_revoke(
    companion_s3_online_ai_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator) {
    if (owner == NULL || !owner->initialized || !valid_grant(administrator) ||
        owner->state != COMPANION_S3_ONLINE_AI_OWNER_IDLE) {
        return false;
    }
    owner->pending_grant = *administrator;
    owner->state = COMPANION_S3_ONLINE_AI_OWNER_REVOKE_PENDING;
    return true;
}

bool companion_s3_online_ai_provisioning_owner_step(
    companion_s3_online_ai_provisioning_owner_t *owner, uint32_t now_ms) {
    companion_s3_online_ai_target_config_t config;
    bool authorized;
    bool completed;

    if (owner == NULL || !owner->initialized || now_ms == 0U ||
        owner->state == COMPANION_S3_ONLINE_AI_OWNER_IDLE ||
        owner->state == COMPANION_S3_ONLINE_AI_OWNER_FAULT) {
        return owner != NULL && owner->initialized &&
               owner->state == COMPANION_S3_ONLINE_AI_OWNER_IDLE;
    }
    authorized = owner->callbacks.authorize(owner->callbacks.context, &owner->pending_grant, true);
    if (!authorized) {
        clear_pending(owner);
        return false;
    }
    if (owner->state == COMPANION_S3_ONLINE_AI_OWNER_REVOKE_PENDING) {
        completed = owner->callbacks.clear(owner->callbacks.context);
    } else {
        config = (companion_s3_online_ai_target_config_t){
            .endpoint_url = owner->endpoint_url,
            .bearer_token = owner->bearer_token,
            .server_cert_pem = owner->server_cert_pem,
            .timeout_ms = owner->timeout_ms,
        };
        completed = owner->callbacks.store(owner->callbacks.context, &config);
    }
    if (!completed) {
        clear_pending(owner);
        owner->state = COMPANION_S3_ONLINE_AI_OWNER_FAULT;
        return false;
    }
    clear_pending(owner);
    return true;
}

companion_s3_online_ai_provisioning_owner_state_t companion_s3_online_ai_provisioning_owner_state(
    const companion_s3_online_ai_provisioning_owner_t *owner) {
    return owner == NULL ? COMPANION_S3_ONLINE_AI_OWNER_FAULT : owner->state;
}
