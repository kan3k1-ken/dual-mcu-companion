#include "cota_fe_install.h"
#include "sdkconfig.h"

#if defined(CONFIG_COMPANION_COTA_FE_KEY_INSTALL) && CONFIG_COMPANION_COTA_FE_KEY_INSTALL

#if !defined(CONFIG_COMPANION_COTA_STORAGE_WITNESS) || !CONFIG_COMPANION_COTA_STORAGE_WITNESS ||   \
    !defined(CONFIG_COMPANION_COTA_NVS_PRESERVE) || !CONFIG_COMPANION_COTA_NVS_PRESERVE ||         \
    (defined(CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT) && CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT) || \
    (defined(CONFIG_SECURE_FLASH_ENC_ENABLED) && CONFIG_SECURE_FLASH_ENC_ENABLED) ||               \
    (defined(CONFIG_SECURE_BOOT) && CONFIG_SECURE_BOOT) ||                                         \
    (defined(CONFIG_EFUSE_VIRTUAL) && CONFIG_EFUSE_VIRTUAL) ||                                     \
    !defined(CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC) || !CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC ||           \
    (defined(CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC) && CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC)
#error "FE key installation requires exclusive pre-security read-only storage maintenance"
#endif

#include "bootloader_random.h"
#include "esp_app_desc.h"
#include "esp_efuse.h"
#include "esp_efuse_table.h"
#include "esp_flash.h"
#include "esp_flash_encrypt.h"
#include "esp_mac.h"
#include "esp_memory_utils.h"
#include "esp_random.h"
#include "esp_secure_boot.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/gcm.h"
#include "mbedtls/hkdf.h"
#include "mbedtls/sha256.h"
#include <string.h>

static bool attempted;
static const uint8_t hkdf_info[] = "companion-core:s3-host-fe-install:v1";

static void wipe(void *data, size_t bytes) {
    volatile uint8_t *p = data;
    for (size_t i = 0U; i < bytes; ++i) {
        p[i] = 0U;
    }
}

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        p[i] = (uint8_t)(value >> (i * 8U));
    }
}

static bool decode(const char *hex, uint8_t *out, size_t bytes) {
    if (strlen(hex) != 2U * bytes) {
        return false;
    }
    for (size_t i = 0U; i < 2U * bytes; ++i) {
        const char c = hex[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) {
            return false;
        }
        if ((i & 1U) == 0U) {
            out[i / 2U] = (uint8_t)(digit << 4);
        } else {
            out[i / 2U] |= (uint8_t)digit;
        }
    }
    return true;
}

static bool security(bool installed) {
    const uint8_t probe = 0U;
    uint32_t flash_bytes = 0U;
    size_t crypt_count = 0U;
    if (!esp_ptr_internal(&probe) || esp_secure_boot_enabled() || esp_flash_encryption_enabled() ||
        esp_efuse_read_field_cnt(ESP_EFUSE_SPI_BOOT_CRYPT_CNT, &crypt_count) != ESP_OK ||
        crypt_count != 0U || esp_flash_get_size(NULL, &flash_bytes) != ESP_OK ||
        flash_bytes != 0x1000000U ||
        esp_efuse_get_key_purpose(EFUSE_BLK_KEY0) != ESP_EFUSE_KEY_PURPOSE_HMAC_UP ||
        !esp_efuse_get_key_dis_read(EFUSE_BLK_KEY0) ||
        !esp_efuse_get_key_dis_write(EFUSE_BLK_KEY0) ||
        !esp_efuse_get_keypurpose_dis_write(EFUSE_BLK_KEY0)) {
        return false;
    }
    for (esp_efuse_block_t block = EFUSE_BLK_KEY0; block < EFUSE_BLK_KEY_MAX; ++block) {
        const esp_efuse_purpose_t purpose = esp_efuse_get_key_purpose(block);
        if ((purpose == ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY ||
             purpose == ESP_EFUSE_KEY_PURPOSE_XTS_AES_256_KEY_1 ||
             purpose == ESP_EFUSE_KEY_PURPOSE_XTS_AES_256_KEY_2) &&
            (!installed || block != EFUSE_BLK_KEY1 ||
             purpose != ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY)) {
            return false;
        }
    }
    if (!installed) {
        return esp_efuse_key_block_unused(EFUSE_BLK_KEY1);
    }
    return esp_efuse_get_key_purpose(EFUSE_BLK_KEY1) == ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY &&
           esp_efuse_get_key_dis_read(EFUSE_BLK_KEY1) &&
           esp_efuse_get_key_dis_write(EFUSE_BLK_KEY1) &&
           esp_efuse_get_keypurpose_dis_write(EFUSE_BLK_KEY1);
}

