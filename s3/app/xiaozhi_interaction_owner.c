#include "xiaozhi_interaction_owner.h"

#include <stddef.h>
#include <string.h>

static void clear_grant(companion_s3_session_grant_t *grant) {
    if (grant != NULL) {
        *grant = (companion_s3_session_grant_t){0};
    }
}

static void clear_config(companion_s3_xiaozhi_interaction_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    (void)memset(owner->endpoint_url, 0, sizeof(owner->endpoint_url));
    (void)memset(owner->bearer_token, 0, sizeof(owner->bearer_token));
    (void)memset(owner->device_id, 0, sizeof(owner->device_id));
    (void)memset(owner->client_id, 0, sizeof(owner->client_id));
    owner->connect_timeout_ms = 0U;
}

static bool copy_field(char *destination, size_t capacity, const char *source) {
    size_t length;

    if (destination == NULL || source == NULL || capacity == 0U) {
        return false;
    }
    length = strnlen(source, capacity);
    if (length == 0U || length >= capacity) {
        return false;
    }
    (void)memcpy(destination, source, length);
    destination[length] = '\0';
    return true;
}

static bool copy_config(companion_s3_xiaozhi_interaction_owner_t *owner,
                        const companion_s3_xiaozhi_session_config_t *config) {
    companion_s3_xiaozhi_session_t validation;

    if (owner == NULL || config == NULL) {
        return false;
    }
    companion_s3_xiaozhi_session_init(&validation);
    if (!companion_s3_xiaozhi_session_configure(&validation, config)) {
        return false;
    }
    clear_config(owner);
    if (!copy_field(owner->endpoint_url, sizeof(owner->endpoint_url), config->endpoint_url) ||
        !copy_field(owner->bearer_token, sizeof(owner->bearer_token), config->bearer_token) ||
        !copy_field(owner->device_id, sizeof(owner->device_id), config->device_id) ||
        !copy_field(owner->client_id, sizeof(owner->client_id), config->client_id)) {
        clear_config(owner);
        return false;
    }
    owner->connect_timeout_ms = config->connect_timeout_ms;
    return true;
}

static companion_s3_xiaozhi_session_config_t
pending_config(const companion_s3_xiaozhi_interaction_owner_t *owner) {
    return (companion_s3_xiaozhi_session_config_t){
        .endpoint_url = owner->endpoint_url,
        .bearer_token = owner->bearer_token,
        .device_id = owner->device_id,
        .client_id = owner->client_id,
        .connect_timeout_ms = owner->connect_timeout_ms,
    };
}

bool companion_s3_xiaozhi_interaction_owner_init(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    companion_s3_xiaozhi_interaction_service_t *service) {
    if (owner == NULL || service == NULL || !service->initialized) {
        return false;
    }
    (void)memset(owner, 0, sizeof(*owner));
    owner->service = service;
    owner->initialized = true;
    return true;
}

bool companion_s3_xiaozhi_interaction_owner_provision(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_xiaozhi_session_config_t *config) {
    if (owner == NULL || !owner->initialized || administrator == NULL ||
        administrator->session_id == 0U || owner->provision_pending ||
        !copy_config(owner, config)) {
        return false;
    }
    owner->pending_provision_administrator = *administrator;
    owner->provision_pending = true;
    return true;
}

bool companion_s3_xiaozhi_interaction_owner_request_start(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    const companion_s3_session_grant_t *interaction) {
    if (owner == NULL || !owner->initialized || interaction == NULL ||
        interaction->session_id == 0U || owner->start_pending ||
        owner->service->state != COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED) {
        return false;
    }
    owner->pending_start_grant = *interaction;
    owner->start_pending = true;
    return true;
}

bool companion_s3_xiaozhi_interaction_owner_request_autonomous_start(
    companion_s3_xiaozhi_interaction_owner_t *owner) {
    if (owner == NULL || !owner->initialized || owner->service == NULL ||
        owner->autonomous_start_pending || owner->autonomous_active || owner->start_pending ||
        owner->service->state != COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED) {
        return false;
    }
    owner->autonomous_start_pending = true;
    return true;
}

void companion_s3_xiaozhi_interaction_owner_cancel_autonomous_start(
    companion_s3_xiaozhi_interaction_owner_t *owner) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    owner->autonomous_start_pending = false;
    if (owner->autonomous_active) {
        companion_s3_xiaozhi_interaction_service_force_close(owner->service);
        owner->autonomous_active = false;
    }
}

