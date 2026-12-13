#include "xiaozhi_interaction_service.h"

#include <string.h>

static bool callbacks_valid(const companion_s3_xiaozhi_interaction_callbacks_t *callbacks) {
    return callbacks != NULL && callbacks->authorize != NULL && callbacks->restore != NULL &&
           callbacks->store != NULL && callbacks->configure != NULL && callbacks->connect != NULL &&
           callbacks->poll != NULL && callbacks->close != NULL;
}

static bool config_valid(const companion_s3_xiaozhi_session_config_t *config) {
    companion_s3_xiaozhi_session_t validation;

    companion_s3_xiaozhi_session_init(&validation);
    return companion_s3_xiaozhi_session_configure(&validation, config);
}

static bool session_authorized(const companion_s3_xiaozhi_interaction_service_t *service,
                               const companion_s3_session_grant_t *grant,
                               bool require_administrator) {
    return service != NULL && service->initialized && grant != NULL && grant->session_id != 0U &&
           service->callbacks.authorize(service->callbacks.context, grant, require_administrator);
}

static bool interaction_role_allowed(const companion_s3_session_grant_t *grant) {
    return grant != NULL &&
           (grant->role == COMPANION_ROLE_MEMBER || grant->role == COMPANION_ROLE_ADMINISTRATOR);
}

void companion_s3_xiaozhi_interaction_service_force_close(
    companion_s3_xiaozhi_interaction_service_t *service) {
    if (service == NULL || !service->initialized) {
        return;
    }
    if (service->state == COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE) {
        service->active_session_id = 0U;
        return;
    }
    service->callbacks.close(service->callbacks.context);
    service->active_session_id = 0U;
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED;
}

bool companion_s3_xiaozhi_interaction_service_revoke(
    companion_s3_xiaozhi_interaction_service_t *service) {
    if (service == NULL || !service->initialized || service->callbacks.clear == NULL)
        return false;
    companion_s3_xiaozhi_interaction_service_force_close(service);
    if (!service->callbacks.clear(service->callbacks.context))
        return false;
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE;
    service->active_session_id = 0U;
    return true;
}

bool companion_s3_xiaozhi_interaction_service_init(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_xiaozhi_interaction_callbacks_t *callbacks) {
    if (service == NULL || !callbacks_valid(callbacks)) {
        return false;
    }
    (void)memset(service, 0, sizeof(*service));
    service->callbacks = *callbacks;
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE;
    service->initialized = true;
    return true;
}

bool companion_s3_xiaozhi_interaction_service_restore(
    companion_s3_xiaozhi_interaction_service_t *service) {
    if (service == NULL || !service->initialized ||
        service->state != COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE ||
        !service->callbacks.restore(service->callbacks.context)) {
        return false;
    }
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED;
    return true;
}

bool companion_s3_xiaozhi_interaction_service_provision(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_xiaozhi_session_config_t *config) {
    if (!session_authorized(service, administrator, true) || !config_valid(config)) {
        return false;
    }
    if (service->state == COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE) {
        companion_s3_xiaozhi_interaction_service_force_close(service);
    }
    if (!service->callbacks.store(service->callbacks.context, config) ||
        !service->callbacks.configure(service->callbacks.context, config)) {
        service->callbacks.close(service->callbacks.context);
        service->active_session_id = 0U;
        service->state = COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE;
        return false;
    }
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED;
    return true;
}

bool companion_s3_xiaozhi_interaction_service_start(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *interaction, bool network_online, uint32_t now_ms) {
    if (service == NULL || !service->initialized ||
        service->state != COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED || !network_online ||
        now_ms == 0U || !interaction_role_allowed(interaction) ||
        !session_authorized(service, interaction, false)) {
        return false;
    }
    if (!service->callbacks.connect(service->callbacks.context, now_ms)) {
        service->callbacks.close(service->callbacks.context);
        return false;
    }
    service->active_session_id = interaction->session_id;
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE;
    return true;
}

bool companion_s3_xiaozhi_interaction_service_start_autonomous(
    companion_s3_xiaozhi_interaction_service_t *service, bool network_online, uint32_t now_ms) {
    if (service == NULL || !service->initialized ||
        service->state != COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED || !network_online ||
        now_ms == 0U) {
        return false;
    }
    if (!service->callbacks.connect(service->callbacks.context, now_ms)) {
        service->callbacks.close(service->callbacks.context);
        return false;
    }
    service->active_session_id = 0U;
    service->state = COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE;
    return true;
}

bool companion_s3_xiaozhi_interaction_service_step(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *interaction, bool network_online, uint32_t now_ms) {
    if (service == NULL || !service->initialized ||
        service->state != COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE || interaction == NULL ||
        interaction->session_id != service->active_session_id) {
        return false;
    }
    if (!network_online || now_ms == 0U || !session_authorized(service, interaction, false) ||
        !service->callbacks.poll(service->callbacks.context, now_ms)) {
        companion_s3_xiaozhi_interaction_service_force_close(service);
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_interaction_service_step_autonomous(
    companion_s3_xiaozhi_interaction_service_t *service, bool network_online, uint32_t now_ms) {
    if (service == NULL || !service->initialized ||
        service->state != COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE ||
        service->active_session_id != 0U) {
        return false;
    }
    if (!network_online || now_ms == 0U ||
        !service->callbacks.poll(service->callbacks.context, now_ms)) {
        companion_s3_xiaozhi_interaction_service_force_close(service);
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_interaction_service_stop(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *interaction) {
    const bool owner = service != NULL && interaction != NULL &&
                       interaction->session_id == service->active_session_id;

    if (service == NULL || !service->initialized ||
        service->state != COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE ||
        (!owner && !session_authorized(service, interaction, true)) ||
        (owner && !session_authorized(service, interaction, false))) {
        return false;
    }
    companion_s3_xiaozhi_interaction_service_force_close(service);
    return true;
}
