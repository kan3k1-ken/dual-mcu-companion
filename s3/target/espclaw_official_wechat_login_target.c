#include "espclaw_official_wechat_login_target.h"

#include "cap_im_wechat.h"
#include "esp_heap_caps.h"

#include <stdint.h>
#include <string.h>

_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->session_key) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_SESSION_KEY_CAPACITY,
               "official WeChat session key capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->status) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_STATUS_CAPACITY,
               "official WeChat status capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->message) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_MESSAGE_CAPACITY,
               "official WeChat message capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->qr_data_url) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_QR_DATA_CAPACITY,
               "official WeChat QR data capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->account_id) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_ACCOUNT_CAPACITY,
               "official WeChat account capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->user_id) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_USER_CAPACITY,
               "official WeChat user capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->token) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_TOKEN_CAPACITY,
               "official WeChat token capacity changed");
_Static_assert(sizeof(((cap_im_wechat_qr_login_status_t *)0)->base_url) ==
                   COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_BASE_URL_CAPACITY,
               "official WeChat base URL capacity changed");

static void secure_clear(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static bool valid_administrator(const companion_s3_session_grant_t *grant) {
    return grant != NULL && grant->role == COMPANION_ROLE_ADMINISTRATOR &&
           grant->session_id != 0U && grant->started_ms != 0U;
}

static bool try_lock_target(companion_s3_espclaw_official_wechat_login_target_t *target) {
    return target != NULL && target->initialized &&
           !atomic_flag_test_and_set_explicit(&target->gate, memory_order_acquire);
}

static void unlock_target(companion_s3_espclaw_official_wechat_login_target_t *target) {
    atomic_flag_clear_explicit(&target->gate, memory_order_release);
}

static void map_raw_status(const cap_im_wechat_qr_login_status_t *source,
                           companion_s3_espclaw_official_wechat_raw_status_t *destination) {
    *destination = (companion_s3_espclaw_official_wechat_raw_status_t){
        .active = source->active,
        .configured = source->configured,
        .completed = source->completed,
        .persisted = source->persisted,
    };
    (void)memcpy(destination->session_key, source->session_key, sizeof(destination->session_key));
    (void)memcpy(destination->status, source->status, sizeof(destination->status));
    (void)memcpy(destination->message, source->message, sizeof(destination->message));
    (void)memcpy(destination->qr_data_url, source->qr_data_url, sizeof(destination->qr_data_url));
    (void)memcpy(destination->account_id, source->account_id, sizeof(destination->account_id));
    (void)memcpy(destination->user_id, source->user_id, sizeof(destination->user_id));
    (void)memcpy(destination->token, source->token, sizeof(destination->token));
    (void)memcpy(destination->base_url, source->base_url, sizeof(destination->base_url));
}

bool companion_s3_espclaw_official_wechat_login_target_init(
    companion_s3_espclaw_official_wechat_login_target_t *target,
    companion_s3_espclaw_provider_provisioning_owner_t *provider_owner) {
    if (target == NULL || provider_owner == NULL || !provider_owner->initialized) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    if (!companion_s3_espclaw_official_wechat_login_init(&target->login)) {
        return false;
    }
    target->provider_owner = provider_owner;
    atomic_flag_clear(&target->gate);
    target->initialized = true;
    return true;
}

esp_err_t companion_s3_espclaw_official_wechat_login_target_start(
    companion_s3_espclaw_official_wechat_login_target_t *target,
    const companion_s3_session_grant_t *administrator, const char *account_id, bool force) {
    esp_err_t result;

    if (target == NULL || !target->initialized || !valid_administrator(administrator)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!try_lock_target(target)) {
        return ESP_ERR_TIMEOUT;
    }
    if (!companion_s3_espclaw_official_wechat_login_begin(&target->login, administrator, force)) {
        unlock_target(target);
        return ESP_ERR_INVALID_STATE;
    }
    result = cap_im_wechat_qr_login_start(account_id, force);
    if (result != ESP_OK) {
        companion_s3_espclaw_official_wechat_login_cancel(&target->login);
    }
    unlock_target(target);
    return result;
}

esp_err_t companion_s3_espclaw_official_wechat_login_target_get_status(
    companion_s3_espclaw_official_wechat_login_target_t *target,
    companion_s3_espclaw_official_wechat_public_status_t *status) {
    cap_im_wechat_qr_login_status_t *official_status = NULL;
    companion_s3_espclaw_official_wechat_raw_status_t *raw_status = NULL;
    companion_s3_espclaw_provider_request_t *request = NULL;
    companion_s3_session_grant_t administrator = {0};
    companion_s3_espclaw_official_wechat_observe_result_t observed;
    esp_err_t result = ESP_OK;

    if (target == NULL || !target->initialized || status == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!try_lock_target(target)) {
        return ESP_ERR_TIMEOUT;
    }
    official_status =
        heap_caps_calloc(1U, sizeof(*official_status), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    raw_status = heap_caps_calloc(1U, sizeof(*raw_status), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    request = heap_caps_calloc(1U, sizeof(*request), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (official_status == NULL || raw_status == NULL || request == NULL) {
        result = ESP_ERR_NO_MEM;
        goto cleanup;
    }
    result = cap_im_wechat_qr_login_get_status(official_status);
    if (result != ESP_OK) {
        goto cleanup;
    }
    map_raw_status(official_status, raw_status);
    observed = companion_s3_espclaw_official_wechat_login_observe(&target->login, raw_status,
                                                                  request, &administrator);
    if (observed == COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_REJECTED) {
        result = ESP_ERR_INVALID_RESPONSE;
        goto cleanup;
    }
    if (observed == COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_STORE_READY) {
        const bool queued = companion_s3_espclaw_provider_provisioning_owner_queue_configure(
            target->provider_owner, &administrator, request);

        if (!companion_s3_espclaw_official_wechat_login_queue_result(&target->login, queued)) {
            result = ESP_FAIL;
            goto cleanup;
        }
    }
    if (!companion_s3_espclaw_official_wechat_login_status(&target->login, status)) {
        result = ESP_ERR_TIMEOUT;
    }

cleanup:
    secure_clear(&administrator, sizeof(administrator));
    if (request != NULL) {
        secure_clear(request, sizeof(*request));
    }
    if (raw_status != NULL) {
        secure_clear(raw_status, sizeof(*raw_status));
    }
    if (official_status != NULL) {
        secure_clear(official_status, sizeof(*official_status));
    }
    heap_caps_free(request);
    heap_caps_free(raw_status);
    heap_caps_free(official_status);
    unlock_target(target);
    return result;
}

esp_err_t companion_s3_espclaw_official_wechat_login_target_cancel(
    companion_s3_espclaw_official_wechat_login_target_t *target) {
    esp_err_t result;

    if (target == NULL || !target->initialized) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!try_lock_target(target)) {
        return ESP_ERR_TIMEOUT;
    }
    switch (companion_s3_espclaw_official_wechat_login_state(&target->login)) {
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_QUEUE_RESERVED:
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING:
    case COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING:
        unlock_target(target);
        return ESP_ERR_INVALID_STATE;
    default:
        break;
    }
    result = cap_im_wechat_qr_login_cancel();
    if (result == ESP_OK) {
        companion_s3_espclaw_official_wechat_login_cancel(&target->login);
    }
    unlock_target(target);
    return result;
}

bool companion_s3_espclaw_official_wechat_login_target_store_pending(
    const companion_s3_espclaw_official_wechat_login_target_t *target) {
    return target != NULL && target->initialized &&
           companion_s3_espclaw_official_wechat_login_state(&target->login) ==
               COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING;
}

bool companion_s3_espclaw_official_wechat_login_target_after_provider_store(
    companion_s3_espclaw_official_wechat_login_target_t *target, bool stored) {
    esp_err_t mark_result;
    bool completed;

    if (target == NULL || !target->initialized || !try_lock_target(target)) {
        return false;
    }
    if (!companion_s3_espclaw_official_wechat_login_provider_store_result(&target->login, stored)) {
        unlock_target(target);
        return false;
    }
    if (!stored) {
        unlock_target(target);
        return false;
    }
    if (!companion_s3_espclaw_official_wechat_login_needs_mark_persisted(&target->login)) {
        unlock_target(target);
        return false;
    }
    mark_result = cap_im_wechat_qr_login_mark_persisted();
    completed = companion_s3_espclaw_official_wechat_login_mark_result(&target->login,
                                                                       mark_result == ESP_OK) &&
                mark_result == ESP_OK;
    unlock_target(target);
    return completed;
}
