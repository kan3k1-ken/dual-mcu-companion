#include "cota_deployment.h"
#include "cota_deployment_record.h"
#include "esp_efuse.h"
#include "esp_flash_encrypt.h"
#include "esp_mac.h"
#include "esp_memory_utils.h"
#include "esp_secure_boot.h"
#include "nvs_flash.h"
#include "deployment-fixture.h"
#include "production-public-key.h"
#include "../../target/cota_deployment_witness.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool secure = true, encrypted = true, internal = true;
static int mode = ESP_FLASH_ENC_MODE_RELEASE;
static bool roots_present = true, roots_ok = true, alternate_root;
static bool digest_zero, digest_erased, digest_read_failed, digest_read_protected;
static bool purpose_missing, purpose_changed, slot_revoked, revoke_after_read;
static bool invalid_block, secret_purpose, second_slot_read_failed;
static bool purpose_after_read, protect_after_read;
static unsigned digest_reads;
static bool keys_present = true, keys_ok = true, mac_ok = true, map_ok = true;
static bool map_null, cfg_mismatch;
static esp_partition_t keys_partition = {
    .type = ESP_PARTITION_TYPE_DATA, .size = 4096U, .encrypted = true};
uint8_t test_witness_records[2][288];
#define slots test_witness_records
static uint8_t current_mac[6], key_record[68], wrong_root[32];
static unsigned maps, unmaps, verifies, callbacks, revoke_at;
static unsigned mutate_key_at, mutate_mac_at, keys_reads;

static void event(void) {
    ++callbacks;
    if (callbacks == revoke_at) {
        secure = false;
    }
    if (callbacks == mutate_key_at) {
        key_record[0] ^= 1U;
    }
    if (callbacks == mutate_mac_at) {
        current_mac[5] ^= 1U;
    }
}

bool real_companion_cota_verify_es256(const uint8_t *key, size_t key_bytes, const uint8_t *digest,
                                      size_t digest_bytes, const uint8_t *signature,
                                      size_t signature_bytes);

bool companion_cota_verify_es256(const uint8_t *key, size_t key_bytes, const uint8_t *digest,
                                 size_t digest_bytes, const uint8_t *signature,
                                 size_t signature_bytes) {
    ++verifies;
    return real_companion_cota_verify_es256(key, key_bytes, digest, digest_bytes, signature,
                                            signature_bytes);
}

