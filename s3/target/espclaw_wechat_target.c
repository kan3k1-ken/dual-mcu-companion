#include "espclaw_wechat_target.h"

#include "esp_http_client.h"
#include "esp_log.h"
#include "nvs.h"

#include <stdio.h>
#include <string.h>

static const char *const TAG = "espclaw_wechat";
static const char *const k_qr_host = "https://ilinkai.weixin.qq.com";

#define COMPANION_S3_ESPCLAW_WECHAT_NVS_NAMESPACE "espclaw_wechat"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION_KEY "version"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_BASE_URL_KEY "base_url"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_TOKEN_KEY "token"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_CERT_KEY "cert"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_QR_API_KEY "qr_api"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_CURSOR_KEY "cursor"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_BOT_ID_KEY "bot_id"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_USER_ID_KEY "user_id"
#define COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION (1U)

static bool encrypted_storage_enabled(void) {
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    return true;
#else
    return false;
#endif
}

static void wipe(char *buffer, size_t bytes) {
    volatile char *value = (volatile char *)buffer;

    if (value != NULL) {
        for (size_t index = 0U; index < bytes; ++index) {
            value[index] = 0;
        }
    }
}

static bool read_string(nvs_handle_t handle, const char *key, char *buffer, size_t capacity) {
    size_t bytes = capacity;

    return buffer != NULL && capacity > 1U && nvs_get_str(handle, key, buffer, &bytes) == ESP_OK &&
           bytes > 1U && bytes <= capacity && buffer[bytes - 1U] == '\0';
}

static bool erase_version(nvs_handle_t handle) {
    const esp_err_t status = nvs_erase_key(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION_KEY);

    return status == ESP_ERR_NVS_NOT_FOUND || (status == ESP_OK && nvs_commit(handle) == ESP_OK);
}

typedef struct {
    uint8_t *buffer;
    size_t capacity;
    size_t length;
} response_context_t;

