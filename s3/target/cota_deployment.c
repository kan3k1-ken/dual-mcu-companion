#include "cota_deployment.h"
#include "cota_deployment_record.h"
#include "cota_deployment_witness.h"
#include "cota_release_root.h"
#include "sdkconfig.h"

#if defined(CONFIG_NVS_ENCRYPTION) && CONFIG_NVS_ENCRYPTION

#include "esp_efuse.h"
#include "esp_flash_encrypt.h"
#include "esp_mac.h"
#include "esp_memory_utils.h"
#include "esp_rom_crc.h"
#include "esp_secure_boot.h"
#include "mbedtls/sha256.h"
#include "nvs_flash.h"

#include <stdatomic.h>
#include <string.h>

static uint8_t authenticated_record[COMPANION_COTA_DEPLOYMENT_BYTES];
static uint8_t authenticated_keys_digest[32];
static bool attempted;
static atomic_bool ready;
static const esp_partition_t *key_partition;
static const void *key_mapping;
static esp_partition_mmap_handle_t key_map_handle;
static bool mapped;

#define DEPLOYMENT_KEY_BYTES 68U
_Static_assert(sizeof(nvs_sec_cfg_t) == 64U, "Pinned NVS key/CRC layout changed");

static void volatile_copy(uint8_t *out, const volatile uint8_t *in, size_t bytes) {
    for (size_t i = 0U; i < bytes; ++i) {
        out[i] = in[i];
    }
}

static bool security_enabled(void) {
    return esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE &&
           esp_flash_encryption_enabled() && esp_secure_boot_enabled();
}

static bool read_public_digest(unsigned slot, uint8_t out[32]) {
    static const esp_efuse_purpose_t purposes[3] = {ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST0,
                                                    ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST1,
                                                    ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST2};
    esp_efuse_block_t block;
    if (slot >= 3U || esp_efuse_get_digest_revoke(slot) ||
        !esp_efuse_find_purpose(purposes[slot], &block) || block < EFUSE_BLK_KEY0 ||
        block >= EFUSE_BLK_KEY_MAX || esp_efuse_get_key_purpose(block) != purposes[slot] ||
        esp_efuse_get_key_dis_read(block)) {
        return false;
    }
    /* SDK root pointers address 32-bit eFuse MMIO, not byte-addressable RAM.
     * Only public digest purposes may reach this supported block-read API. */
    if (esp_efuse_read_block(block, out, 0U, 256U) != ESP_OK ||
        esp_efuse_get_key_purpose(block) != purposes[slot] || esp_efuse_get_key_dis_read(block) ||
        esp_efuse_get_digest_revoke(slot)) {
        return false;
    }
    uint8_t any_set = 0U, any_clear = 0U;
    for (unsigned i = 0U; i < 32U; ++i) {
        any_set |= out[i];
        any_clear |= (uint8_t)~out[i];
    }
    return any_set != 0U && any_clear != 0U;
}

bool companion_cota_deployment_read_native_roots(companion_cota_native_roots_t *out) {
    const uint8_t stack_probe = 0U;
    esp_secure_boot_key_digests_t roots = {0};
    companion_cota_native_roots_t candidate = {0};
    if (out == NULL) {
        return false;
    }
    *out = (companion_cota_native_roots_t){0};
    if (!esp_ptr_internal(&stack_probe) || !security_enabled() ||
        esp_secure_boot_read_key_digests(&roots) != ESP_OK) {
        return false;
    }
    _Static_assert(SOC_EFUSE_SECURE_BOOT_KEY_DIGESTS == 3U, "SDK digest slot count changed");
    for (unsigned i = 0U; i < SOC_EFUSE_SECURE_BOOT_KEY_DIGESTS; ++i) {
        if (roots.key_digests[i] != NULL) {
            if (!read_public_digest(i, candidate.digests[i])) {
                return false;
            }
            candidate.present_mask |= (uint8_t)(1U << i);
        }
    }
    if (candidate.present_mask == 0U ||
        esp_efuse_mac_get_default(candidate.factory_mac) != ESP_OK || !security_enabled()) {
        return false;
    }
    *out = candidate;
    return true;
}

static bool native_facts(uint8_t mac[6]) {
    companion_cota_native_roots_t roots;
    if (!companion_cota_deployment_read_native_roots(&roots)) {
        return false;
    }
    bool expected = false;
    for (unsigned i = 0U; i < SOC_EFUSE_SECURE_BOOT_KEY_DIGESTS; ++i) {
        if ((roots.present_mask & (1U << i)) != 0U) {
            if (memcmp(roots.digests[i], companion_cota_deployment_s3_native_root, 32U) != 0) {
                return false;
            }
            expected = true;
        }
    }
    if (expected && security_enabled()) {
        memcpy(mac, roots.factory_mac, 6U);
        return true;
    }
    return false;
}

static void wipe_bytes(void *value, size_t bytes) {
    volatile uint8_t *wipe = (volatile uint8_t *)value;
    for (size_t i = 0U; i < bytes; ++i) {
        wipe[i] = 0U;
    }
}