bool esp_ptr_internal(const void *p) {
    assert(p != NULL);
    event();
    return internal;
}
bool esp_secure_boot_enabled(void) {
    event();
    return secure;
}
bool esp_flash_encryption_enabled(void) {
    event();
    return encrypted;
}
int esp_get_flash_encryption_mode(void) {
    event();
    return mode;
}
esp_err_t esp_secure_boot_read_key_digests(esp_secure_boot_key_digests_t *roots) {
    event();
    *roots = (esp_secure_boot_key_digests_t){0};
    if (roots_present) {
        /* Deliberately non-dereferenceable MMIO-like sentinel, never RAM data. */
        roots->key_digests[0] = (const void *)(uintptr_t)0x600070dcU;
    }
    if (alternate_root) {
        roots->key_digests[1] = (const void *)(uintptr_t)0x600070fcU;
    }
    return roots_ok ? ESP_OK : ESP_ERR_FAIL;
}
bool esp_efuse_get_digest_revoke(unsigned slot) {
    event();
    assert(slot < 3U);
    return slot_revoked;
}
bool esp_efuse_find_purpose(esp_efuse_purpose_t purpose, esp_efuse_block_t *block) {
    event();
    assert(purpose >= ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST0 &&
           purpose <= ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST2);
    if (purpose_missing) {
        return false;
    }
    /* Slot0 actually lives in KEY2, not KEY0: purpose lookup is mandatory. */
    *block = invalid_block
                 ? EFUSE_BLK_KEY_MAX
                 : (purpose == ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST0 ? EFUSE_BLK_KEY2
                                                                         : EFUSE_BLK_KEY3);
    return true;
}
esp_efuse_purpose_t esp_efuse_get_key_purpose(esp_efuse_block_t block) {
    event();
    assert(block == EFUSE_BLK_KEY2 || block == EFUSE_BLK_KEY3);
    if (secret_purpose || purpose_changed) {
        return ESP_EFUSE_KEY_PURPOSE_HMAC_UP;
    }
    return block == EFUSE_BLK_KEY2 ? ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST0
                                   : ESP_EFUSE_KEY_PURPOSE_SECURE_BOOT_DIGEST1;
}
bool esp_efuse_get_key_dis_read(esp_efuse_block_t block) {
    event();
    assert(block == EFUSE_BLK_KEY2 || block == EFUSE_BLK_KEY3);
    return digest_read_protected;
}
esp_err_t esp_efuse_read_block(esp_efuse_block_t block, void *out, size_t offset_bits,
                               size_t size_bits) {
    event();
    assert((block == EFUSE_BLK_KEY2 || block == EFUSE_BLK_KEY3) && offset_bits == 0U &&
           size_bits == 256U && !digest_read_protected && !secret_purpose && !purpose_changed);
    ++digest_reads;
    memcpy(out, block == EFUSE_BLK_KEY2 ? companion_cota_deployment_s3_native_root : wrong_root,
           32U);
    if (digest_zero)
        memset(out, 0, 32U);
    if (digest_erased)
        memset(out, 0xff, 32U);
    if (revoke_after_read)
        slot_revoked = true;
    if (purpose_after_read)
        purpose_changed = true;
    if (protect_after_read)
        digest_read_protected = true;
    return digest_read_failed || (second_slot_read_failed && block == EFUSE_BLK_KEY3) ? ESP_ERR_FAIL
                                                                                      : ESP_OK;
}
esp_err_t esp_efuse_mac_get_default(uint8_t mac[6]) {
    event();
    memcpy(mac, current_mac, 6U);
    return mac_ok ? ESP_OK : ESP_ERR_FAIL;
}
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype,
                                                const char *label) {
    event();
    assert(type == ESP_PARTITION_TYPE_DATA && subtype == ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS &&
           strcmp(label, "nvs_keys") == 0);
    return keys_present ? &keys_partition : NULL;
}
esp_err_t nvs_flash_read_security_cfg(const esp_partition_t *partition, nvs_sec_cfg_t *cfg) {
    event();
    ++keys_reads;
    assert(partition == &keys_partition);
    memcpy(cfg, key_record, sizeof(*cfg));
    if (cfg_mismatch) {
        cfg->eky[0] ^= 1U;
    }
    return keys_ok ? ESP_OK : ESP_ERR_FAIL;
}
esp_err_t esp_partition_mmap(const esp_partition_t *partition, size_t offset, size_t bytes,
                             int memory, const void **out, esp_partition_mmap_handle_t *handle) {
    event();
    assert(partition == &keys_partition && offset == 0U && bytes == 68U &&
           memory == ESP_PARTITION_MMAP_DATA);
    ++maps;
    *out = map_null ? NULL : key_record;
    *handle = 123U;
    return map_ok ? ESP_OK : ESP_ERR_FAIL;
}
void esp_partition_munmap(esp_partition_mmap_handle_t handle) {
    assert(handle == 123U);
    ++unmaps;
}
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *p, uint32_t bytes) {
    event();
    for (uint32_t i = 0U; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return crc;
}

static void defaults(void) {
    memcpy(current_mac, valid_record + 28U, 6U);
    memset(key_record, 0xa5, 64U);
    uint32_t crc = esp_rom_crc32_le(UINT32_MAX, key_record, 64U);
    memcpy(key_record + 64U, &crc, sizeof(crc));
    callbacks = 0U;
    memset(wrong_root, 0xa7, sizeof(wrong_root));
    memcpy(slots[0], valid_record, 288U);
    memcpy(slots[1], valid_record, 288U);
}

static void denied(void) {
    companion_s3_ota_target_facts_t facts = {true, true, true};
    assert(!companion_cota_deployment_read_facts(&facts));
    assert(!facts.physical_binding_released && !facts.secure_boot_facts_verified &&
           !facts.flash_encryption_facts_verified);
}

static void accepted(void) {
    companion_s3_ota_target_facts_t facts = {0};
    assert(companion_cota_deployment_read_facts(&facts));
    assert(facts.physical_binding_released && facts.secure_boot_facts_verified &&
           facts.flash_encryption_facts_verified);
}

static void crypto_cases(void) {
    const uint8_t *mac = valid_record + 28U;
    assert(companion_cota_deployment_record_validate(valid_record, 288U, mac, test_public_key));
    assert(companion_cota_deployment_record_validate(changed_record, 288U, mac, test_public_key));
    assert(!companion_cota_deployment_record_validate(NULL, 288U, mac, test_public_key));
    assert(!companion_cota_deployment_record_validate(valid_record, 287U, mac, test_public_key));
    assert(!companion_cota_deployment_record_validate(valid_record, 289U, mac, test_public_key));
    assert(!companion_cota_deployment_record_validate(valid_record, 288U, NULL, test_public_key));
    assert(!companion_cota_deployment_record_validate(valid_record, 288U, mac, NULL));
    assert(!companion_cota_deployment_record_validate(valid_record, 288U, mac, wrong_public_key));
    assert(
        !companion_cota_deployment_record_validate(valid_record, 288U, mac, production_public_key));
    for (unsigned i = 0U; i < 288U; ++i) {
        uint8_t corrupted[288];
        memcpy(corrupted, valid_record, sizeof(corrupted));
        corrupted[i] ^= 1U;
        assert(!companion_cota_deployment_record_validate(corrupted, 288U, mac, test_public_key));
    }
    for (unsigned i = 0U; i < sizeof(invalid_records) / sizeof(invalid_records[0]); ++i) {
        assert(!companion_cota_deployment_record_validate(invalid_records[i], 288U, mac,
                                                          test_public_key));
    }
    printf("PASS crypto: two controls, 288 byte corruptions, %zu independently signed malformed/"
           "wrong-domain/high-S/boundary records; actual mbedTLS ES256/SHA\n",
           sizeof(invalid_records) / sizeof(invalid_records[0]));
}

static void root_failure(unsigned scenario) {
    switch (scenario) {
    case 10:
        digest_zero = true;
        break;
    case 11:
        digest_erased = true;
        break;
    case 12:
        digest_read_failed = true;
        break;
    case 13:
        digest_read_protected = true;
        break;
    case 14:
        purpose_missing = true;
        break;
    case 15:
        purpose_changed = true;
        break;
    case 16:
        slot_revoked = true;
        break;
    case 17:
        revoke_after_read = true;
        break;
    case 18:
        invalid_block = true;
        break;
    case 19:
        secret_purpose = true;
        break;
    case 20:
        alternate_root = true;
        second_slot_read_failed = true;
        break;
    case 21:
        purpose_after_read = true;
        break;
    case 22:
        protect_after_read = true;
        break;
    default:
        assert(false);
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    defaults();
    if (strncmp(argv[1], "production-", 11U) == 0) {
        const uint8_t *issued = companion_cota_deployment_witness[0];
        assert(memcmp(issued, companion_cota_deployment_witness[1], 288U) == 0);
        assert(companion_cota_deployment_record_validate(issued, 288U, issued + 28U,
                                                         production_public_key));
        assert(!companion_cota_deployment_record_validate(issued, 288U, issued + 28U,
                                                          test_public_key));
        for (unsigned i = 0U; i < 288U; ++i) {
            uint8_t corrupted[288];
            memcpy(corrupted, issued, sizeof(corrupted));
            corrupted[i] ^= 1U;
            assert(!companion_cota_deployment_record_validate(corrupted, 288U, issued + 28U,
                                                              production_public_key));
        }
        verifies = 0U;
        memcpy(current_mac, issued + 28U, 6U);
        if (strcmp(argv[1], "production-wrong-identity") == 0) {
            current_mac[5] ^= 1U;
            assert(!companion_cota_deployment_init());
            denied();
        } else {
            assert(strcmp(argv[1], "production-bound") == 0);
            assert(companion_cota_deployment_init());
            accepted();
            assert(verifies == 1U);
            for (unsigned i = 0U; i < 32U; ++i) {
                accepted();
            }
            assert(verifies == 1U);
            current_mac[5] ^= 1U;
            denied();
            current_mac[5] ^= 1U;
            accepted();
            secure = false;
            denied();
        }
        printf("PASS %s: issued production ES256, 288 corruptions and live identity/security; "
               "native facts mocked, no hardware claim\n",
               argv[1]);
        return 0;
    }
    if (strncmp(argv[1], "native-roots-", 13U) == 0) {
        const unsigned scenario = (unsigned)strtoul(argv[1] + 13U, NULL, 10);
        if (scenario >= 10U)
            root_failure(scenario);
        if (scenario == 1U)
            secure = false;
        if (scenario == 2U)
            encrypted = false;
        if (scenario == 3U)
            mode = ESP_FLASH_ENC_MODE_DEVELOPMENT;
        if (scenario == 4U)
            internal = false;
        if (scenario == 5U)
            roots_present = false;
        if (scenario == 6U)
            roots_ok = false;
        if (scenario == 7U)
            mac_ok = false;
        if (scenario == 8U)
            alternate_root = true;
        if (scenario == 9U)
            revoke_at = 7U;
        companion_cota_native_roots_t roots;
        memset(&roots, 0xa5, sizeof(roots));
        assert(!companion_cota_deployment_read_native_roots(NULL));
        const bool ok = companion_cota_deployment_read_native_roots(&roots);
        if (scenario == 0U || scenario == 8U) {
            assert(ok && roots.present_mask == (scenario == 0U ? 1U : 3U));
            assert(memcmp(roots.factory_mac, current_mac, 6U) == 0);
            assert(memcmp(roots.digests[0], companion_cota_deployment_s3_native_root, 32U) == 0);
            if (scenario == 8U)
                assert(memcmp(roots.digests[1], wrong_root, 32U) == 0);
        } else {
            const companion_cota_native_roots_t zero = {0};
            assert(!ok && memcmp(&roots, &zero, sizeof(roots)) == 0);
        }
        denied();
        assert(maps == 0U && keys_reads == 0U && verifies == 0U);
        printf("PASS native-roots-%u: public SDK facts only; deployment remains denied\n",
               scenario);
        return 0;
    }
    if (strncmp(argv[1], "root-admission-", 15U) == 0) {
        root_failure((unsigned)strtoul(argv[1] + 15U, NULL, 10));
        assert(!companion_cota_deployment_init());
        denied();
        assert(maps == 0U && keys_reads == 0U && verifies == 0U);
        if ((!protect_after_read && digest_read_protected) || purpose_missing ||
            (!purpose_after_read && purpose_changed) || invalid_block || secret_purpose)
            assert(digest_reads == 0U);
        printf("PASS %s: root failure denies initialization before NVS/crypto\n", argv[1]);
        return 0;
    }
    if (strcmp(argv[1], "crypto") == 0) {
        crypto_cases();
        return 0;
    }
    assert(!companion_cota_deployment_read_facts(NULL));
    denied();
    if (strcmp(argv[1], "disabled") == 0) {
        if (strcmp(argv[1], "disabled") == 0) {
            companion_cota_native_roots_t roots;
            memset(&roots, 0xa5, sizeof(roots));
            const companion_cota_native_roots_t zero = {0};
            assert(!companion_cota_deployment_read_native_roots(&roots));
            assert(memcmp(&roots, &zero, sizeof(roots)) == 0);
        }
        assert(!companion_cota_deployment_init());
        denied();
    } else if (strncmp(argv[1], "init-failure-", 13U) == 0) {
        switch ((unsigned)strtoul(argv[1] + 13U, NULL, 10)) {
        case 0:
            keys_present = false;
            break;
        case 1:
            keys_partition.encrypted = false;
            break;
        case 2:
            keys_ok = false;
            break;
        case 3:
            map_ok = false;
            break;
        case 4:
            map_null = true;
            break;
        case 5:
            key_record[64] ^= 1U;
            break;
        case 6:
            cfg_mismatch = true;
            break;
        case 7:
            slots[0][224] ^= 1U;
            slots[1][224] ^= 1U;
            break;
        case 8:
            keys_partition.size = 67U;
            break;
        case 9:
            memset(slots, 0, sizeof(slots));
            break;
        default:
            assert(false);
        }
        assert(!companion_cota_deployment_init());
        denied();
        assert(maps == unmaps || !map_ok);
    } else if (strncmp(argv[1], "init-revoke-", 12U) == 0) {
        revoke_at = (unsigned)strtoul(argv[1] + 12U, NULL, 10);
        (void)companion_cota_deployment_init();
        denied();
        assert(callbacks >= revoke_at);
    } else {
        assert(companion_cota_deployment_init());
        assert(verifies == 1U);
        printf("INIT_CALLBACKS=%u\n", callbacks);
        accepted();
        const unsigned verified = verifies;
        assert(maps == 1U && unmaps == 0U && keys_reads == 1U);
        callbacks = 0U;
        if (strcmp(argv[1], "nominal") == 0) {
            for (unsigned i = 0U; i < 32U; ++i) {
                accepted();
            }
            printf("LIVE_CALLBACKS=%u\n", callbacks / 32U);
        } else if (strncmp(argv[1], "root-live-", 10U) == 0) {
            root_failure((unsigned)strtoul(argv[1] + 10U, NULL, 10));
            denied();
        } else if (strncmp(argv[1], "revoke-", 7U) == 0) {
            revoke_at = (unsigned)strtoul(argv[1] + 7U, NULL, 10);
            denied();
            assert(callbacks >= revoke_at);
        } else if (strncmp(argv[1], "failure-", 8U) == 0) {
            switch ((unsigned)strtoul(argv[1] + 8U, NULL, 10)) {
            case 0:
                secure = false;
                break;
            case 1:
                encrypted = false;
                break;
            case 2:
                mode = ESP_FLASH_ENC_MODE_DEVELOPMENT;
                break;
            case 3:
                internal = false;
                break;
            case 4:
                roots_present = false;
                break;
            case 5:
                roots_ok = false;
                break;
            case 6:
                alternate_root = true;
                break;
            case 7:
                mac_ok = false;
                break;
            case 8:
                current_mac[5] ^= 1U;
                break;
            case 9:
                keys_partition.encrypted = false;
                break;
            case 10:
                key_record[0] ^= 1U;
                break;
            case 11:
                key_record[64] ^= 1U;
                break;
            case 12:
                slots[0][0] ^= 1U;
                break;
            case 13:
                slots[1][0] ^= 1U;
                break;
            case 14:
                memcpy(slots[0], changed_record, 288U);
                memcpy(slots[1], changed_record, 288U);
                break;
            case 15:
                mutate_key_at = 15U;
                break;
            case 16:
                mutate_mac_at = 15U;
                break;
            case 17:
                memset(slots, 0, sizeof(slots));
                break;
            default:
                assert(false);
            }
            denied();
        } else {
            assert(false);
        }
        assert(verifies == verified);
        assert(maps == 1U && unmaps == 0U && keys_reads == 1U);
    }
    printf("PASS %s: actual read-only provider, verifies=%u maps=%u unmaps=%u keys_reads=%u\n",
           argv[1], verifies, maps, unmaps, keys_reads);
    return 0;
}