static int rng(void *context, unsigned char *output, size_t bytes) {
    (void)context;
    esp_fill_random(output, bytes);
    return 0;
}

static bool derive(uint8_t hello[COMPANION_COTA_FE_HELLO_BYTES], mbedtls_gcm_context *gcm,
                   uint32_t counter) {
    uint8_t peer[66] = {65}, public_point[66] = {0}, secret[32] = {0}, key[32] = {0};
    size_t public_bytes = 0U, secret_bytes = 0U;
    const esp_app_desc_t *app = esp_app_get_description();
    bool ok = app != NULL && app->secure_version == counter && app->version[0] != 0 &&
              memchr(app->version, 0, sizeof(app->version)) != NULL &&
              strstr(app->version, "-dirty") == NULL &&
              decode(CONFIG_COMPANION_COTA_FE_INSTALL_RECIPIENT, peer + 1U, 65U) && peer[1] == 4U &&
              decode(CONFIG_COMPANION_COTA_FE_INSTALL_BINDING, hello + 165U, 32U);
    mbedtls_ecdh_context ecdh;
    mbedtls_ecdh_init(&ecdh);
    if (ok) {
        bootloader_random_enable();
        ok = mbedtls_ecdh_setup(&ecdh, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
             mbedtls_ecdh_make_public(&ecdh, &public_bytes, public_point, sizeof(public_point), rng,
                                      NULL) == 0 &&
             public_bytes == sizeof(public_point) && public_point[0] == 65U &&
             public_point[1] == 4U && mbedtls_ecdh_read_public(&ecdh, peer, sizeof(peer)) == 0 &&
             mbedtls_ecdh_calc_secret(&ecdh, &secret_bytes, secret, sizeof(secret), rng, NULL) ==
                 0 &&
             secret_bytes == sizeof(secret);
        if (ok) {
            memcpy(hello, "COTAFEK1", 8U);
            put32(hello + 8U, counter);
            hello[12] = 1U; /* KEY1, never the existing HMAC KEY0. */
            hello[13] = 1U; /* Protocol version. */
            ok = esp_read_mac(hello + 16U, ESP_MAC_BASE) == ESP_OK;
            memcpy(hello + 24U, public_point + 1U, 65U);
            esp_fill_random(hello + 89U, 44U); /* Salt32 and GCM nonce12. */
            memcpy(hello + 197U, app->version, strlen(app->version));
            ok = ok && mbedtls_sha256(peer + 1U, 65U, hello + 133U, 0) == 0 &&
                 mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), hello + 89U, 32U,
                              secret, sizeof(secret), hkdf_info, sizeof(hkdf_info) - 1U, key,
                              sizeof(key)) == 0 &&
                 mbedtls_gcm_setkey(gcm, MBEDTLS_CIPHER_ID_AES, key, 256U) == 0;
        }
        bootloader_random_disable();
    }
    mbedtls_ecdh_free(&ecdh);
    wipe(peer, sizeof(peer));
    wipe(public_point, sizeof(public_point));
    wipe(secret, sizeof(secret));
    wipe(key, sizeof(key));
    return ok;
}