static esp_err_t on_http_event(esp_http_client_event_t *event) {
    response_context_t *context;
    size_t bytes;

    if (event == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    context = (response_context_t *)event->user_data;
    if (context == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data == NULL || event->data_len <= 0) {
        return ESP_OK;
    }
    bytes = (size_t)event->data_len;
    if (context->length + bytes >= context->capacity) {
        return ESP_ERR_NO_MEM;
    }
    (void)memcpy(&context->buffer[context->length], event->data, bytes);
    context->length += bytes;
    context->buffer[context->length] = 0U;
    return ESP_OK;
}

static bool copy_bounded(char *destination, size_t capacity, const char *source) {
    size_t length;

    if (destination == NULL || source == NULL || capacity == 0U) {
        return false;
    }
    length = strnlen(source, capacity);
    if (length == 0U || length >= capacity) {
        return false;
    }
    (void)memcpy(destination, source, length + 1U);
    return true;
}

static bool valid_url(const char *url) {
    return url != NULL && strncmp(url, "https://", 8U) == 0 &&
           strnlen(url, COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY) <
               COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY;
}

static bool normalize_https_base(const char *host_or_url, char *out, size_t capacity) {
    int written;

    if (host_or_url == NULL || out == NULL || capacity == 0U || host_or_url[0] == '\0') {
        return false;
    }
    if (strncmp(host_or_url, "https://", 8U) == 0) {
        return copy_bounded(out, capacity, host_or_url);
    }
    written = snprintf(out, capacity, "https://%s", host_or_url);
    return written > 0 && (size_t)written < capacity;
}

static bool join_url(const char *base, const char *path, char *out, size_t capacity) {
    int written;

    if (!valid_url(base) || path == NULL || out == NULL || capacity == 0U) {
        return false;
    }
    written = snprintf(out, capacity, "%s%s", base, path);
    return written > 0 && (size_t)written < capacity;
}

static bool perform_json(companion_s3_espclaw_wechat_target_t *target, const char *url,
                         const char *body, size_t body_length, bool authenticated) {
    esp_http_client_config_t config;
    esp_http_client_handle_t client;
    response_context_t response;
    char authorization[COMPANION_S3_ESPCLAW_WECHAT_TOKEN_CAPACITY + 16U];
    int written;
    esp_err_t status;
    int http_status;

    if (target == NULL || !target->configured || url == NULL || body == NULL || body_length == 0U ||
        body_length > COMPANION_S3_ESPCLAW_WECHAT_REQUEST_CAPACITY ||
        target->server_cert_pem[0] == '\0') {
        return false;
    }
    response = (response_context_t){
        .buffer = target->response,
        .capacity = sizeof(target->response),
    };
    config = (esp_http_client_config_t){
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = target->timeout_ms,
        .cert_pem = target->server_cert_pem,
        .event_handler = on_http_event,
        .user_data = &response,
    };
    client = esp_http_client_init(&config);
    if (client == NULL) {
        return false;
    }
    status = esp_http_client_set_header(client, "Content-Type", "application/json");
    if (status == ESP_OK && authenticated) {
        status = esp_http_client_set_header(client, "AuthorizationType", "ilink_bot_token");
    }
    if (status == ESP_OK && authenticated) {
        written = snprintf(authorization, sizeof(authorization), "Bearer %s", target->bot_token);
        if (written <= 0 || (size_t)written >= sizeof(authorization)) {
            status = ESP_ERR_INVALID_SIZE;
        } else {
            status = esp_http_client_set_header(client, "Authorization", authorization);
        }
    }
    if (status == ESP_OK) {
        status = esp_http_client_set_post_field(client, body, (int)body_length);
    }
    if (status == ESP_OK) {
        status = esp_http_client_perform(client);
    }
    http_status = esp_http_client_get_status_code(client);
    (void)esp_http_client_close(client);
    (void)esp_http_client_cleanup(client);
    if (status != ESP_OK || http_status < 200 || http_status >= 300) {
        ESP_LOGW(TAG, "HTTPS request failed status=%d err=%s", http_status,
                 esp_err_to_name(status));
        return false;
    }
    target->response_length = response.length;
    return response.length > 0U;
}

bool companion_s3_espclaw_wechat_target_init(
    companion_s3_espclaw_wechat_target_t *target,
    const companion_s3_espclaw_wechat_target_config_t *config) {
    if (target == NULL) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    target->initialized = true;
    return config == NULL || companion_s3_espclaw_wechat_target_configure(target, config);
}

bool companion_s3_espclaw_wechat_target_configure(
    companion_s3_espclaw_wechat_target_t *target,
    const companion_s3_espclaw_wechat_target_config_t *config) {
    if (target == NULL || !target->initialized || config == NULL || !valid_url(config->base_url) ||
        config->bot_token == NULL || config->server_cert_pem == NULL ||
        strnlen(config->bot_token, sizeof(target->bot_token)) >= sizeof(target->bot_token) ||
        strnlen(config->server_cert_pem, sizeof(target->server_cert_pem)) >=
            sizeof(target->server_cert_pem) ||
        config->timeout_ms == 0U ||
        config->timeout_ms > COMPANION_S3_ESPCLAW_WECHAT_TIMEOUT_MS_MAX ||
        !copy_bounded(target->base_url, sizeof(target->base_url), config->base_url) ||
        !copy_bounded(target->bot_token, sizeof(target->bot_token), config->bot_token) ||
        !copy_bounded(target->server_cert_pem, sizeof(target->server_cert_pem),
                      config->server_cert_pem)) {
        return false;
    }
    target->timeout_ms = config->timeout_ms;
    if (config->on_message != NULL) {
        target->on_message = config->on_message;
        target->context = config->context;
    }
    target->configured = true;
    target->qr_started = false;
    target->authenticated = false;
    return true;
}

bool companion_s3_espclaw_wechat_target_bind_message_handler(
    companion_s3_espclaw_wechat_target_t *target, companion_s3_espclaw_wechat_message_fn on_message,
    void *context) {
    if (target == NULL || !target->initialized || on_message == NULL) {
        return false;
    }
    target->on_message = on_message;
    target->context = context;
    return true;
}

bool companion_s3_espclaw_wechat_target_qr_start(companion_s3_espclaw_wechat_target_t *target,
                                                 companion_s3_espclaw_wechat_qr_t *qr) {
    char url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY];
    static const char body[] = "{\"bot_type\":3}";

    if (target == NULL || qr == NULL || !target->configured ||
        !join_url(k_qr_host, "/ilink/bot/get_bot_qrcode?bot_type=3", url, sizeof(url)) ||
        !perform_json(target, url, body, sizeof(body) - 1U, false) ||
        !companion_s3_espclaw_wechat_parse_qr_start((const char *)target->response,
                                                    target->response_length, qr)) {
        return false;
    }
    (void)copy_bounded(target->qrcode, sizeof(target->qrcode), qr->qrcode);
    (void)copy_bounded(target->qr_api_base_url, sizeof(target->qr_api_base_url), k_qr_host);
    target->qr_started = true;
    return true;
}

