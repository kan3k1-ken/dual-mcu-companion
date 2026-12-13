#include "owner_identity_target.h"

#include "esp_random.h"
#include "mbedtls/pkcs5.h"
#include "nvs.h"
#include "sdkconfig.h"

#include <string.h>

#define OWNER_NVS_NAMESPACE "owner_v1"
#define OWNER_NVS_RECORD_KEY "record"

static void wipe(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;
    while (length != 0U) {
        *bytes++ = 0U;
        --length;
    }
}

static companion_s3_owner_load_result_t load_record(void *context,
                                                    companion_s3_owner_record_t *record) {
    (void)context;
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)record;
    return COMPANION_S3_OWNER_LOAD_ERROR;
#else
    nvs_handle_t handle;
    const esp_err_t opened = nvs_open(OWNER_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (opened == ESP_ERR_NVS_NOT_FOUND) {
        return COMPANION_S3_OWNER_LOAD_EMPTY;
    }
    if (opened != ESP_OK) {
        return COMPANION_S3_OWNER_LOAD_ERROR;
    }
    size_t length = sizeof(*record);
    const esp_err_t loaded = nvs_get_blob(handle, OWNER_NVS_RECORD_KEY, record, &length);
    nvs_close(handle);
    if (loaded == ESP_ERR_NVS_NOT_FOUND) {
        return COMPANION_S3_OWNER_LOAD_EMPTY;
    }
    return loaded == ESP_OK && length == sizeof(*record) ? COMPANION_S3_OWNER_LOAD_OK
                                                         : COMPANION_S3_OWNER_LOAD_ERROR;
#endif
}

static bool save_record(void *context, const companion_s3_owner_record_t *record) {
    nvs_handle_t handle;
    companion_s3_owner_record_t verified = {0};
    if (nvs_open(OWNER_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    const bool committed =
        nvs_set_blob(handle, OWNER_NVS_RECORD_KEY, record, sizeof(*record)) == ESP_OK &&
        nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    const bool matched = committed &&
                         load_record(context, &verified) == COMPANION_S3_OWNER_LOAD_OK &&
                         memcmp(record, &verified, sizeof(verified)) == 0;
    wipe(&verified, sizeof(verified));
    return matched;
}

static bool random_bytes(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    esp_fill_random(bytes, length);
    return true;
}

static bool derive_pin(void *context, const char *pin, const uint8_t *salt, uint8_t *verifier) {
    (void)context;
    return mbedtls_pkcs5_pbkdf2_hmac_ext(
               MBEDTLS_MD_SHA256, (const unsigned char *)pin, COMPANION_S3_OWNER_PIN_DIGITS, salt,
               COMPANION_S3_OWNER_SALT_BYTES, COMPANION_S3_OWNER_PIN_ITERATIONS,
               COMPANION_S3_OWNER_VERIFIER_BYTES, verifier) == 0;
}

static bool send_owner(void *context, const companion_uart_owner_provision_frame_t *request) {
    companion_s3_owner_identity_target_t *target = context;
    return companion_s3_u5_uart_backend_send_owner(target->uart, request);
}

static bool next_session(void *context, uint32_t *session_id) {
    companion_s3_owner_identity_target_t *target = context;
    return target->next_session_id(target->session_context, session_id);
}

static bool lock_target(companion_s3_owner_identity_target_t *target, TickType_t wait) {
    return target != NULL && target->mutex != NULL && xSemaphoreTake(target->mutex, wait) == pdTRUE;
}

bool companion_s3_owner_identity_target_init(
    companion_s3_owner_identity_target_t *target, companion_s3_u5_uart_backend_t *uart,
    bool (*next_session_id)(void *context, uint32_t *session_id), void *session_context) {
    if (target == NULL || uart == NULL || next_session_id == NULL) {
        return false;
    }
    *target = (companion_s3_owner_identity_target_t){
        .uart = uart, .next_session_id = next_session_id, .session_context = session_context};
    target->mutex = xSemaphoreCreateMutexStatic(&target->mutex_storage);
    const companion_s3_owner_config_t config = {
        .context = target,
        .load = load_record,
        .save = save_record,
        .random_bytes = random_bytes,
        .derive_pin = derive_pin,
        .send_owner = send_owner,
        .next_session_id = next_session,
    };
    return target->mutex != NULL && companion_s3_owner_identity_init(&target->identity, &config);
}

const char *companion_s3_owner_identity_target_begin(companion_s3_owner_identity_target_t *target,
                                                     companion_s3_administrator_pairing_t *pairing,
                                                     const char *proof, size_t proof_length,
                                                     const char *pin, size_t pin_length,
                                                     const uint8_t *name, size_t name_length,
                                                     uint32_t now_ms) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason =
        companion_s3_owner_identity_begin(&target->identity, pairing, proof, proof_length, pin,
                                          pin_length, name, name_length, now_ms);
    (void)xSemaphoreGive(target->mutex);
    return reason;
}

const char *companion_s3_owner_identity_target_login(
    companion_s3_owner_identity_target_t *target, const char *pin, size_t pin_length,
    uint32_t now_ms, companion_s3_session_grant_t *grant,
    char name[COMPANION_UART_OWNER_PROVISION_NAME_BYTES + 1U]) {
    *grant = (companion_s3_session_grant_t){0};
    memset(name, 0, COMPANION_UART_OWNER_PROVISION_NAME_BYTES + 1U);
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return "RESOURCE_BUSY";
    }
    const char *reason =
        companion_s3_owner_identity_login(&target->identity, pin, pin_length, now_ms, grant);
    if (strcmp(reason, "OK") == 0) {
        memcpy(name, target->identity.record.name, target->identity.record.name_length);
    }
    (void)xSemaphoreGive(target->mutex);
    return reason;
}

