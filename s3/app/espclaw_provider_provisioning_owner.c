#include "espclaw_provider_provisioning_owner.h"

#include <string.h>

static void secure_clear(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static bool valid_grant(const companion_s3_session_grant_t *grant) {
    return grant != NULL && grant->role == COMPANION_ROLE_ADMINISTRATOR &&
           grant->session_id != 0U && grant->started_ms != 0U;
}

static bool try_lock(companion_s3_espclaw_provider_provisioning_owner_t *owner) {
    return owner != NULL && !atomic_flag_test_and_set_explicit(&owner->gate, memory_order_acquire);
}

static void unlock(companion_s3_espclaw_provider_provisioning_owner_t *owner) {
    atomic_flag_clear_explicit(&owner->gate, memory_order_release);
}

static void clear_pending(companion_s3_espclaw_provider_provisioning_owner_t *owner,
                          companion_s3_espclaw_provider_provisioning_owner_state_t next_state) {
    if (owner == NULL) {
        return;
    }
    secure_clear(&owner->pending_grant, sizeof(owner->pending_grant));
    secure_clear(&owner->pending_request, sizeof(owner->pending_request));
    atomic_store_explicit(&owner->state, (unsigned int)next_state, memory_order_release);
}

static void apply_status(companion_s3_espclaw_provider_provisioning_owner_t *owner,
                         const companion_s3_espclaw_provider_status_t *status) {
    atomic_store_explicit(&owner->llm_configured, status->llm_configured, memory_order_release);
    atomic_store_explicit(&owner->qq_configured, status->qq_configured, memory_order_release);
    atomic_store_explicit(&owner->feishu_configured, status->feishu_configured,
                          memory_order_release);
    atomic_store_explicit(&owner->telegram_configured, status->telegram_configured,
                          memory_order_release);
    atomic_store_explicit(&owner->wechat_configured, status->wechat_configured,
                          memory_order_release);
    atomic_store_explicit(&owner->brave_configured, status->brave_configured, memory_order_release);
    atomic_store_explicit(&owner->tavily_configured, status->tavily_configured,
                          memory_order_release);
}

bool companion_s3_espclaw_provider_provisioning_owner_init(
    companion_s3_espclaw_provider_provisioning_owner_t *owner,
    const companion_s3_espclaw_provider_provisioning_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->authorize == NULL || config->store == NULL ||
        config->clear == NULL) {
        return false;
    }
    (void)memset(owner, 0, sizeof(*owner));
    owner->callbacks = *config;
    atomic_init(&owner->state, (unsigned int)COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE);
    atomic_init(&owner->llm_configured, config->initial_status.llm_configured);
    atomic_init(&owner->qq_configured, config->initial_status.qq_configured);
    atomic_init(&owner->feishu_configured, config->initial_status.feishu_configured);
    atomic_init(&owner->telegram_configured, config->initial_status.telegram_configured);
    atomic_init(&owner->wechat_configured, config->initial_status.wechat_configured);
    atomic_init(&owner->brave_configured, config->initial_status.brave_configured);
    atomic_init(&owner->tavily_configured, config->initial_status.tavily_configured);
    atomic_init(&owner->restart_required, false);
    atomic_flag_clear(&owner->gate);
    owner->initialized = true;
    return true;
}

bool companion_s3_espclaw_provider_provisioning_owner_queue_configure(
    companion_s3_espclaw_provider_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_espclaw_provider_request_t *request) {
    bool queued = false;

    if (owner == NULL || !owner->initialized || !valid_grant(administrator) ||
        !companion_s3_espclaw_provider_request_is_valid(request) || !try_lock(owner)) {
        return false;
    }
    if (atomic_load_explicit(&owner->state, memory_order_relaxed) ==
        (unsigned int)COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE) {
        owner->pending_grant = *administrator;
        owner->pending_request = *request;
        atomic_store_explicit(&owner->state,
                              (unsigned int)COMPANION_S3_ESPCLAW_PROVIDER_OWNER_CONFIGURE_PENDING,
                              memory_order_release);
        queued = true;
    }
    unlock(owner);
    return queued;
}