bool companion_s3_xiaozhi_interaction_owner_request_stop(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    const companion_s3_session_grant_t *interaction) {
    if (owner == NULL || !owner->initialized || interaction == NULL ||
        interaction->session_id == 0U || owner->stop_pending ||
        owner->service->state != COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE) {
        return false;
    }
    owner->pending_stop_grant = *interaction;
    owner->stop_pending = true;
    return true;
}

bool companion_s3_xiaozhi_interaction_owner_request_revoke(
    companion_s3_xiaozhi_interaction_owner_t *owner) {
    if (owner == NULL || !owner->initialized || owner->revoke_pending)
        return false;
    owner->revoke_pending = true;
    return true;
}

static bool process_provision(companion_s3_xiaozhi_interaction_owner_t *owner) {
    companion_s3_xiaozhi_session_config_t config;
    bool configured;

    if (!owner->provision_pending) {
        return true;
    }
    config = pending_config(owner);
    configured = companion_s3_xiaozhi_interaction_service_provision(
        owner->service, &owner->pending_provision_administrator, &config);
    clear_grant(&owner->pending_provision_administrator);
    clear_config(owner);
    owner->provision_pending = false;
    return configured;
}

static bool process_stop(companion_s3_xiaozhi_interaction_owner_t *owner) {
    bool stopped;

    if (!owner->stop_pending) {
        return true;
    }
    stopped =
        companion_s3_xiaozhi_interaction_service_stop(owner->service, &owner->pending_stop_grant);
    clear_grant(&owner->pending_stop_grant);
    owner->stop_pending = false;
    if (!stopped) {
        companion_s3_xiaozhi_interaction_service_force_close(owner->service);
        owner->autonomous_active = false;
        clear_grant(&owner->active_grant);
        return false;
    }
    owner->autonomous_active = false;
    clear_grant(&owner->active_grant);
    return true;
}

static bool process_revoke(companion_s3_xiaozhi_interaction_owner_t *owner) {
    bool revoked;
    if (!owner->revoke_pending)
        return true;
    revoked = companion_s3_xiaozhi_interaction_service_revoke(owner->service);
    owner->revoke_pending = false;
    owner->autonomous_start_pending = false;
    owner->autonomous_active = false;
    clear_grant(&owner->active_grant);
    clear_config(owner);
    return revoked;
}

static bool process_autonomous_start(companion_s3_xiaozhi_interaction_owner_t *owner,
                                     bool network_online, uint32_t now_ms) {
    if (!owner->autonomous_start_pending) {
        return true;
    }
    if (!network_online) {
        return true;
    }
    owner->autonomous_start_pending = false;
    if (!companion_s3_xiaozhi_interaction_service_start_autonomous(owner->service, true, now_ms)) {
        return false;
    }
    owner->autonomous_active = true;
    return true;
}

static bool process_start(companion_s3_xiaozhi_interaction_owner_t *owner, bool network_online,
                          uint32_t now_ms) {
    bool started;

    if (!owner->start_pending) {
        return true;
    }
    started = companion_s3_xiaozhi_interaction_service_start(
        owner->service, &owner->pending_start_grant, network_online, now_ms);
    if (started) {
        owner->active_grant = owner->pending_start_grant;
    }
    clear_grant(&owner->pending_start_grant);
    owner->start_pending = false;
    return started;
}

bool companion_s3_xiaozhi_interaction_owner_step(companion_s3_xiaozhi_interaction_owner_t *owner,
                                                 bool network_online, uint32_t now_ms) {
    if (owner == NULL || !owner->initialized || owner->service == NULL || now_ms == 0U ||
        !process_provision(owner) || !process_stop(owner) || !process_revoke(owner) ||
        !process_autonomous_start(owner, network_online, now_ms) ||
        !process_start(owner, network_online, now_ms)) {
        return false;
    }
    if (owner->service->state != COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE) {
        return true;
    }
    if ((owner->autonomous_active && !companion_s3_xiaozhi_interaction_service_step_autonomous(
                                         owner->service, network_online, now_ms)) ||
        (!owner->autonomous_active &&
         !companion_s3_xiaozhi_interaction_service_step(owner->service, &owner->active_grant,
                                                        network_online, now_ms))) {
        owner->autonomous_active = false;
        clear_grant(&owner->active_grant);
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_interaction_owner_is_active(
    const companion_s3_xiaozhi_interaction_owner_t *owner) {
    return owner != NULL && owner->initialized && owner->service != NULL &&
           (owner->autonomous_active || owner->active_grant.session_id != 0U) &&
           owner->service->state == COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE;
}
