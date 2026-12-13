#include "s3_cota_decision_nvs.h"

#include "sdkconfig.h"

#include <mbedtls/sha256.h>

#include <string.h>

static const char *const keys[2] = {"decision0", "decision1"};

static bool read_slot(const void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    const companion_s3_cota_decision_nvs_t *target = context;
    size_t actual = length;
    esp_err_t result;
    if (target == NULL || !target->initialized || slot > 1U || bytes == NULL ||
        length != COMPANION_S3_COTA_DECISION_RECORD_BYTES) {
        return false;
    }
    if (!target->has_handle) {
        memset(bytes, UINT8_MAX, length);
        return true;
    }
    result = nvs_get_blob(target->handle, keys[slot], bytes, &actual);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        memset(bytes, UINT8_MAX, length);
        return true;
    }
    return result == ESP_OK && actual == length;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    companion_s3_cota_decision_nvs_t *target = context;
    nvs_handle_t handle;
    if (target == NULL || !target->initialized || target->pending || slot > 1U || bytes == NULL ||
        length != COMPANION_S3_COTA_DECISION_RECORD_BYTES || target->write_allowed == NULL ||
        !target->write_allowed(target->context)) {
        return false;
    }
    if (!target->writable) {
        if (nvs_open(target->namespace_name, NVS_READWRITE, &handle) != ESP_OK) {
            return false;
        }
        if (target->has_handle) {
            nvs_close(target->handle);
        }
        target->handle = handle;
        target->has_handle = true;
        target->writable = true;
    }
    if (!target->write_allowed(target->context) ||
        nvs_set_blob(target->handle, keys[slot], bytes, length) != ESP_OK) {
        return false;
    }
    target->pending = true;
    target->pending_slot = slot;
    return true;
}

static bool sync_slot(void *context, uint8_t slot) {
    companion_s3_cota_decision_nvs_t *target = context;
    if (target == NULL || !target->initialized || !target->pending ||
        slot != target->pending_slot || target->write_allowed == NULL ||
        !target->write_allowed(target->context) || nvs_commit(target->handle) != ESP_OK) {
        return false;
    }
    target->pending = false;
    return true;
}

static bool authorize_body(void *context, const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                           const companion_s3_cota_decision_snapshot_t *current) {
    companion_s3_cota_decision_nvs_t *target = context;
    return target != NULL && target->authorize != NULL &&
           target->authorize(target->context, body, current);
}

void companion_s3_cota_decision_nvs_close(companion_s3_cota_decision_nvs_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->has_handle) {
        nvs_close(target->handle);
    }
    *target = (companion_s3_cota_decision_nvs_t){0};
}

static bool open_namespace(companion_s3_cota_decision_nvs_t *target, const char *namespace_name,
                           companion_s3_cota_decision_authorize_fn authorize,
                           companion_s3_cota_decision_write_allowed_fn write_allowed,
                           void *context) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)target;
    (void)namespace_name;
    (void)authorize;
    (void)write_allowed;
    (void)context;
    return false;
#else
    nvs_handle_t handle = 0;
    esp_err_t result;
    companion_s3_cota_decision_backend_t backend;
    if (target == NULL || target->initialized || (authorize == NULL) != (write_allowed == NULL)) {
        return false;
    }
    result = nvs_open(namespace_name, NVS_READONLY, &handle);
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        return false;
    }
    *target = (companion_s3_cota_decision_nvs_t){
        .authorize = authorize,
        .write_allowed = write_allowed,
        .namespace_name = namespace_name,
        .context = context,
        .handle = handle,
        .has_handle = result == ESP_OK,
        .initialized = true,
    };
    backend = (companion_s3_cota_decision_backend_t){
        .context = target,
        .read = read_slot,
        .write = write_slot,
        .sync = sync_slot,
        .authorize = authorize_body,
    };
    if (!companion_s3_cota_decision_journal_init(&target->journal, &backend)) {
        companion_s3_cota_decision_nvs_close(target);
        return false;
    }
    return true;
#endif
}

bool companion_s3_cota_decision_nvs_open(companion_s3_cota_decision_nvs_t *target,
                                         companion_s3_cota_decision_authorize_fn authorize,
                                         companion_s3_cota_decision_write_allowed_fn write_allowed,
                                         void *context) {
    return open_namespace(target, "cota_decision", authorize, write_allowed, context);
}

bool companion_s3_cota_decision_nvs_open_successor(
    companion_s3_cota_decision_nvs_t *target, companion_s3_cota_decision_authorize_fn authorize,
    companion_s3_cota_decision_write_allowed_fn write_allowed, void *context) {
    return open_namespace(target, "cota_succ_dec", authorize, write_allowed, context);
}

bool companion_s3_cota_decision_nvs_save(
    companion_s3_cota_decision_nvs_t *target,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]) {
    return target != NULL && target->initialized && target->authorize != NULL &&
           target->write_allowed != NULL &&
           companion_s3_cota_decision_journal_save(&target->journal, body);
}

bool companion_s3_cota_decision_nvs_read_matching(
    const companion_s3_cota_decision_nvs_t *target,
    const uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint8_t digest[32]) {
    static const uint8_t domain[] = "COTA-JOINT-DECISION-V1";
    companion_s3_cota_decision_snapshot_t snapshot;
    mbedtls_sha256_context sha;
    uint8_t computed[32];
    bool valid;
    if (target == NULL || !target->initialized || target->journal.faulted || digest == NULL ||
        !companion_s3_cota_decision_body_validate(expected) ||
        !companion_s3_cota_decision_journal_load(&target->journal.backend, &snapshot) ||
        !snapshot.present || memcmp(snapshot.body, expected, sizeof(snapshot.body)) != 0) {
        return false;
    }
    mbedtls_sha256_init(&sha);
    valid = mbedtls_sha256_starts(&sha, 0) == 0 &&
            mbedtls_sha256_update(&sha, domain, sizeof(domain)) == 0 &&
            mbedtls_sha256_update(&sha, snapshot.body, sizeof(snapshot.body)) == 0 &&
            mbedtls_sha256_finish(&sha, computed) == 0;
    mbedtls_sha256_free(&sha);
    if (valid) {
        memcpy(digest, computed, sizeof(computed));
    }
    return valid;
}
