#include "wifi_provisioning.h"

#include <stddef.h>

#include "nvs.h"
#include "nvs_flash.h"

#define COMPANION_S3_WIFI_NVS_NAMESPACE "companion_wifi"
#define COMPANION_S3_WIFI_NVS_VERSION_KEY "version"
#define COMPANION_S3_WIFI_NVS_SSID_KEY "ssid"
#define COMPANION_S3_WIFI_NVS_PASSWORD_KEY "password"
#define COMPANION_S3_WIFI_NVS_VERSION (1U)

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

bool companion_s3_wifi_provisioning_init(void) {
    const esp_err_t status = nvs_flash_init();

    return encrypted_storage_enabled() && (status == ESP_OK || status == ESP_ERR_NVS_INVALID_STATE);
}

bool companion_s3_wifi_provisioning_load(companion_s3_wifi_credentials_t *credentials) {
    char ssid[COMPANION_S3_WIFI_SSID_MAX_BYTES + 1U] = {0};
    char password[COMPANION_S3_WIFI_PASSWORD_MAX_BYTES + 1U] = {0};
    const companion_s3_wifi_credentials_input_t input = {
        .ssid = ssid,
        .password = password,
    };
    nvs_handle_t handle;
    uint32_t version = 0U;
    bool loaded = false;

    if (!encrypted_storage_enabled() || credentials == NULL) {
        return false;
    }
    companion_s3_wifi_credentials_clear(credentials);
    if (nvs_open(COMPANION_S3_WIFI_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_get_u32(handle, COMPANION_S3_WIFI_NVS_VERSION_KEY, &version) == ESP_OK &&
        version == COMPANION_S3_WIFI_NVS_VERSION &&
        read_string(handle, COMPANION_S3_WIFI_NVS_SSID_KEY, ssid, sizeof(ssid)) &&
        read_string(handle, COMPANION_S3_WIFI_NVS_PASSWORD_KEY, password, sizeof(password))) {
        loaded = companion_s3_wifi_credentials_set(credentials, &input);
    }
    nvs_close(handle);
    wipe(ssid, sizeof(ssid));
    wipe(password, sizeof(password));
    return loaded;
}

bool companion_s3_wifi_provisioning_store(
    const companion_s3_wifi_credentials_t *credentials,
    const companion_s3_provisioning_authorization_t *authorization) {
    nvs_handle_t handle;

    if (!encrypted_storage_enabled() ||
        !companion_s3_provisioning_authorization_is_valid(authorization) ||
        !companion_s3_wifi_credentials_is_configured(credentials) ||
        nvs_open(COMPANION_S3_WIFI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_set_str(handle, COMPANION_S3_WIFI_NVS_SSID_KEY, credentials->ssid) != ESP_OK ||
        nvs_set_str(handle, COMPANION_S3_WIFI_NVS_PASSWORD_KEY, credentials->password) != ESP_OK ||
        nvs_set_u32(handle, COMPANION_S3_WIFI_NVS_VERSION_KEY, COMPANION_S3_WIFI_NVS_VERSION) !=
            ESP_OK ||
        nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}

bool companion_s3_wifi_provisioning_clear(
    const companion_s3_provisioning_authorization_t *authorization) {
    nvs_handle_t handle;

    if (!encrypted_storage_enabled() ||
        !companion_s3_provisioning_authorization_is_valid(authorization) ||
        nvs_open(COMPANION_S3_WIFI_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_erase_all(handle) != ESP_OK || nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}
