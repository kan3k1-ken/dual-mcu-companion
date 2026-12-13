#include "cota_nvs_preserve.h"
#include "sdkconfig.h"

#if defined(CONFIG_COMPANION_COTA_NVS_PRESERVE) && CONFIG_COMPANION_COTA_NVS_PRESERVE

#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION ||                                   \
    !defined(CONFIG_NVS_SEC_KEY_PROTECT_USING_HMAC) || !CONFIG_NVS_SEC_KEY_PROTECT_USING_HMAC ||   \
    !defined(CONFIG_NVS_SEC_HMAC_EFUSE_KEY_ID) || CONFIG_NVS_SEC_HMAC_EFUSE_KEY_ID != 0 ||         \
    (defined(CONFIG_SECURE_FLASH_ENC_ENABLED) && CONFIG_SECURE_FLASH_ENC_ENABLED) ||               \
    (defined(CONFIG_COMPANION_COTA_FIRST_PROVISION) && CONFIG_COMPANION_COTA_FIRST_PROVISION) ||   \
    (defined(CONFIG_EFUSE_VIRTUAL) && CONFIG_EFUSE_VIRTUAL) ||                                     \
    (defined(CONFIG_SECURE_BOOT) && CONFIG_SECURE_BOOT) ||                                         \
    (defined(CONFIG_SECURE_BOOT_V2_ENABLED) && CONFIG_SECURE_BOOT_V2_ENABLED) ||                   \
    (defined(CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT) &&                                     \
     CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT) ||                                             \
    (defined(CONFIG_SECURE_SIGNED_ON_BOOT_NO_SECURE_BOOT) &&                                       \
     CONFIG_SECURE_SIGNED_ON_BOOT_NO_SECURE_BOOT) ||                                               \
    (defined(CONFIG_SECURE_ENABLE_SECURE_ROM_DL_MODE) &&                                           \
     CONFIG_SECURE_ENABLE_SECURE_ROM_DL_MODE) ||                                                   \
    (defined(CONFIG_SECURE_DISABLE_ROM_DL_MODE) && CONFIG_SECURE_DISABLE_ROM_DL_MODE) ||           \
    (defined(CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK) && CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK) ||       \
    (defined(CONFIG_BOOT_ROM_LOG_ALWAYS_OFF) && CONFIG_BOOT_ROM_LOG_ALWAYS_OFF) ||                 \
    (defined(CONFIG_BOOT_ROM_LOG_ON_GPIO_HIGH) && CONFIG_BOOT_ROM_LOG_ON_GPIO_HIGH) ||             \
    (defined(CONFIG_BOOT_ROM_LOG_ON_GPIO_LOW) && CONFIG_BOOT_ROM_LOG_ON_GPIO_LOW) ||               \
    (defined(CONFIG_ESP32_DISABLE_BASIC_ROM_CONSOLE) && CONFIG_ESP32_DISABLE_BASIC_ROM_CONSOLE)
#error "NVS preservation requires existing HMAC KEY0 before native security commissioning"
#endif

#include "esp_efuse.h"
#include "esp_flash_encrypt.h"
#include "esp_memory_utils.h"
#include "esp_ota_ops.h"
#include "esp_rom_crc.h"
#include "esp_secure_boot.h"
#include "mbedtls/sha256.h"
#include "nvs_flash.h"
#include "nvs_sec_provider.h"

#include <string.h>

enum { KEY_RECORD_BYTES = 68, IO_BYTES = 256 };
_Static_assert(NVS_KEY_SIZE == 32, "SDK-compatible NVS record requires two 32-byte keys");
static bool attempted;

static void wipe(void *data, size_t bytes) {
    volatile uint8_t *p = data;
    for (size_t i = 0U; i < bytes; ++i) {
        p[i] = 0U;
    }
}

static bool security(void) {
    const uint8_t stack_probe = 0U;
    return esp_ptr_internal(&stack_probe) && !esp_secure_boot_enabled() &&
           !esp_flash_encryption_enabled() &&
           esp_efuse_get_key_purpose(EFUSE_BLK_KEY0) == ESP_EFUSE_KEY_PURPOSE_HMAC_UP;
}

static bool source(uint32_t *counter) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    esp_app_desc_t desc;
    esp_ota_img_states_t state;
    if (running == NULL || boot == NULL || running->type != ESP_PARTITION_TYPE_APP ||
        (running->address != 0x410000U && running->address != 0x910000U) ||
        running->size != 0x500000U || running->address != boot->address ||
        esp_ota_get_partition_description(running, &desc) != ESP_OK ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        desc.secure_version != CONFIG_COMPANION_COTA_IMAGE_COUNTER || desc.secure_version == 0U ||
        memchr(desc.version, 0, sizeof(desc.version)) == NULL || desc.version[0] == 0 ||
        strstr(desc.version, "-dirty") != NULL ||
        esp_ota_get_state_partition(running, &state) != ESP_OK ||
        (state != ESP_OTA_IMG_VALID && state != ESP_OTA_IMG_UNDEFINED)) {
        return false;
    }
    *counter = desc.secure_version;
    return true;
}

static bool nvs_digest(const esp_partition_t *nvs, uint8_t digest[32]) {
    uint8_t data[IO_BYTES];
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    bool ok = mbedtls_sha256_starts(&hash, 0) == 0;
    for (size_t offset = 0U; offset < nvs->size && ok; offset += sizeof(data)) {
        ok = esp_partition_read_raw(nvs, offset, data, sizeof(data)) == ESP_OK &&
             mbedtls_sha256_update(&hash, data, sizeof(data)) == 0;
    }
    ok = ok && mbedtls_sha256_finish(&hash, digest) == 0;
    mbedtls_sha256_free(&hash);
    wipe(data, sizeof(data));
    return ok;
}

