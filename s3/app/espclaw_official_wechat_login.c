#include "espclaw_official_wechat_login.h"

#include <stdint.h>
#include <string.h>

#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_APP_CONFIG_ACCOUNT_CAPACITY (32U)

static void secure_clear(void *buffer, size_t bytes) {
    volatile uint8_t *target = buffer;

    if (target == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        target[index] = 0U;
    }
}

static bool bounded_length(const char *value, size_t capacity, size_t *length) {
    if (value == NULL || capacity == 0U) {
        return false;
    }
    for (size_t index = 0U; index < capacity; ++index) {
        if (value[index] == '\0') {
            if (length != NULL) {
                *length = index;
            }
            return true;
        }
    }
    return false;
}

static bool bounded_copy(char *destination, size_t destination_capacity, const char *source,
                         size_t source_capacity) {
    size_t length = 0U;

    if (destination == NULL || destination_capacity == 0U ||
        !bounded_length(source, source_capacity, &length) || length >= destination_capacity) {
        return false;
    }
    (void)memcpy(destination, source, length + 1U);
    return true;
}

static bool valid_grant(const companion_s3_session_grant_t *grant) {
    return grant != NULL && grant->role == COMPANION_ROLE_ADMINISTRATOR &&
           grant->session_id != 0U && grant->started_ms != 0U;
}

static bool try_lock(companion_s3_espclaw_official_wechat_login_t *login) {
    return login != NULL && login->initialized &&
           !atomic_flag_test_and_set_explicit(&login->gate, memory_order_acquire);
}

static void unlock(companion_s3_espclaw_official_wechat_login_t *login) {
    atomic_flag_clear_explicit(&login->gate, memory_order_release);
}

static void set_state(companion_s3_espclaw_official_wechat_login_t *login,
                      companion_s3_espclaw_official_wechat_login_state_t state) {
    atomic_store_explicit(&login->state, (unsigned int)state, memory_order_release);
}

static companion_s3_espclaw_official_wechat_login_state_t
load_state(const companion_s3_espclaw_official_wechat_login_t *login) {
    return (companion_s3_espclaw_official_wechat_login_state_t)atomic_load_explicit(
        &login->state, memory_order_acquire);
}

static bool copy_public_status(companion_s3_espclaw_official_wechat_public_status_t *destination,
                               const companion_s3_espclaw_official_wechat_raw_status_t *source) {
    companion_s3_espclaw_official_wechat_public_status_t next = {
        .active = source->active,
        .configured = source->configured,
        .completed = source->completed,
        .persisted = source->persisted,
    };

    if (!bounded_copy(next.session_key, sizeof(next.session_key), source->session_key,
                      sizeof(source->session_key)) ||
        !bounded_copy(next.status, sizeof(next.status), source->status, sizeof(source->status)) ||
        !bounded_copy(next.message, sizeof(next.message), source->message,
                      sizeof(source->message)) ||
        !bounded_copy(next.qr_data_url, sizeof(next.qr_data_url), source->qr_data_url,
                      sizeof(source->qr_data_url))) {
        secure_clear(&next, sizeof(next));
        return false;
    }
    *destination = next;
    return true;
}

static bool set_update(companion_s3_espclaw_provider_request_t *request, size_t index,
                       companion_s3_espclaw_config_field_t field, const char *value,
                       size_t value_capacity) {
    if (request == NULL || index >= COMPANION_S3_ESPCLAW_PROVIDER_MAX_UPDATES ||
        !bounded_copy(request->updates[index].value, sizeof(request->updates[index].value), value,
                      value_capacity)) {
        return false;
    }
    request->updates[index].field = field;
    return true;
}

static bool prepare_request(const companion_s3_espclaw_official_wechat_raw_status_t *raw_status,
                            companion_s3_espclaw_provider_request_t *request) {
    size_t token_length = 0U;
    size_t base_url_length = 0U;
    size_t account_length = 0U;

    if (!bounded_length(raw_status->token, sizeof(raw_status->token), &token_length) ||
        !bounded_length(raw_status->base_url, sizeof(raw_status->base_url), &base_url_length) ||
        !bounded_length(raw_status->account_id, sizeof(raw_status->account_id), &account_length) ||
        token_length == 0U || base_url_length == 0U || account_length == 0U ||
        account_length >= COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_APP_CONFIG_ACCOUNT_CAPACITY) {
        return false;
    }
    *request = (companion_s3_espclaw_provider_request_t){0};
    if (!set_update(request, 0U, COMPANION_S3_ESPCLAW_CONFIG_WECHAT_TOKEN, raw_status->token,
                    sizeof(raw_status->token)) ||
        !set_update(request, 1U, COMPANION_S3_ESPCLAW_CONFIG_WECHAT_BASE_URL, raw_status->base_url,
                    sizeof(raw_status->base_url)) ||
        !set_update(request, 2U, COMPANION_S3_ESPCLAW_CONFIG_WECHAT_ACCOUNT_ID,
                    raw_status->account_id, sizeof(raw_status->account_id))) {
        secure_clear(request, sizeof(*request));
        return false;
    }
    request->update_count = 3U;
    return true;
}

bool companion_s3_espclaw_official_wechat_login_init(
    companion_s3_espclaw_official_wechat_login_t *login) {
    if (login == NULL) {
        return false;
    }
    (void)memset(login, 0, sizeof(*login));
    atomic_init(&login->state, (unsigned int)COMPANION_S3_ESPCLAW_WECHAT_LOGIN_IDLE);
    atomic_flag_clear(&login->gate);
    login->initialized = true;
    return true;
}

