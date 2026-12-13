#include "s3_cota_pair_record.h"

#include "esp_mac.h"
#include "nvs.h"
#include "sdkconfig.h"

#include <string.h>

#if defined(CONFIG_COMPANION_COTA_PAIR_PROVISION) && CONFIG_COMPANION_COTA_PAIR_PROVISION
#if !defined(CONFIG_SECURE_BOOT) || !CONFIG_SECURE_BOOT || !defined(CONFIG_NVS_ENCRYPTION) ||      \
    !CONFIG_NVS_ENCRYPTION || !defined(CONFIG_SECURE_SIGNED_ON_UPDATE) ||                          \
    !CONFIG_SECURE_SIGNED_ON_UPDATE
#error "Pair provisioning requires a signed Secure Boot encrypted-NVS maintenance build"
#endif
#include "esp_flash_encrypt.h"
#include "esp_memory_utils.h"
#include "esp_secure_boot.h"
#endif

#define PAIR_RECORD_BYTES (70U)

static void wipe(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;
    while (length-- != 0U) {
        *bytes++ = 0U;
    }
}

#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION
static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8U | (uint32_t)bytes[2] << 16U |
           (uint32_t)bytes[3] << 24U;
}

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

static bool decode(const uint8_t bytes[PAIR_RECORD_BYTES], s3_cota_pair_record_t *record) {
    if (bytes == NULL || record == NULL || memcmp(bytes, "CPR1", 4U) != 0 ||
        read32(bytes + 66U) != crc32(bytes, 66U)) {
        return false;
    }
    s3_cota_pair_record_t decoded = {.generation = read32(bytes + 4U)};
    memcpy(decoded.key, bytes + 8U, sizeof(decoded.key));
    memcpy(decoded.key_id, bytes + 40U, sizeof(decoded.key_id));
    memcpy(decoded.s3_mac, bytes + 48U, sizeof(decoded.s3_mac));
    memcpy(decoded.u5_uid, bytes + 54U, sizeof(decoded.u5_uid));
    if (!s3_cota_auth_pair_record_valid(&decoded)) {
        wipe(&decoded, sizeof(decoded));
        return false;
    }
    *record = decoded;
    wipe(&decoded, sizeof(decoded));
    return true;
}

#endif

void companion_s3_cota_pair_record_clear(companion_s3_cota_pair_record_store_t *store) {
    if (store != NULL) {
        wipe(store, sizeof(*store));
    }
}

bool companion_s3_cota_pair_record_load(companion_s3_cota_pair_record_store_t *store) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    companion_s3_cota_pair_record_clear(store);
    return false;
#else
    static const char *const keys[] = {"pair0", "pair1"};
    nvs_handle_t handle = 0;
    bool opened = false;
    uint8_t copies[2][PAIR_RECORD_BYTES];
    s3_cota_pair_record_t record;
    uint8_t local_mac[6];
    bool ok = false;

    if (store == NULL) {
        return false;
    }
    companion_s3_cota_pair_record_clear(store);
    memset(copies, 0, sizeof(copies));
    memset(&record, 0, sizeof(record));
    if (nvs_open("cota_pair", NVS_READONLY, &handle) != ESP_OK) {
        goto cleanup;
    }
    opened = true;
    for (size_t index = 0U; index < 2U; ++index) {
        size_t bytes = sizeof(copies[index]);
        if (nvs_get_blob(handle, keys[index], copies[index], &bytes) != ESP_OK ||
            bytes != sizeof(copies[index])) {
            goto cleanup;
        }
    }
    if (memcmp(copies[0], copies[1], sizeof(copies[0])) != 0 || !decode(copies[0], &record) ||
        esp_read_mac(local_mac, ESP_MAC_WIFI_STA) != ESP_OK ||
        memcmp(local_mac, record.s3_mac, sizeof(local_mac)) != 0) {
        goto cleanup;
    }
    store->record = record;
    store->ready = true;
    ok = true;

cleanup:
    if (opened) {
        nvs_close(handle);
    }
    wipe(copies, sizeof(copies));
    wipe(&record, sizeof(record));
    wipe(local_mac, sizeof(local_mac));
    if (!ok) {
        companion_s3_cota_pair_record_clear(store);
    }
    return ok;
#endif
}

#if defined(CONFIG_COMPANION_COTA_PAIR_PROVISION) && CONFIG_COMPANION_COTA_PAIR_PROVISION
static void encode(const s3_cota_pair_record_t *record, uint8_t bytes[PAIR_RECORD_BYTES]) {
    memcpy(bytes, "CPR1", 4U);
    for (unsigned i = 0U; i < 4U; ++i) {
        bytes[4U + i] = (uint8_t)(record->generation >> (i * 8U));
    }
    memcpy(bytes + 8U, record->key, sizeof(record->key));
    memcpy(bytes + 40U, record->key_id, sizeof(record->key_id));
    memcpy(bytes + 48U, record->s3_mac, sizeof(record->s3_mac));
    memcpy(bytes + 54U, record->u5_uid, sizeof(record->u5_uid));
    const uint32_t crc = crc32(bytes, 66U);
    for (unsigned i = 0U; i < 4U; ++i) {
        bytes[66U + i] = (uint8_t)(crc >> (i * 8U));
    }
}

