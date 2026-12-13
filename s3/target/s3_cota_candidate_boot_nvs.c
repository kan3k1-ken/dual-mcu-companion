#include "s3_cota_candidate_boot_nvs.h"

#include "sdkconfig.h"

#include <string.h>

static const char *const namespace_name = "cota_boot";
static const char *const slot_keys[2] = {"boot0", "boot1"};

static bool can_write(const companion_s3_cota_candidate_boot_nvs_t *target) {
    return target->write_allowed == NULL || target->write_allowed(target->context);
}

static bool read_slot(const void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    const companion_s3_cota_candidate_boot_nvs_t *target = context;
    size_t actual = length;
    esp_err_t result;
    if (target == NULL || !target->initialized || slot > 1U || bytes == NULL ||
        length != COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES) {
        return false;
    }
    if (!target->has_handle) {
        memset(bytes, UINT8_MAX, length);
        return true;
    }
    result = nvs_get_blob(target->handle, slot_keys[slot], bytes, &actual);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        memset(bytes, UINT8_MAX, length);
        return true;
    }
    return result == ESP_OK && actual == length;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    companion_s3_cota_candidate_boot_nvs_t *target = context;
    nvs_handle_t handle;
    if (target == NULL || !target->initialized || target->pending || slot > 1U || bytes == NULL ||
        length != COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES) {
        return false;
    }
    if (!can_write(target)) {
        return false;
    }
    if (!target->writable) {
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
    if (!can_write(target) ||
        nvs_set_blob(target->handle, slot_keys[slot], bytes, length) != ESP_OK) {
        return false;
    }
    target->pending = true;
    target->pending_slot = slot;
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    companion_s3_cota_candidate_boot_nvs_t *target = context;
    if (target == NULL || !target->initialized || !target->pending ||
        slot != target->pending_slot || !can_write(target) ||
        nvs_commit(target->handle) != ESP_OK) {
        return false;
    }
    target->pending = false;
    return true;
}

void companion_s3_cota_candidate_boot_nvs_close(companion_s3_cota_candidate_boot_nvs_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->has_handle) {
        nvs_close(target->handle);
    }
    *target = (companion_s3_cota_candidate_boot_nvs_t){0};
}

bool companion_s3_cota_candidate_boot_nvs_open(companion_s3_cota_candidate_boot_nvs_t *target) {
    return companion_s3_cota_candidate_boot_nvs_open_guarded(target, NULL, NULL);
}

bool companion_s3_cota_candidate_boot_nvs_open_guarded(
    companion_s3_cota_candidate_boot_nvs_t *target, bool (*write_allowed)(void *), void *context) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)target;
    (void)write_allowed;
    (void)context;
    return false;
#else
    nvs_handle_t handle = 0;
    esp_err_t result;
    companion_s3_cota_candidate_boot_backend_t backend;
    if (target == NULL || target->initialized) {
        return false;
    }
    result = nvs_open(namespace_name, NVS_READONLY, &handle);
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        return false;
    }
    *target = (companion_s3_cota_candidate_boot_nvs_t){
        .write_allowed = write_allowed,
        .context = context,
        .handle = handle,
        .has_handle = result == ESP_OK,
        .initialized = true,
    };
    backend = (companion_s3_cota_candidate_boot_backend_t){
        .context = target,
        .read = read_slot,
        .write = write_slot,
        .sync = sync_slot,
    };
    if (!companion_s3_cota_candidate_boot_journal_init(&target->journal, &backend)) {
        companion_s3_cota_candidate_boot_nvs_close(target);
        return false;
    }
    return true;
#endif
}

bool companion_s3_cota_candidate_boot_nvs_record(
    companion_s3_cota_candidate_boot_nvs_t *target,
    const companion_s3_cota_candidate_boot_identity_t *identity, uint8_t *attempts) {
    return target != NULL && target->initialized &&
           companion_s3_cota_candidate_boot_journal_record(&target->journal, identity, attempts);
}