bool companion_s3_espclaw_wechat_target_qr_status(companion_s3_espclaw_wechat_target_t *target,
                                                  companion_s3_espclaw_wechat_qr_t *qr) {
    char url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY + 128U];
    char body[2];
    int written;

    if (target == NULL || qr == NULL || !target->configured || !target->qr_started ||
        target->qrcode[0] == '\0') {
        return false;
    }
    written = snprintf(url, sizeof(url), "%s/ilink/bot/get_qrcode_status?qrcode=%s",
                       target->qr_api_base_url[0] != '\0' ? target->qr_api_base_url : k_qr_host,
                       target->qrcode);
    if (written <= 0 || (size_t)written >= sizeof(url)) {
        return false;
    }
    body[0] = '{';
    body[1] = '}';
    if (!perform_json(target, url, body, sizeof(body), false) ||
        !companion_s3_espclaw_wechat_parse_qr_status((const char *)target->response,
                                                     target->response_length, qr)) {
        return false;
    }
    if (qr->redirect_host[0] != '\0' &&
        !normalize_https_base(qr->redirect_host, target->qr_api_base_url,
                              sizeof(target->qr_api_base_url))) {
        return false;
    }
    if (qr->status == COMPANION_S3_ESPCLAW_WECHAT_QR_CONFIRMED && qr->base_url[0] != '\0' &&
        qr->bot_token[0] != '\0') {
        if (!copy_bounded(target->base_url, sizeof(target->base_url), qr->base_url) ||
            !copy_bounded(target->bot_token, sizeof(target->bot_token), qr->bot_token)) {
            return false;
        }
        target->authenticated = true;
        (void)copy_bounded(target->bot_id, sizeof(target->bot_id), qr->ilink_bot_id);
        (void)copy_bounded(target->user_id, sizeof(target->user_id), qr->ilink_user_id);
        if (!companion_s3_espclaw_wechat_target_persist_session(target)) {
            ESP_LOGW(TAG,
                     "confirmed WeChat session was not persisted; keeping runtime fail-closed");
            target->authenticated = false;
            return false;
        }
    }
    return true;
}

bool companion_s3_espclaw_wechat_target_poll(companion_s3_espclaw_wechat_target_t *target) {
    companion_s3_espclaw_wechat_poll_t poll;
    size_t length = 0U;
    char url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY + 64U];

    if (target == NULL || !target->configured || !target->authenticated ||
        target->on_message == NULL ||
        !join_url(target->base_url, companion_s3_espclaw_wechat_updates_endpoint(), url,
                  sizeof(url)) ||
        !companion_s3_espclaw_wechat_build_updates_request(target->cursor, target->request,
                                                           sizeof(target->request), &length) ||
        !perform_json(target, url, target->request, length, true) ||
        !companion_s3_espclaw_wechat_parse_poll((const char *)target->response,
                                                target->response_length, &poll)) {
        return false;
    }
    if (!copy_bounded(target->cursor, sizeof(target->cursor), poll.next_cursor)) {
        return false;
    }
    if (!poll.has_message ||
        !companion_s3_espclaw_wechat_poll_accept_message(&target->dedup, &poll)) {
        return true;
    }
    /* The QR-confirmed ilink_user_id is the only accepted WeChat sender. A
     * different sender still advances the official cursor, but never reaches
     * the local Agent/extension boundary. */
    if (target->user_id[0] == '\0' || poll.message.sender_id[0] == '\0' ||
        strcmp(target->user_id, poll.message.sender_id) != 0 || target->on_message == NULL) {
        return target->user_id[0] != '\0' && poll.message.sender_id[0] != '\0' &&
               strcmp(target->user_id, poll.message.sender_id) != 0;
    }
    return target->on_message(target->context, &poll.message);
}

bool companion_s3_espclaw_wechat_target_send_text(companion_s3_espclaw_wechat_target_t *target,
                                                  const char *chat_id, const char *context_token,
                                                  const char *text) {
    char url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY + 64U];
    size_t length = 0U;

    return target != NULL && target->configured && target->authenticated &&
           join_url(target->base_url, companion_s3_espclaw_wechat_send_endpoint(), url,
                    sizeof(url)) &&
           companion_s3_espclaw_wechat_build_text_message_request(
               chat_id, context_token, text, target->request, sizeof(target->request), &length) &&
           perform_json(target, url, target->request, length, true);
}