static bool native_security(void) {
    const uint8_t stack_probe = 0U;
    return esp_ptr_internal(&stack_probe) && esp_secure_boot_enabled() &&
           esp_flash_encryption_enabled() &&
           esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE;
}

static bool install_allowed(const s3_cota_pair_record_t *record,
                            companion_s3_cota_pair_install_guard_fn guard, void *context) {
    uint8_t actual_mac[6] = {0};
    const bool allowed = native_security() && esp_ptr_internal(record) &&
                         s3_cota_auth_pair_record_valid(record) &&
                         esp_read_mac(actual_mac, ESP_MAC_WIFI_STA) == ESP_OK &&
                         memcmp(actual_mac, record->s3_mac, sizeof(actual_mac)) == 0 &&
                         guard(context, record) && native_security();
    wipe(actual_mac, sizeof(actual_mac));
    return allowed;
}

/* Missing and exact copies are the only legal states. An SDK error, unexpected
 * length, different identity or corruption never authorizes a replacement. */
static bool inspect_copy(nvs_handle_t handle, const char *key,
                         const uint8_t expected[PAIR_RECORD_BYTES], bool *present) {
    uint8_t readback[PAIR_RECORD_BYTES] = {0};
    size_t length = sizeof(readback);
    const esp_err_t read = nvs_get_blob(handle, key, readback, &length);
    *present = read == ESP_OK && length == sizeof(readback) &&
               memcmp(readback, expected, sizeof(readback)) == 0;
    wipe(readback, sizeof(readback));
    return read == ESP_ERR_NVS_NOT_FOUND || *present;
}
#endif

companion_s3_cota_pair_install_result_t
companion_s3_cota_pair_record_install(const s3_cota_pair_record_t *record,
                                      companion_s3_cota_pair_install_guard_fn guard,
                                      void *context) {
#if !defined(CONFIG_COMPANION_COTA_PAIR_PROVISION) || !CONFIG_COMPANION_COTA_PAIR_PROVISION
    (void)record;
    (void)guard;
    (void)context;
    return COMPANION_S3_COTA_PAIR_INSTALL_DISABLED;
#else
    static const char *const keys[] = {"pair0", "pair1"};
    uint8_t expected[PAIR_RECORD_BYTES] = {0};
    bool present[2] = {false, false};
    bool opened = false, write_attempted = false;
    nvs_handle_t handle = 0;
    companion_s3_cota_pair_install_result_t result = COMPANION_S3_COTA_PAIR_INSTALL_REFUSED;
    if (record == NULL || guard == NULL || !install_allowed(record, guard, context)) {
        goto cleanup;
    }
    encode(record, expected);
    const esp_err_t existing = nvs_open("cota_pair", NVS_READONLY, &handle);
    if (existing != ESP_OK && existing != ESP_ERR_NVS_NOT_FOUND) {
        goto cleanup;
    }
    if (existing == ESP_OK) {
        opened = true;
        if (!inspect_copy(handle, keys[0], expected, &present[0]) ||
            !inspect_copy(handle, keys[1], expected, &present[1])) {
            goto cleanup;
        }
        nvs_close(handle);
        opened = false;
    }
    if (present[0] && present[1]) {
        if (install_allowed(record, guard, context)) {
            result = COMPANION_S3_COTA_PAIR_INSTALL_PRESENT;
        }
        goto cleanup;
    }
    if (!install_allowed(record, guard, context) ||
        nvs_open("cota_pair", NVS_READWRITE, &handle) != ESP_OK) {
        goto cleanup;
    }
    opened = true;
    for (size_t slot = 0U; slot < 2U; ++slot) {
        /* Reinspect both records in the write handle before every effect. This
         * also detects state changes between the readonly and writable opens. */
        if (!install_allowed(record, guard, context) ||
            !inspect_copy(handle, keys[0], expected, &present[0]) ||
            !inspect_copy(handle, keys[1], expected, &present[1])) {
            goto cleanup;
        }
        if (present[slot]) {
            continue;
        }
        write_attempted = true;
        if (nvs_set_blob(handle, keys[slot], expected, sizeof(expected)) != ESP_OK ||
            !install_allowed(record, guard, context) || nvs_commit(handle) != ESP_OK ||
            !install_allowed(record, guard, context) ||
            !inspect_copy(handle, keys[slot], expected, &present[slot]) || !present[slot]) {
            goto cleanup;
        }
    }
    if (install_allowed(record, guard, context) &&
        inspect_copy(handle, keys[0], expected, &present[0]) && present[0] &&
        inspect_copy(handle, keys[1], expected, &present[1]) && present[1] &&
        install_allowed(record, guard, context)) {
        result = COMPANION_S3_COTA_PAIR_INSTALL_INSTALLED;
    }
cleanup:
    if (opened) {
        nvs_close(handle);
    }
    wipe(expected, sizeof(expected));
    return result == COMPANION_S3_COTA_PAIR_INSTALL_REFUSED && write_attempted
               ? COMPANION_S3_COTA_PAIR_INSTALL_UNCERTAIN
               : result;
#endif
}