static bool map_existing_keys(void) {
    key_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                             ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, "nvs_keys");
    nvs_sec_cfg_t cfg = {0};
    uint8_t raw[DEPLOYMENT_KEY_BYTES] = {0};
    bool ok = key_partition != NULL && key_partition->encrypted &&
              key_partition->size >= sizeof(raw) &&
              nvs_flash_read_security_cfg(key_partition, &cfg) == ESP_OK;
    if (ok) {
        mapped = esp_partition_mmap(key_partition, 0U, sizeof(raw), ESP_PARTITION_MMAP_DATA,
                                    &key_mapping, &key_map_handle) == ESP_OK;
        ok = mapped && key_mapping != NULL;
    }
    if (ok) {
        volatile_copy(raw, key_mapping, sizeof(raw));
        const uint32_t crc = (uint32_t)raw[64] | (uint32_t)raw[65] << 8U |
                             (uint32_t)raw[66] << 16U | (uint32_t)raw[67] << 24U;
        ok = memcmp(raw, &cfg, sizeof(cfg)) == 0 &&
             crc == esp_rom_crc32_le(UINT32_MAX, raw, sizeof(cfg));
    }
    wipe_bytes(raw, sizeof(raw));
    wipe_bytes(&cfg, sizeof(cfg));
    return ok;
}

static bool protected_keys(uint8_t digest[32]) {
    if (!mapped || key_mapping == NULL || key_partition == NULL || !key_partition->encrypted) {
        return false;
    }
    uint8_t raw[DEPLOYMENT_KEY_BYTES];
    volatile_copy(raw, key_mapping, sizeof(raw));
    const bool ok = mbedtls_sha256(raw, sizeof(raw), digest, 0) == 0;
    wipe_bytes(raw, sizeof(raw));
    return ok;
}

static bool read_record(uint8_t record[COMPANION_COTA_DEPLOYMENT_BYTES], uint8_t keys_digest[32]) {
    uint8_t mac[6], after_mac[6], after_keys[32];
    if (!native_facts(mac) || !protected_keys(keys_digest)) {
        return false;
    }
    uint8_t other[COMPANION_COTA_DEPLOYMENT_BYTES];
    volatile_copy(record, companion_cota_deployment_witness[0], COMPANION_COTA_DEPLOYMENT_BYTES);
    volatile_copy(other, companion_cota_deployment_witness[1], sizeof(other));
    return memcmp(record, other, sizeof(other)) == 0 &&
           memcmp(record + 28U, mac, sizeof(mac)) == 0 && native_facts(after_mac) &&
           memcmp(mac, after_mac, sizeof(mac)) == 0 && protected_keys(after_keys) &&
           memcmp(keys_digest, after_keys, sizeof(after_keys)) == 0 && security_enabled();
}

bool companion_cota_deployment_init(void) {
    if (attempted) {
        return atomic_load_explicit(&ready, memory_order_acquire);
    }
    attempted = true;
    uint8_t record[COMPANION_COTA_DEPLOYMENT_BYTES], keys_digest[32], mac[6];
    if (!native_facts(mac) || !map_existing_keys() || !read_record(record, keys_digest) ||
        !native_facts(mac) ||
        !companion_cota_deployment_record_validate(record, sizeof(record), mac,
                                                   companion_cota_release_public_key)) {
        if (mapped) {
            esp_partition_munmap(key_map_handle);
            mapped = false;
            key_mapping = NULL;
        }
        return false;
    }
    /* Startup authentication is not live authority. Every later consumer must
     * re-read the actual native and protected inputs before publishing facts. */
    memcpy(authenticated_record, record, sizeof(record));
    memcpy(authenticated_keys_digest, keys_digest, sizeof(keys_digest));
    atomic_store_explicit(&ready, true, memory_order_release);
    return true;
}

bool companion_cota_deployment_read_facts(companion_s3_ota_target_facts_t *facts) {
    if (facts == NULL) {
        return false;
    }
    *facts = (companion_s3_ota_target_facts_t){0};
    uint8_t record[COMPANION_COTA_DEPLOYMENT_BYTES], keys_digest[32];
    if (!atomic_load_explicit(&ready, memory_order_acquire) || !read_record(record, keys_digest) ||
        memcmp(record, authenticated_record, sizeof(record)) != 0 ||
        memcmp(keys_digest, authenticated_keys_digest, sizeof(keys_digest)) != 0) {
        return false;
    }
    *facts = (companion_s3_ota_target_facts_t){true, true, true};
    return true;
}

#else

bool companion_cota_deployment_read_native_roots(companion_cota_native_roots_t *out) {
    if (out != NULL) {
        *out = (companion_cota_native_roots_t){0};
    }
    return false;
}

bool companion_cota_deployment_init(void) { return false; }

bool companion_cota_deployment_read_facts(companion_s3_ota_target_facts_t *facts) {
    if (facts != NULL) {
        *facts = (companion_s3_ota_target_facts_t){0};
    }
    return false;
}

#endif