companion_cota_fe_status_t
companion_cota_fe_install_run(const companion_cota_nvs_preserve_status_t *keys,
                              const companion_cota_storage_status_t *storage,
                              companion_cota_fe_emit_t emit, companion_cota_fe_receive_t receive,
                              void *context) {
    companion_cota_fe_status_t status = {.result = COMPANION_COTA_FE_GATE_REJECTED};
    if (attempted) {
        return status;
    }
    attempted = true;
    if (keys == NULL || storage == NULL || emit == NULL || receive == NULL ||
        keys->result != COMPANION_COTA_NVS_READY || keys->writes != 0U || !keys->nvs_unchanged ||
        keys->source_counter == 0U || storage->result != COMPANION_COTA_STORAGE_READY ||
        storage->ranges != 10U || storage->covered_bytes != 0xfff000U) {
        return status;
    }
    status.result = COMPANION_COTA_FE_SECURITY_REJECTED;
    if (!security(false)) {
        return status;
    }
    uint8_t hello[COMPANION_COTA_FE_HELLO_BYTES] = {0}, reply[COMPANION_COTA_FE_REPLY_BYTES] = {0};
    uint8_t plaintext[33] = {0};
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    status.result = COMPANION_COTA_FE_CRYPTO_REJECTED;
    if (!esp_ptr_internal(hello) || !esp_ptr_internal(reply) || !esp_ptr_internal(plaintext) ||
        !derive(hello, &gcm, keys->source_counter)) {
        goto done;
    }
    status.result = COMPANION_COTA_FE_TRANSPORT_REJECTED;
    if (!emit(hello, sizeof(hello), context) || !receive(reply, sizeof(reply), context)) {
        goto done;
    }
    status.result = COMPANION_COTA_FE_CRYPTO_REJECTED;
    if (mbedtls_gcm_auth_decrypt(&gcm, sizeof(plaintext), hello + 121U, 12U, hello, sizeof(hello),
                                 reply + sizeof(plaintext), 16U, reply, plaintext) != 0) {
        goto done;
    }
    status.result = COMPANION_COTA_FE_COMMAND_REJECTED;
    uint8_t key_bits = 0U, inverted_bits = 0U;
    for (size_t i = 1U; i < sizeof(plaintext); ++i) {
        key_bits |= plaintext[i];
        inverted_bits |= (uint8_t)~plaintext[i];
    }
    if (plaintext[0] > 1U || key_bits == 0U || inverted_bits == 0U) {
        goto done;
    }
    status.result = COMPANION_COTA_FE_SECURITY_REJECTED;
    if (!security(false)) {
        goto done;
    }
    if (plaintext[0] == 0U) {
        status.result = COMPANION_COTA_FE_VALIDATED;
        goto done;
    }
    /* No retry, repair, counter burn, activation or other mutation. The official
     * SDK batches key, purpose and read/write/purpose protection.
     * Any failure after this call is uncertain and requires retained evidence. */
    status.result = COMPANION_COTA_FE_WRITE_UNCERTAIN;
    status.write_attempts = 1U;
    if (esp_efuse_write_key(EFUSE_BLK_KEY1, ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY, plaintext + 1U,
                            32U) == ESP_OK &&
        security(true)) {
        status.result = COMPANION_COTA_FE_INSTALLED;
    }
done:
    mbedtls_gcm_free(&gcm);
    wipe(plaintext, sizeof(plaintext));
    wipe(reply, sizeof(reply));
    wipe(hello, sizeof(hello));
    return status;
}

#else

companion_cota_fe_status_t
companion_cota_fe_install_run(const companion_cota_nvs_preserve_status_t *keys,
                              const companion_cota_storage_status_t *storage,
                              companion_cota_fe_emit_t emit, companion_cota_fe_receive_t receive,
                              void *context) {
    (void)keys;
    (void)storage;
    (void)emit;
    (void)receive;
    (void)context;
    return (companion_cota_fe_status_t){.result = COMPANION_COTA_FE_DISABLED};
}

#endif
