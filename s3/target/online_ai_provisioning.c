#include "online_ai_provisioning.h"

#include <stddef.h>

#include "nvs.h"
#include "nvs_flash.h"

#define COMPANION_S3_ONLINE_AI_NVS_NAMESPACE "companion_ai"
#define COMPANION_S3_ONLINE_AI_NVS_VERSION_KEY "version"
#define COMPANION_S3_ONLINE_AI_NVS_ENDPOINT_KEY "endpoint"
#define COMPANION_S3_ONLINE_AI_NVS_TOKEN_KEY "token"
#define COMPANION_S3_ONLINE_AI_NVS_CERT_KEY "cert"
#define COMPANION_S3_ONLINE_AI_NVS_TIMEOUT_KEY "timeout"
#define COMPANION_S3_ONLINE_AI_NVS_VERSION (1U)

static bool encrypted_storage_enabled(void) {
#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
    return true;
#else
    return false;
#endif
}

static void wipe(char *buffer, size_t bytes) {
    volatile char *volatile_buffer = (volatile char *)buffer;

    if (volatile_buffer == NULL) {
        return;
    }
    for (size_t index = 0U; index < bytes; ++index) {
        volatile_buffer[index] = 0;
    }
}

static bool read_string(nvs_handle_t handle, const char *key, char *buffer, size_t capacity) {
    size_t bytes = capacity;

    return buffer != NULL && capacity > 1U && nvs_get_str(handle, key, buffer, &bytes) == ESP_OK &&
           bytes > 1U && bytes <= capacity && buffer[bytes - 1U] == '\0';
}

static bool invalidate_committed_record(nvs_handle_t handle) {
    const esp_err_t status = nvs_erase_key(handle, COMPANION_S3_ONLINE_AI_NVS_VERSION_KEY);

    return status == ESP_ERR_NVS_NOT_FOUND || (status == ESP_OK && nvs_commit(handle) == ESP_OK);
}

bool companion_s3_online_ai_provisioning_init(void) {
    const esp_err_t status = nvs_flash_init();

    return status == ESP_OK || status == ESP_ERR_NVS_INVALID_STATE;
}

bool companion_s3_online_ai_provisioning_load(companion_s3_online_ai_target_backend_t *backend) {
    char endpoint[COMPANION_S3_ONLINE_AI_ENDPOINT_URL_MAX + 1U] = {0};
    char token[COMPANION_S3_ONLINE_AI_BEARER_TOKEN_MAX + 1U] = {0};
    char certificate[COMPANION_S3_ONLINE_AI_SERVER_CERT_MAX + 1U] = {0};
    companion_s3_online_ai_target_config_t config;
    nvs_handle_t handle;
    uint32_t version = 0U;
    uint32_t timeout_ms = 0U;
    bool loaded = false;

    if (!encrypted_storage_enabled() || backend == NULL ||
        nvs_open(COMPANION_S3_ONLINE_AI_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_get_u32(handle, COMPANION_S3_ONLINE_AI_NVS_VERSION_KEY, &version) == ESP_OK &&
        version == COMPANION_S3_ONLINE_AI_NVS_VERSION &&
        read_string(handle, COMPANION_S3_ONLINE_AI_NVS_ENDPOINT_KEY, endpoint, sizeof(endpoint)) &&
        read_string(handle, COMPANION_S3_ONLINE_AI_NVS_TOKEN_KEY, token, sizeof(token)) &&
        read_string(handle, COMPANION_S3_ONLINE_AI_NVS_CERT_KEY, certificate,
                    sizeof(certificate)) &&
        nvs_get_u32(handle, COMPANION_S3_ONLINE_AI_NVS_TIMEOUT_KEY, &timeout_ms) == ESP_OK) {
        config = (companion_s3_online_ai_target_config_t){
            .endpoint_url = endpoint,
            .bearer_token = token,
            .server_cert_pem = certificate,
            .timeout_ms = timeout_ms,
        };
        loaded = companion_s3_online_ai_target_backend_configure(backend, &config);
    }
    nvs_close(handle);
    wipe(endpoint, sizeof(endpoint));
    wipe(token, sizeof(token));
    wipe(certificate, sizeof(certificate));
    return loaded;
}

bool companion_s3_online_ai_provisioning_store(
    companion_s3_online_ai_target_backend_t *backend,
    const companion_s3_online_ai_target_config_t *config) {
    companion_s3_online_ai_credentials_t validation;
    const companion_s3_online_ai_credentials_input_t input = {
        .endpoint_url = config == NULL ? NULL : config->endpoint_url,
        .bearer_token = config == NULL ? NULL : config->bearer_token,
        .server_cert_pem = config == NULL ? NULL : config->server_cert_pem,
        .timeout_ms = config == NULL ? 0U : config->timeout_ms,
    };
    nvs_handle_t handle;

    companion_s3_online_ai_credentials_init(&validation);
    if (!encrypted_storage_enabled() || backend == NULL || config == NULL ||
        !companion_s3_online_ai_credentials_set(&validation, &input)) {
        return false;
    }
    companion_s3_online_ai_credentials_clear(&validation);
    if (nvs_open(COMPANION_S3_ONLINE_AI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (!invalidate_committed_record(handle) ||
        nvs_set_str(handle, COMPANION_S3_ONLINE_AI_NVS_ENDPOINT_KEY, config->endpoint_url) !=
            ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ONLINE_AI_NVS_TOKEN_KEY, config->bearer_token) != ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_ONLINE_AI_NVS_CERT_KEY, config->server_cert_pem) !=
            ESP_OK ||
        nvs_set_u32(handle, COMPANION_S3_ONLINE_AI_NVS_TIMEOUT_KEY, config->timeout_ms) != ESP_OK ||
        nvs_set_u32(handle, COMPANION_S3_ONLINE_AI_NVS_VERSION_KEY,
                    COMPANION_S3_ONLINE_AI_NVS_VERSION) != ESP_OK ||
        nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return companion_s3_online_ai_target_backend_configure(backend, config);
}

bool companion_s3_online_ai_provisioning_clear(companion_s3_online_ai_target_backend_t *backend) {
    nvs_handle_t handle;

    if (backend == NULL ||
        nvs_open(COMPANION_S3_ONLINE_AI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_erase_all(handle) != ESP_OK || nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    companion_s3_online_ai_target_backend_clear(backend);
    return true;
}
