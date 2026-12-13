#include "xiaozhi_activation_target.h"

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include <stdio.h>
#include <string.h>

#define COMPANION_S3_XIAOZHI_DEFAULT_OTA_URL "https://api.tenclass.net/xiaozhi/ota/"

static const char *const TAG = "xiaozhi_ota";

typedef struct {
    companion_s3_xiaozhi_activation_target_t *target;
} response_context_t;

static esp_err_t on_http_event(esp_http_client_event_t *event) {
    response_context_t *context;
    size_t bytes;

    if (event == NULL || event->user_data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    context = (response_context_t *)event->user_data;
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data == NULL || event->data_len <= 0) {
        return ESP_OK;
    }
    bytes = (size_t)event->data_len;
    if (context->target == NULL ||
        context->target->response_bytes + bytes > COMPANION_S3_XIAOZHI_OTA_RESPONSE_MAX) {
        return ESP_ERR_NO_MEM;
    }
    (void)memcpy(&context->target->response[context->target->response_bytes], event->data, bytes);
    context->target->response_bytes += bytes;
    context->target->response[context->target->response_bytes] = '\0';
    return ESP_OK;
}

static bool copy_bounded(char *destination, size_t capacity, const char *source) {
    size_t bytes;

    if (destination == NULL || capacity < 2U || source == NULL) {
        return false;
    }
    bytes = strlen(source);
    if (bytes == 0U || bytes >= capacity) {
        return false;
    }
    (void)memcpy(destination, source, bytes + 1U);
    return true;
}

static bool post_json(companion_s3_xiaozhi_activation_target_t *target, const char *url,
                      const char *body, size_t body_bytes, int *status) {
    esp_http_client_config_t config;
    esp_http_client_handle_t client;
    response_context_t context;
    char activation_version[8];
    int written;
    esp_err_t result;

    if (target == NULL || url == NULL || body == NULL || body_bytes == 0U || status == NULL) {
        return false;
    }
    target->response_bytes = 0U;
    (void)memset(target->response, 0, sizeof(target->response));
    context = (response_context_t){.target = target};
    config = (esp_http_client_config_t){
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 30000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = on_http_event,
        .user_data = &context,
    };
    client = esp_http_client_init(&config);
    if (client == NULL) {
        return false;
    }
    written = snprintf(activation_version, sizeof(activation_version), "%u", 1U);
    result = written <= 0 || (size_t)written >= sizeof(activation_version)
                 ? ESP_FAIL
                 : esp_http_client_set_header(client, "Activation-Version", activation_version);
    if (result == ESP_OK) {
        result = esp_http_client_set_header(client, "Device-Id", target->device_id);
    }
    if (result == ESP_OK) {
        result = esp_http_client_set_header(client, "Client-Id", target->client_id);
    }
    if (result == ESP_OK) {
        result = esp_http_client_set_header(client, "Content-Type", "application/json");
    }
    if (result == ESP_OK) {
        result = esp_http_client_set_header(client, "Accept-Language", "zh-CN");
    }
    if (result == ESP_OK) {
        result = esp_http_client_set_header(client, "User-Agent", "companion-core-s3/1");
    }
    if (result == ESP_OK) {
        result = esp_http_client_set_post_field(client, body, (int)body_bytes);
    }
    if (result == ESP_OK) {
        result = esp_http_client_perform(client);
    }
    *status = result == ESP_OK ? esp_http_client_get_status_code(client) : 0;
    if (result != ESP_OK || *status < 200 || *status >= 300) {
        ESP_LOGW(TAG, "OTA POST failed result=%s status=%d response_bytes=%u",
                 esp_err_to_name(result), *status, (unsigned)target->response_bytes);
        if (target->response_bytes > 0U) {
            const size_t diagnostic_bytes =
                target->response_bytes > 96U ? 96U : target->response_bytes;
            ESP_LOGW(TAG, "OTA provider diagnostic=%.*s", (int)diagnostic_bytes, target->response);
        }
    }
    (void)esp_http_client_close(client);
    (void)esp_http_client_cleanup(client);
    return result == ESP_OK && *status >= 200 && *status < 300;
}

static bool join_activate_url(const char *base, char *url, size_t capacity) {
    int written;

    if (base == NULL || url == NULL || capacity < 12U) {
        return false;
    }
    written = snprintf(url, capacity, "%s%s", base,
                       base[strlen(base) - 1U] == '/' ? "activate" : "/activate");
    return written > 0 && (size_t)written < capacity;
}

bool companion_s3_xiaozhi_activation_target_init(companion_s3_xiaozhi_activation_target_t *target,
                                                 const char *ota_url, const char *device_id,
                                                 const char *client_id) {
    if (target == NULL ||
        !copy_bounded(target->ota_url, sizeof(target->ota_url),
                      ota_url == NULL ? COMPANION_S3_XIAOZHI_DEFAULT_OTA_URL : ota_url) ||
        !copy_bounded(target->device_id, sizeof(target->device_id), device_id) ||
        !copy_bounded(target->client_id, sizeof(target->client_id), client_id)) {
        return false;
    }
    (void)memset(&target->state, 0, sizeof(target->state));
    companion_s3_xiaozhi_activation_state_init(&target->state);
    target->response_bytes = 0U;
    target->initialized = true;
    return true;
}

bool companion_s3_xiaozhi_activation_target_check(companion_s3_xiaozhi_activation_target_t *target,
                                                  const char *system_info_json,
                                                  size_t system_info_bytes) {
    int status;

    if (target == NULL || !target->initialized || system_info_json == NULL ||
        system_info_bytes == 0U ||
        !post_json(target, target->ota_url, system_info_json, system_info_bytes, &status) ||
        status != 200 ||
        !companion_s3_xiaozhi_activation_state_begin(&target->state, (const char *)target->response,
                                                     target->response_bytes)) {
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_activation_target_activate(
    companion_s3_xiaozhi_activation_target_t *target) {
    char url[COMPANION_S3_XIAOZHI_OTA_URL_MAX + 16U];
    int status;

    if (target == NULL || !target->initialized ||
        (target->state.state != COMPANION_S3_XIAOZHI_ACTIVATION_CODE_AVAILABLE &&
         target->state.state != COMPANION_S3_XIAOZHI_ACTIVATION_WAITING_FOR_BINDING) ||
        !join_activate_url(target->ota_url, url, sizeof(url)) ||
        !post_json(target, url, "{}", 2U, &status)) {
        return false;
    }
    return companion_s3_xiaozhi_activation_state_on_activate_status(&target->state, status);
}

const companion_s3_xiaozhi_activation_t *companion_s3_xiaozhi_activation_target_code(
    const companion_s3_xiaozhi_activation_target_t *target) {
    return target == NULL || !target->initialized ||
                   !companion_s3_xiaozhi_activation_state_has_code(&target->state)
               ? NULL
               : &target->state.response;
}

bool companion_s3_xiaozhi_activation_target_session(
    const companion_s3_xiaozhi_activation_target_t *target, uint32_t connect_timeout_ms,
    companion_s3_xiaozhi_session_config_t *session) {
    if (target == NULL || !target->initialized ||
        target->state.state != COMPANION_S3_XIAOZHI_ACTIVATION_ACTIVE) {
        return false;
    }
    return companion_s3_xiaozhi_activation_state_to_session(
        &target->state, target->device_id, target->client_id, connect_timeout_ms, session);
}
