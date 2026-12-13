#include "xiaozhi_activation.h"

#include "cJSON.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bool copy_string(cJSON *object, const char *name, char *destination, size_t capacity,
                        bool *present) {
    cJSON *item;
    size_t bytes;

    if (object == NULL || name == NULL || destination == NULL || capacity < 2U || present == NULL) {
        return false;
    }
    item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (item == NULL) {
        *present = false;
        return true;
    }
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        return false;
    }
    bytes = strlen(item->valuestring);
    if (bytes == 0U || bytes >= capacity) {
        return false;
    }
    (void)memcpy(destination, item->valuestring, bytes + 1U);
    *present = true;
    return true;
}

bool companion_s3_xiaozhi_activation_code_valid(const char *code) {
    size_t index;

    if (code == NULL || strlen(code) != COMPANION_S3_XIAOZHI_ACTIVATION_CODE_MAX) {
        return false;
    }
    for (index = 0U; index < COMPANION_S3_XIAOZHI_ACTIVATION_CODE_MAX; ++index) {
        if (code[index] < '0' || code[index] > '9') {
            return false;
        }
    }
    return true;
}

bool companion_s3_xiaozhi_activation_format_code(
    const companion_s3_xiaozhi_activation_t *activation, char *output, size_t output_capacity,
    size_t *output_bytes) {
    int written;

    if (activation == NULL || output == NULL || output_bytes == NULL || output_capacity == 0U ||
        !activation->has_code || !companion_s3_xiaozhi_activation_code_valid(activation->code)) {
        return false;
    }
    written = snprintf(output, output_capacity, "Xiaozhi activation code: %s", activation->code);
    if (written < 0 || (size_t)written >= output_capacity) {
        output[0] = '\0';
        *output_bytes = 0U;
        return false;
    }
    *output_bytes = (size_t)written;
    return true;
}

bool companion_s3_xiaozhi_activation_parse_response(const char *json, size_t json_bytes,
                                                    companion_s3_xiaozhi_activation_t *activation) {
    cJSON *root;
    cJSON *object;
    cJSON *websocket;

    if (json == NULL || json_bytes == 0U || activation == NULL) {
        return false;
    }
    (void)memset(activation, 0, sizeof(*activation));
    root = cJSON_ParseWithLength(json, json_bytes);
    if (root == NULL || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    object = cJSON_GetObjectItemCaseSensitive(root, "activation");
    if (object != NULL &&
        (!cJSON_IsObject(object) ||
         !copy_string(object, "code", activation->code, sizeof(activation->code),
                      &activation->has_code) ||
         !copy_string(object, "challenge", activation->challenge, sizeof(activation->challenge),
                      &activation->has_challenge) ||
         !copy_string(object, "message", activation->message, sizeof(activation->message),
                      &activation->has_message))) {
        cJSON_Delete(root);
        (void)memset(activation, 0, sizeof(*activation));
        return false;
    }
    websocket = cJSON_GetObjectItemCaseSensitive(root, "websocket");
    if (websocket != NULL &&
        (!cJSON_IsObject(websocket) ||
         !copy_string(websocket, "url", activation->websocket_url,
                      sizeof(activation->websocket_url), &activation->has_websocket_url) ||
         !copy_string(websocket, "token", activation->websocket_token,
                      sizeof(activation->websocket_token), &activation->has_websocket_token) ||
         activation->has_websocket_url != activation->has_websocket_token)) {
        cJSON_Delete(root);
        (void)memset(activation, 0, sizeof(*activation));
        return false;
    }
    if (activation->has_code && !companion_s3_xiaozhi_activation_code_valid(activation->code)) {
        cJSON_Delete(root);
        (void)memset(activation, 0, sizeof(*activation));
        return false;
    }
    cJSON_Delete(root);
    return true;
}

bool companion_s3_xiaozhi_activation_to_session(const companion_s3_xiaozhi_activation_t *activation,
                                                const char *device_id, const char *client_id,
                                                uint32_t connect_timeout_ms,
                                                companion_s3_xiaozhi_session_config_t *session) {
    companion_s3_xiaozhi_session_t validation;

    if (activation == NULL || !activation->has_websocket_url || !activation->has_websocket_token ||
        device_id == NULL || client_id == NULL || session == NULL || connect_timeout_ms == 0U) {
        return false;
    }
    *session = (companion_s3_xiaozhi_session_config_t){
        .endpoint_url = activation->websocket_url,
        .bearer_token = activation->websocket_token,
        .device_id = device_id,
        .client_id = client_id,
        .connect_timeout_ms = connect_timeout_ms,
    };
    companion_s3_xiaozhi_session_init(&validation);
    return companion_s3_xiaozhi_session_configure(&validation, session);
}
