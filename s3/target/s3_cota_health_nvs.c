#include "s3_cota_health_nvs.h"

#include "esp_secure_boot.h"
#include "esp_flash_encrypt.h"
#include "sdkconfig.h"

#include <string.h>

#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
static const char *const namespace_name = "cota_health";
static const char *const keys[2] = {"baseline0", "baseline1"};

static bool protected_nvs(void) {
    return esp_secure_boot_enabled() && esp_flash_encryption_enabled() &&
           esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE;
}

static bool read_slot(void *context, uint8_t slot, uint8_t *wire, size_t bytes) {
    const companion_s3_cota_health_nvs_t *target = context;
    if (target == NULL || !target->initialized || !protected_nvs() || slot > 1U || wire == NULL ||
        bytes != COMPANION_S3_COTA_HEALTH_RECORD_BYTES) {
        return false;
    }
    if (!target->has_handle) {
        memset(wire, UINT8_MAX, bytes);
        return true;
    }
    size_t actual = bytes;
    const esp_err_t result = nvs_get_blob(target->handle, keys[slot], wire, &actual);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        memset(wire, UINT8_MAX, bytes);
        return true;
    }
    return result == ESP_OK && actual == bytes;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *wire, size_t bytes) {
    companion_s3_cota_health_nvs_t *target = context;
    if (target == NULL || !target->initialized || !protected_nvs() || target->pending ||
        slot > 1U || wire == NULL || bytes != COMPANION_S3_COTA_HEALTH_RECORD_BYTES) {
        return false;
    }
    if (!target->writable) {
        nvs_handle_t handle;
        if (nvs_open(namespace_name, NVS_READWRITE, &handle) != ESP_OK) {
            return false;
        }
        if (target->has_handle) {
            nvs_close(target->handle);
        }
        target->handle = handle;
        target->has_handle = true;
        target->writable = true;
    }
    if (nvs_set_blob(target->handle, keys[slot], wire, bytes) != ESP_OK) {
        return false;
    }
    target->pending = true;
    target->pending_slot = slot;
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    companion_s3_cota_health_nvs_t *target = context;
    if (target == NULL || !target->initialized || !protected_nvs() || !target->pending ||
        target->pending_slot != slot || nvs_commit(target->handle) != ESP_OK) {
        return false;
    }
    target->pending = false;
    return true;
}
#endif

void companion_s3_cota_health_nvs_close(companion_s3_cota_health_nvs_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->has_handle) {
        nvs_close(target->handle);
    }
    *target = (companion_s3_cota_health_nvs_t){0};
}

bool companion_s3_cota_health_nvs_open(companion_s3_cota_health_nvs_t *target) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)target;
    return false;
#else
    if (target == NULL || target->initialized || !protected_nvs()) {
        return false;
    }
    nvs_handle_t handle = 0;
    const esp_err_t result = nvs_open(namespace_name, NVS_READONLY, &handle);
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        return false;
    }
    *target = (companion_s3_cota_health_nvs_t){
        .handle = handle,
        .has_handle = result == ESP_OK,
        .initialized = true,
    };
    const companion_s3_cota_health_backend_t backend = {
        .context = target,
        .read = read_slot,
        .write = write_slot,
        .sync = sync_slot,
    };
    if (!companion_s3_cota_runtime_health_init(&target->owner, &backend)) {
        companion_s3_cota_health_nvs_close(target);
        return false;
    }
    return true;
#endif
}