bool companion_s3_espclaw_provider_provisioning_owner_queue_revoke(
    companion_s3_espclaw_provider_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator) {
    bool queued = false;

    if (owner == NULL || !owner->initialized || !valid_grant(administrator) || !try_lock(owner)) {
        return false;
    }
    if (atomic_load_explicit(&owner->state, memory_order_relaxed) ==
        (unsigned int)COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE) {
        owner->pending_grant = *administrator;
        atomic_store_explicit(&owner->state,
                              (unsigned int)COMPANION_S3_ESPCLAW_PROVIDER_OWNER_REVOKE_PENDING,
                              memory_order_release);
        queued = true;
    }
    unlock(owner);
    return queued;
}

bool companion_s3_espclaw_provider_provisioning_owner_step(
    companion_s3_espclaw_provider_provisioning_owner_t *owner, uint32_t now_ms) {
    companion_s3_espclaw_provider_provisioning_owner_state_t state;
    companion_s3_espclaw_provider_status_t status = {0};
    bool completed;

    if (owner == NULL || !owner->initialized || now_ms == 0U) {
        return false;
    }
    state = companion_s3_espclaw_provider_provisioning_owner_state(owner);
    if (state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE) {
        return true;
    }
    if (state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT || !try_lock(owner)) {
        return state != COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT;
    }
    state = companion_s3_espclaw_provider_provisioning_owner_state(owner);
    if (state != COMPANION_S3_ESPCLAW_PROVIDER_OWNER_CONFIGURE_PENDING &&
        state != COMPANION_S3_ESPCLAW_PROVIDER_OWNER_REVOKE_PENDING) {
        unlock(owner);
        return state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE;
    }
    if (!owner->callbacks.authorize(owner->callbacks.context, &owner->pending_grant, true)) {
        clear_pending(owner, COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE);
        unlock(owner);
        return false;
    }
    completed =
        state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_REVOKE_PENDING
            ? owner->callbacks.clear(owner->callbacks.context, &status)
            : owner->callbacks.store(owner->callbacks.context, &owner->pending_request, &status);
    if (!completed) {
        clear_pending(owner, COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT);
        unlock(owner);
        return false;
    }
    apply_status(owner, &status);
    atomic_store_explicit(&owner->restart_required, true, memory_order_release);
    clear_pending(owner, COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE);
    unlock(owner);
    return true;
}

companion_s3_espclaw_provider_provisioning_owner_state_t
companion_s3_espclaw_provider_provisioning_owner_state(
    const companion_s3_espclaw_provider_provisioning_owner_t *owner) {
    return owner == NULL || !owner->initialized
               ? COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT
               : (companion_s3_espclaw_provider_provisioning_owner_state_t)atomic_load_explicit(
                     &owner->state, memory_order_acquire);
}

void companion_s3_espclaw_provider_provisioning_owner_status(
    const companion_s3_espclaw_provider_provisioning_owner_t *owner,
    companion_s3_espclaw_provider_status_t *status) {
    if (status == NULL) {
        return;
    }
    *status = (companion_s3_espclaw_provider_status_t){0};
    if (owner == NULL || !owner->initialized) {
        return;
    }
    status->llm_configured = atomic_load_explicit(&owner->llm_configured, memory_order_acquire);
    status->qq_configured = atomic_load_explicit(&owner->qq_configured, memory_order_acquire);
    status->feishu_configured =
        atomic_load_explicit(&owner->feishu_configured, memory_order_acquire);
    status->telegram_configured =
        atomic_load_explicit(&owner->telegram_configured, memory_order_acquire);
    status->wechat_configured =
        atomic_load_explicit(&owner->wechat_configured, memory_order_acquire);
    status->brave_configured = atomic_load_explicit(&owner->brave_configured, memory_order_acquire);
    status->tavily_configured =
        atomic_load_explicit(&owner->tavily_configured, memory_order_acquire);
    status->restart_required = atomic_load_explicit(&owner->restart_required, memory_order_acquire);
}

bool companion_s3_espclaw_provider_provisioning_owner_restart_required(
    const companion_s3_espclaw_provider_provisioning_owner_t *owner) {
    return owner != NULL && owner->initialized &&
           atomic_load_explicit(&owner->restart_required, memory_order_acquire);
}