bool companion_s3_espclaw_wechat_target_persist_session(
    const companion_s3_espclaw_wechat_target_t *target) {
    nvs_handle_t handle;

    if (!encrypted_storage_enabled() || target == NULL || !target->configured ||
        !target->authenticated || target->base_url[0] == '\0' || target->bot_token[0] == '\0' ||
        target->server_cert_pem[0] == '\0' || target->user_id[0] == '\0' ||
        nvs_open(COMPANION_S3_ESPCLAW_WECHAT_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (!erase_version(handle) ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_BASE_URL_KEY, target->base_url) !=
            ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_TOKEN_KEY, target->bot_token) !=
            ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_CERT_KEY, target->server_cert_pem) !=
            ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_QR_API_KEY, target->qr_api_base_url) !=
            ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_CURSOR_KEY, target->cursor) != ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_BOT_ID_KEY, target->bot_id) != ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_USER_ID_KEY, target->user_id) !=
            ESP_OK ||
        nvs_set_u32(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION_KEY,
                    COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION) != ESP_OK ||
        nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}

bool companion_s3_espclaw_wechat_target_restore_session(
    companion_s3_espclaw_wechat_target_t *target) {
    char base_url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY] = {0};
    char token[COMPANION_S3_ESPCLAW_WECHAT_TOKEN_CAPACITY] = {0};
    char cert[COMPANION_S3_ESPCLAW_WECHAT_CERT_CAPACITY] = {0};
    char qr_api[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY] = {0};
    char cursor[COMPANION_S3_ESPCLAW_WECHAT_CURSOR_CAPACITY] = {0};
    char bot_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY] = {0};
    char user_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY] = {0};
    nvs_handle_t handle;
    uint32_t version = 0U;
    bool restored = false;

    if (!encrypted_storage_enabled() || target == NULL || !target->initialized ||
        nvs_open(COMPANION_S3_ESPCLAW_WECHAT_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_get_u32(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION_KEY, &version) == ESP_OK &&
        version == COMPANION_S3_ESPCLAW_WECHAT_NVS_VERSION &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_BASE_URL_KEY, base_url,
                    sizeof(base_url)) &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_TOKEN_KEY, token, sizeof(token)) &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_CERT_KEY, cert, sizeof(cert)) &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_QR_API_KEY, qr_api, sizeof(qr_api)) &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_CURSOR_KEY, cursor, sizeof(cursor)) &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_BOT_ID_KEY, bot_id, sizeof(bot_id)) &&
        read_string(handle, COMPANION_S3_ESPCLAW_WECHAT_NVS_USER_ID_KEY, user_id,
                    sizeof(user_id)) &&
        valid_url(base_url) && valid_url(qr_api) && token[0] != '\0' && cert[0] != '\0' &&
        user_id[0] != '\0') {
        if (copy_bounded(target->base_url, sizeof(target->base_url), base_url) &&
            copy_bounded(target->bot_token, sizeof(target->bot_token), token) &&
            copy_bounded(target->server_cert_pem, sizeof(target->server_cert_pem), cert) &&
            copy_bounded(target->qr_api_base_url, sizeof(target->qr_api_base_url), qr_api) &&
            copy_bounded(target->cursor, sizeof(target->cursor), cursor) &&
            copy_bounded(target->bot_id, sizeof(target->bot_id), bot_id) &&
            copy_bounded(target->user_id, sizeof(target->user_id), user_id)) {
            target->configured = true;
            target->authenticated = true;
            target->qr_started = false;
            restored = true;
        }
    }
    nvs_close(handle);
    wipe(base_url, sizeof(base_url));
    wipe(token, sizeof(token));
    wipe(cert, sizeof(cert));
    wipe(qr_api, sizeof(qr_api));
    wipe(cursor, sizeof(cursor));
    wipe(bot_id, sizeof(bot_id));
    wipe(user_id, sizeof(user_id));
    return restored;
}

bool companion_s3_espclaw_wechat_target_clear_session(void) {
    nvs_handle_t handle;

    if (!encrypted_storage_enabled() ||
        nvs_open(COMPANION_S3_ESPCLAW_WECHAT_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_erase_all(handle) != ESP_OK || nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}