/* No erase/repair: existing programmed zero bits must belong to this exact
 * derived record. Flash can complete the remaining 1->0 bits after interruption.
 * All bytes outside the SDK's 68-byte key+CRC record must still be erased. */
static bool inspect_keys(const esp_partition_t *keys, const uint8_t record[KEY_RECORD_BYTES],
                         bool *complete) {
    uint8_t data[IO_BYTES];
    bool ok = true;
    *complete = true;
    for (size_t offset = 0U; offset < keys->size && ok; offset += sizeof(data)) {
        ok = esp_partition_read_raw(keys, offset, data, sizeof(data)) == ESP_OK;
        for (size_t i = 0U; i < sizeof(data) && ok; ++i) {
            const size_t position = offset + i;
            const uint8_t expected = position < KEY_RECORD_BYTES ? record[position] : 0xffU;
            ok = (data[i] & expected) == expected;
            *complete = *complete && data[i] == expected;
        }
    }
    wipe(data, sizeof(data));
    return ok;
}

companion_cota_nvs_preserve_status_t companion_cota_nvs_preserve_run(void) {
    companion_cota_nvs_preserve_status_t status = {.result = COMPANION_COTA_NVS_WRITE_UNCERTAIN};
    nvs_sec_cfg_t cfg = {0}, verified = {0};
    uint8_t record[KEY_RECORD_BYTES] = {0}, before[32] = {0}, after[32] = {0};
    bool complete;
    if (attempted) {
        goto cleanup;
    }
    attempted = true;
    if (!security()) {
        status.result = COMPANION_COTA_NVS_SECURITY_REJECTED;
        goto cleanup;
    }
    if (!source(&status.source_counter)) {
        status.result = COMPANION_COTA_NVS_SOURCE_REJECTED;
        goto cleanup;
    }
    const esp_partition_t *nvs =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    const esp_partition_t *keys = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, "nvs_keys");
    if (nvs == NULL || keys == NULL || nvs->address != 0x9000U || nvs->size != 0x4000U ||
        keys->address != 0xfff000U || keys->size != 0x1000U || keys->encrypted || nvs->encrypted) {
        status.result = COMPANION_COTA_NVS_STORAGE_REJECTED;
        goto cleanup;
    }
    nvs_sec_scheme_t *scheme = nvs_flash_get_default_security_scheme();
    if (scheme == NULL || scheme->scheme_id != NVS_SEC_SCHEME_HMAC || scheme->scheme_data == NULL ||
        ((const nvs_sec_config_hmac_t *)scheme->scheme_data)->hmac_key_id != HMAC_KEY0 ||
        nvs_flash_read_security_cfg_v2(scheme, &cfg) != ESP_OK) {
        status.result = COMPANION_COTA_NVS_KEY_REJECTED;
        goto cleanup;
    }
    memcpy(record, cfg.eky, NVS_KEY_SIZE);
    memcpy(record + NVS_KEY_SIZE, cfg.tky, NVS_KEY_SIZE);
    const uint32_t crc = esp_rom_crc32_le(0xffffffffU, record, 2U * NVS_KEY_SIZE);
    for (unsigned i = 0U; i < 4U; ++i) {
        record[2U * NVS_KEY_SIZE + i] = (uint8_t)(crc >> (8U * i));
    }
    if (!inspect_keys(keys, record, &complete)) {
        status.result = COMPANION_COTA_NVS_CONFLICT_REJECTED;
        goto cleanup;
    }
    if (!nvs_digest(nvs, before)) {
        status.result = COMPANION_COTA_NVS_STORAGE_REJECTED;
        goto cleanup;
    }
    uint32_t current_counter;
    if (!security() || !source(&current_counter) || current_counter != status.source_counter ||
        !inspect_keys(keys, record, &complete)) {
        goto cleanup;
    }
    if (!complete) {
#if defined(CONFIG_COMPANION_COTA_STORAGE_WITNESS) && CONFIG_COMPANION_COTA_STORAGE_WITNESS
        status.result = COMPANION_COTA_NVS_CONFLICT_REJECTED;
        goto cleanup;
#else
        ++status.writes;
        if (esp_partition_write(keys, 0U, record, sizeof(record)) != ESP_OK) {
            goto cleanup;
        }
#endif
    }
    if (!inspect_keys(keys, record, &complete) || !complete ||
        nvs_flash_read_security_cfg(keys, &verified) != ESP_OK ||
        memcmp(cfg.eky, verified.eky, NVS_KEY_SIZE) != 0 ||
        memcmp(cfg.tky, verified.tky, NVS_KEY_SIZE) != 0 || !nvs_digest(nvs, after)) {
        goto cleanup;
    }
    if (memcmp(before, after, sizeof(before)) != 0) {
        status.result = COMPANION_COTA_NVS_CHANGED;
        goto cleanup;
    }
    status.nvs_unchanged = true;
    if (security() && source(&current_counter) && current_counter == status.source_counter) {
        status.result = COMPANION_COTA_NVS_READY;
    }
cleanup:
    wipe(&cfg, sizeof(cfg));
    wipe(&verified, sizeof(verified));
    wipe(record, sizeof(record));
    wipe(before, sizeof(before));
    wipe(after, sizeof(after));
    return status;
}

#else

companion_cota_nvs_preserve_status_t companion_cota_nvs_preserve_run(void) {
    return (companion_cota_nvs_preserve_status_t){.result = COMPANION_COTA_NVS_DISABLED};
}

#endif