bool companion_s3_owner_identity_target_status(companion_s3_owner_identity_target_t *target,
                                               companion_s3_owner_state_t *state,
                                               const char **reason) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return false;
    }
    *state = target->identity.state;
    *reason = target->identity.reason;
    (void)xSemaphoreGive(target->mutex);
    return true;
}

bool companion_s3_owner_identity_target_matches_pin(companion_s3_owner_identity_target_t *target,
                                                    const char *pin, size_t pin_length,
                                                    bool *matched) {
    bool ok;
    if (matched == NULL || !lock_target(target, pdMS_TO_TICKS(1000U))) {
        return false;
    }
    ok = companion_s3_owner_identity_matches_pin(&target->identity, pin, pin_length, matched);
    (void)xSemaphoreGive(target->mutex);
    return ok;
}

void companion_s3_owner_identity_target_clear_login_failure(
    companion_s3_owner_identity_target_t *target) {
    if (!lock_target(target, pdMS_TO_TICKS(1000U))) {
        return;
    }
    companion_s3_owner_identity_clear_login_failure(&target->identity);
    (void)xSemaphoreGive(target->mutex);
}

void companion_s3_owner_identity_target_service(companion_s3_owner_identity_target_t *target,
                                                uint32_t now_ms) {
    if (!lock_target(target, 0)) {
        return;
    }
    companion_uart_owner_result_frame_t result;
    while (companion_s3_u5_uart_backend_take_owner_result(target->uart, &result)) {
        companion_s3_owner_identity_receive(&target->identity, &result);
    }
    companion_s3_owner_identity_poll(&target->identity, now_ms);
    if (target->pin_result_pending &&
        companion_s3_u5_uart_backend_send_pin_result(target->uart, &target->pin_result)) {
        target->pin_result_pending = false;
    }
    companion_uart_pin_verify_frame_t pin_request;
    if (!target->pin_result_pending &&
        companion_s3_u5_uart_backend_take_pin_verify(target->uart, &pin_request)) {
        companion_s3_owner_identity_verify_local_pin(&target->identity, &pin_request, now_ms,
                                                     &target->pin_result);
        wipe(&pin_request, sizeof(pin_request));
        target->pin_result_pending = true;
    }
    (void)xSemaphoreGive(target->mutex);
}
