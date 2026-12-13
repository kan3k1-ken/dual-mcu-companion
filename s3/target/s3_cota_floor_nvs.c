#include "s3_cota_floor_nvs.h"

#include "sdkconfig.h"

#include <string.h>

static const char *const namespace_name = "cota_floor";
static const char *const keys[2] = {"floor0", "floor1"};

static bool read_slot(const void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    const companion_s3_cota_floor_nvs_t *target = context;
    size_t actual = length;
    return target != NULL && target->initialized && target->has_handle && slot < 2U &&
           bytes != NULL && length == COMPANION_S3_COTA_FLOOR_RECORD_BYTES &&
           nvs_get_blob(target->handle, keys[slot], bytes, &actual) == ESP_OK && actual == length;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    companion_s3_cota_floor_nvs_t *target = context;
    nvs_handle_t writable;
    if (target == NULL || !target->initialized || target->pending || slot > 1U || bytes == NULL ||
        length != COMPANION_S3_COTA_FLOOR_RECORD_BYTES) {
        return false;
    }
    if (!target->writable) {
        if (nvs_open(namespace_name, NVS_READWRITE, &writable) != ESP_OK) {
            return false;
        }
        nvs_close(target->handle);
        target->handle = writable;
        target->writable = true;
    }
    if (nvs_set_blob(target->handle, keys[slot], bytes, length) != ESP_OK) {
        return false;
    }
    target->pending = true;
    target->pending_slot = slot;
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    companion_s3_cota_floor_nvs_t *target = context;
    if (target == NULL || !target->initialized || !target->pending ||
        target->pending_slot != slot || nvs_commit(target->handle) != ESP_OK) {
        return false;
    }
    target->pending = false;
    return true;
}

void companion_s3_cota_floor_nvs_close(companion_s3_cota_floor_nvs_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->has_handle) {
        nvs_close(target->handle);
    }
    *target = (companion_s3_cota_floor_nvs_t){0};
}

bool companion_s3_cota_floor_nvs_open(companion_s3_cota_floor_nvs_t *target) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)target;
    return false;
#else
    companion_s3_cota_floor_backend_t backend;
    if (target == NULL || target->initialized || target->has_handle) {
        return false;
    }
    *target = (companion_s3_cota_floor_nvs_t){0};
    if (nvs_open(namespace_name, NVS_READONLY, &target->handle) != ESP_OK) {
        return false;
    }
    target->has_handle = true;
    target->initialized = true;
    backend = (companion_s3_cota_floor_backend_t){
        .context = target, .read = read_slot, .write = write_slot, .sync = sync_slot};
    if (!companion_s3_cota_floor_journal_init(&target->journal, &backend)) {
        companion_s3_cota_floor_nvs_close(target);
        return false;
    }
    return true;
#endif
}

bool companion_s3_cota_floor_nvs_snapshot(companion_s3_cota_floor_nvs_t *target,
                                          companion_s3_cota_floor_snapshot_t *snapshot) {
    return target != NULL && target->initialized &&
           companion_s3_cota_floor_journal_snapshot(&target->journal, snapshot);
}

bool companion_s3_cota_floor_nvs_advance(companion_s3_cota_floor_nvs_t *target,
                                         uint32_t expected_floor, uint32_t next_floor,
                                         uint32_t transaction_id, const uint8_t decision_sha256[32],
                                         companion_s3_cota_floor_authorize_fn authorize,
                                         void *authorize_context,
                                         companion_s3_cota_floor_snapshot_t *snapshot) {
    return target != NULL && target->initialized &&
           companion_s3_cota_floor_journal_advance(&target->journal, expected_floor, next_floor,
                                                   transaction_id, decision_sha256, authorize,
                                                   authorize_context, snapshot);
}
