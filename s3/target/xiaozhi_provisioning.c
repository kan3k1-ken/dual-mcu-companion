#include "xiaozhi_provisioning.h"

#include <stddef.h>

#include "nvs.h"
#include "nvs_flash.h"

#define COMPANION_S3_XIAOZHI_NVS_NAMESPACE "xiaozhi_cfg"
#define COMPANION_S3_XIAOZHI_NVS_VERSION_KEY "version"
#define COMPANION_S3_XIAOZHI_NVS_ENDPOINT_KEY "endpoint"
#define COMPANION_S3_XIAOZHI_NVS_TOKEN_KEY "token"
#define COMPANION_S3_XIAOZHI_NVS_DEVICE_ID_KEY "device_id"
#define COMPANION_S3_XIAOZHI_NVS_CLIENT_ID_KEY "client_id"
#define COMPANION_S3_XIAOZHI_NVS_TIMEOUT_KEY "timeout"
#define COMPANION_S3_XIAOZHI_NVS_VERSION (1U)

static bool encrypted_storage_enabled(void) {
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    return true;
#else
    return false;
#endif
}

static void wipe(char *buffer, size_t bytes) {
    volatile char *volatile_buffer = (volatile char *)buffer;

    if (volatile_buffer != NULL) {
        for (size_t index = 0U; index < bytes; ++index) {
            volatile_buffer[index] = 0;
        }
    }
}

static bool read_string(nvs_handle_t handle, const char *key, char *buffer, size_t capacity) {
    size_t bytes = capacity;

    return buffer != NULL && capacity > 1U && nvs_get_str(handle, key, buffer, &bytes) == ESP_OK &&
           bytes > 1U && bytes <= capacity && buffer[bytes - 1U] == '\0';
}

static bool config_valid(const companion_s3_xiaozhi_session_config_t *config) {
    companion_s3_xiaozhi_session_t validation;

    companion_s3_xiaozhi_session_init(&validation);
    return companion_s3_xiaozhi_session_configure(&validation, config);
}

/* A partial replacement must never retain the old committed-version marker:
 * load() treats that marker as the only proof that all credentials belong to
 * one committed record. */
static bool invalidate_committed_record(nvs_handle_t handle) {
    const esp_err_t status = nvs_erase_key(handle, COMPANION_S3_XIAOZHI_NVS_VERSION_KEY);

    return status == ESP_ERR_NVS_NOT_FOUND || (status == ESP_OK && nvs_commit(handle) == ESP_OK);
}

bool companion_s3_xiaozhi_provisioning_init(void) {
    const esp_err_t status = nvs_flash_init();

    return status == ESP_OK || status == ESP_ERR_NVS_INVALID_STATE;
}

bool companion_s3_xiaozhi_provisioning_load(companion_s3_xiaozhi_target_t *target) {
    char endpoint[COMPANION_S3_XIAOZHI_ENDPOINT_MAX + 1U] = {0};
    char token[COMPANION_S3_XIAOZHI_TOKEN_MAX + 1U] = {0};
    char device_id[COMPANION_S3_XIAOZHI_DEVICE_ID_MAX + 1U] = {0};
    char client_id[COMPANION_S3_XIAOZHI_CLIENT_ID_MAX + 1U] = {0};
    companion_s3_xiaozhi_session_config_t session = {0};
    companion_s3_xiaozhi_target_config_t config = {0};
    nvs_handle_t handle;
    uint32_t version = 0U;
    uint32_t timeout_ms = 0U;
    bool loaded = false;

    if (!encrypted_storage_enabled() || target == NULL ||
        nvs_open(COMPANION_S3_XIAOZHI_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_get_u32(handle, COMPANION_S3_XIAOZHI_NVS_VERSION_KEY, &version) == ESP_OK &&
        version == COMPANION_S3_XIAOZHI_NVS_VERSION &&
        read_string(handle, COMPANION_S3_XIAOZHI_NVS_ENDPOINT_KEY, endpoint, sizeof(endpoint)) &&
        read_string(handle, COMPANION_S3_XIAOZHI_NVS_TOKEN_KEY, token, sizeof(token)) &&
        read_string(handle, COMPANION_S3_XIAOZHI_NVS_DEVICE_ID_KEY, device_id, sizeof(device_id)) &&
        read_string(handle, COMPANION_S3_XIAOZHI_NVS_CLIENT_ID_KEY, client_id, sizeof(client_id)) &&
        nvs_get_u32(handle, COMPANION_S3_XIAOZHI_NVS_TIMEOUT_KEY, &timeout_ms) == ESP_OK) {
        session = (companion_s3_xiaozhi_session_config_t){
            .endpoint_url = endpoint,
            .bearer_token = token,
            .device_id = device_id,
            .client_id = client_id,
            .connect_timeout_ms = timeout_ms,
        };
        config = (companion_s3_xiaozhi_target_config_t){
            .session = session,
            .use_esp_idf_certificate_bundle = true,
        };
        loaded = companion_s3_xiaozhi_target_configure(target, &config);
    }
    nvs_close(handle);
    wipe(endpoint, sizeof(endpoint));
    wipe(token, sizeof(token));
    wipe(device_id, sizeof(device_id));
    wipe(client_id, sizeof(client_id));
    return loaded;
}

bool companion_s3_xiaozhi_provisioning_store(const companion_s3_xiaozhi_session_config_t *config) {
    nvs_handle_t handle;

    if (!encrypted_storage_enabled() || !config_valid(config) ||
        nvs_open(COMPANION_S3_XIAOZHI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (!invalidate_committed_record(handle) ||
        nvs_set_str(handle, COMPANION_S3_XIAOZHI_NVS_ENDPOINT_KEY, config->endpoint_url) !=
            ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_XIAOZHI_NVS_TOKEN_KEY, config->bearer_token) != ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_XIAOZHI_NVS_DEVICE_ID_KEY, config->device_id) != ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_XIAOZHI_NVS_CLIENT_ID_KEY, config->client_id) != ESP_OK ||
        nvs_set_u32(handle, COMPANION_S3_XIAOZHI_NVS_TIMEOUT_KEY, config->connect_timeout_ms) !=
            ESP_OK ||
        nvs_set_u32(handle, COMPANION_S3_XIAOZHI_NVS_VERSION_KEY,
                    COMPANION_S3_XIAOZHI_NVS_VERSION) != ESP_OK ||
        nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}

bool companion_s3_xiaozhi_provisioning_clear(void) {
    nvs_handle_t handle;

    if (nvs_open(COMPANION_S3_XIAOZHI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_erase_all(handle) != ESP_OK || nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}