bool companion_s3_espclaw_official_wechat_login_begin(
    companion_s3_espclaw_official_wechat_login_t *login,
    const companion_s3_session_grant_t *administrator, bool force) {
    companion_s3_espclaw_official_wechat_login_state_t state;

    if (!valid_grant(administrator) || !try_lock(login)) {
        return false;
    }
    state = load_state(login);
    if (state == COMPANION_S3_ESPCLAW_WECHAT_LOGIN_QUEUE_RESERVED ||
        state == COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING ||
        state == COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING) {
        unlock(login);
        return false;
    }
    if (!force && state != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_IDLE &&
        state != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_PERSISTED &&
        state != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT) {
        unlock(login);
        return false;
    }
    secure_clear(&login->administrator, sizeof(login->administrator));
    secure_clear(&login->public_status, sizeof(login->public_status));
    login->administrator = *administrator;
    set_state(login, COMPANION_S3_ESPCLAW_WECHAT_LOGIN_WAITING);
    unlock(login);
    return true;
}

void companion_s3_espclaw_official_wechat_login_cancel(
    companion_s3_espclaw_official_wechat_login_t *login) {
    if (!try_lock(login)) {
        return;
    }
    secure_clear(&login->administrator, sizeof(login->administrator));
    secure_clear(&login->public_status, sizeof(login->public_status));
    set_state(login, COMPANION_S3_ESPCLAW_WECHAT_LOGIN_IDLE);
    unlock(login);
}

companion_s3_espclaw_official_wechat_observe_result_t
companion_s3_espclaw_official_wechat_login_observe(
    companion_s3_espclaw_official_wechat_login_t *login,
    const companion_s3_espclaw_official_wechat_raw_status_t *raw_status,
    companion_s3_espclaw_provider_request_t *store_request,
    companion_s3_session_grant_t *administrator) {
    companion_s3_espclaw_official_wechat_login_state_t state;
    companion_s3_espclaw_official_wechat_observe_result_t result =
        COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_NO_STORE;

    if (raw_status == NULL || store_request == NULL || administrator == NULL || !try_lock(login)) {
        return COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_REJECTED;
    }
    state = load_state(login);
    if (!copy_public_status(&login->public_status, raw_status)) {
        set_state(login, COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT);
        unlock(login);
        return COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_REJECTED;
    }
    if (raw_status->persisted ||
        (!raw_status->active && !raw_status->completed && raw_status->configured)) {
        /* After reboot cap_im_wechat reconstructs its configured transport
         * from
         * encrypted app_config while its one-shot QR fields are empty.
         * This is a durable
         * session, not a new idle QR flow. */
        login->public_status.persisted = true;
        set_state(login, COMPANION_S3_ESPCLAW_WECHAT_LOGIN_PERSISTED);
    } else if (state == COMPANION_S3_ESPCLAW_WECHAT_LOGIN_WAITING && raw_status->completed) {
        if (!prepare_request(raw_status, store_request)) {
            set_state(login, COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT);
            result = COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_REJECTED;
        } else {
            *administrator = login->administrator;
            set_state(login, COMPANION_S3_ESPCLAW_WECHAT_LOGIN_QUEUE_RESERVED);
            result = COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_STORE_READY;
        }
    } else if (state == COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT) {
        result = COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_REJECTED;
    }
    unlock(login);
    return result;
}

bool companion_s3_espclaw_official_wechat_login_queue_result(
    companion_s3_espclaw_official_wechat_login_t *login, bool queued) {
    if (!try_lock(login)) {
        return false;
    }
    if (load_state(login) != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_QUEUE_RESERVED) {
        unlock(login);
        return false;
    }
    set_state(login, queued ? COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING
                            : COMPANION_S3_ESPCLAW_WECHAT_LOGIN_WAITING);
    unlock(login);
    return true;
}

bool companion_s3_espclaw_official_wechat_login_provider_store_result(
    companion_s3_espclaw_official_wechat_login_t *login, bool stored) {
    if (!try_lock(login)) {
        return false;
    }
    if (load_state(login) != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING) {
        unlock(login);
        return false;
    }
    set_state(login, stored ? COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING
                            : COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT);
    unlock(login);
    return true;
}

bool companion_s3_espclaw_official_wechat_login_needs_mark_persisted(
    const companion_s3_espclaw_official_wechat_login_t *login) {
    return login != NULL && login->initialized &&
           load_state(login) == COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING;
}

bool companion_s3_espclaw_official_wechat_login_mark_result(
    companion_s3_espclaw_official_wechat_login_t *login, bool marked) {
    if (!try_lock(login)) {
        return false;
    }
    if (load_state(login) != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING) {
        unlock(login);
        return false;
    }
    if (marked) {
        login->public_status.persisted = true;
        login->public_status.configured = true;
    }
    set_state(login, marked ? COMPANION_S3_ESPCLAW_WECHAT_LOGIN_PERSISTED
                            : COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT);
    secure_clear(&login->administrator, sizeof(login->administrator));
    unlock(login);
    return true;
}

companion_s3_espclaw_official_wechat_login_state_t companion_s3_espclaw_official_wechat_login_state(
    const companion_s3_espclaw_official_wechat_login_t *login) {
    return login == NULL || !login->initialized ? COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT
                                                : load_state(login);
}

bool companion_s3_espclaw_official_wechat_login_status(
    companion_s3_espclaw_official_wechat_login_t *login,
    companion_s3_espclaw_official_wechat_public_status_t *status) {
    if (status == NULL || !try_lock(login)) {
        return false;
    }
    *status = login->public_status;
    unlock(login);
    return true;
}
