#include "cota_storage_snapshot.h"
#include "sdkconfig.h"

#if defined(CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT) && CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT

#if !defined(CONFIG_COMPANION_COTA_STORAGE_WITNESS) || !CONFIG_COMPANION_COTA_STORAGE_WITNESS ||   \
    !defined(CONFIG_COMPANION_COTA_NVS_PRESERVE) || !CONFIG_COMPANION_COTA_NVS_PRESERVE
#error "Encrypted storage snapshot requires read-only NVS and storage maintenance"
#endif

#include "bootloader_random.h"
#include "esp_app_desc.h"
#include "esp_flash.h"
#include "esp_flash_encrypt.h"
#include "esp_mac.h"
#include "esp_memory_utils.h"
#include "esp_random.h"
#include "esp_secure_boot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/gcm.h"
#include "mbedtls/hkdf.h"
#include "mbedtls/sha256.h"
#include <string.h>

enum { FLASH_BYTES = 0x1000000, KEY_ADDRESS = 0xfff000, BLOCKS = FLASH_BYTES / 4096 };
static uint8_t plaintext[COMPANION_COTA_SNAPSHOT_BLOCK_BYTES];
static uint8_t frame[COMPANION_COTA_SNAPSHOT_FRAME_BYTES];
static const uint8_t hkdf_info[] = "companion-core:s3-storage-snapshot:v1";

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

static bool security(void) {
    return esp_ptr_internal(plaintext) && esp_ptr_internal(frame) && !esp_secure_boot_enabled() &&
           !esp_flash_encryption_enabled();
}

static bool geometry(void) {
    uint32_t bytes = 0U;
    return esp_flash_get_size(NULL, &bytes) == ESP_OK && bytes == FLASH_BYTES;
}

static int rng(void *context, unsigned char *output, size_t bytes) {
    (void)context;
    esp_fill_random(output, bytes);
    return 0;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

static bool derive(uint8_t header[COMPANION_COTA_SNAPSHOT_HEADER_BYTES], mbedtls_gcm_context *gcm,
                   uint32_t counter) {
    const char *recipient_hex = CONFIG_COMPANION_COTA_SNAPSHOT_RECIPIENT;
    uint8_t peer[66] = {65}, public_point[66] = {0}, secret[32] = {0}, key[32] = {0};
    size_t public_bytes = 0U, secret_bytes = 0U;
    bool ok = strlen(recipient_hex) == 130U;
    for (size_t i = 0U; i < 65U && ok; ++i) {
        int high = hex_digit(recipient_hex[2U * i]), low = hex_digit(recipient_hex[2U * i + 1U]);
        ok = high >= 0 && low >= 0;
        if (ok) {
            peer[1U + i] = (uint8_t)((high << 4) | low);
        }
    }
    const esp_app_desc_t *app = esp_app_get_description();
    ok = ok && peer[1] == 4U && app != NULL && app->secure_version == counter &&
         memchr(app->version, '\0', 23U) != NULL;
    mbedtls_ecdh_context ecdh;
    mbedtls_ecdh_init(&ecdh);
    if (ok) {
        /* This branch executes before RF/ADC/I2S/product services. Always turn
         * the documented early-boot entropy source off, including failures. */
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
            memcpy(header, "COTASNP1", 8U);
            put32(header + 8U, FLASH_BYTES);
            put32(header + 12U, sizeof(plaintext));
            put32(header + 16U, counter);
            ok = esp_read_mac(header + 24U, ESP_MAC_BASE) == ESP_OK;
            memcpy(header + 32U, public_point + 1U, 65U);
            esp_fill_random(header + 97U, 40U); /* Salt32, nonce prefix8. */
            memcpy(header + 169U, app->version, strlen(app->version));
            ok = ok && mbedtls_sha256(peer + 1U, 65U, header + 137U, 0) == 0 &&
                 mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), header + 97U, 32U,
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

static bool encrypt(mbedtls_gcm_context *gcm, const uint8_t header_hash[32],
                    const uint8_t nonce_prefix[8], uint32_t index, uint32_t bytes) {
    uint8_t nonce[12], aad[48];
    put32(frame, index);
    put32(frame + 4U, index * sizeof(plaintext));
    put32(frame + 8U, bytes);
    put32(frame + 12U, bytes == 0U ? 1U : 0U);
    memcpy(aad, header_hash, 32U);
    memcpy(aad + 32U, frame, 16U);
    memcpy(nonce, nonce_prefix, 8U);
    for (unsigned i = 0U; i < 4U; ++i) {
        nonce[8U + i] = (uint8_t)(index >> ((3U - i) * 8U));
    }
    return mbedtls_gcm_crypt_and_tag(gcm, MBEDTLS_GCM_ENCRYPT, bytes, nonce, sizeof(nonce), aad,
                                     sizeof(aad), plaintext, frame + 16U, 16U,
                                     frame + 16U + bytes) == 0;
}

companion_cota_snapshot_status_t
companion_cota_storage_snapshot_run(const companion_cota_nvs_preserve_status_t *keys,
                                    const companion_cota_storage_status_t *storage,
                                    companion_cota_snapshot_emit_t emit, void *context) {
    companion_cota_snapshot_status_t status = {.result = COMPANION_COTA_SNAPSHOT_GATE_REJECTED};
    if (keys == NULL || storage == NULL || emit == NULL ||
        keys->result != COMPANION_COTA_NVS_READY || keys->writes != 0U || !keys->nvs_unchanged ||
        keys->source_counter == 0U || storage->result != COMPANION_COTA_STORAGE_READY ||
        storage->ranges != 10U || storage->covered_bytes != KEY_ADDRESS) {
        return status;
    }
    if (!security()) {
        status.result = COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED;
        return status;
    }
    if (!geometry()) {
        status.result = COMPANION_COTA_SNAPSHOT_GEOMETRY_REJECTED;
        return status;
    }
    uint8_t header[COMPANION_COTA_SNAPSHOT_HEADER_BYTES] = {0}, header_hash[32] = {0};
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    status.result = COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED;
    if (!derive(header, &gcm, keys->source_counter) ||
        mbedtls_sha256(header, sizeof(header), header_hash, 0) != 0) {
        goto done;
    }
    status.result = COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED;
    if (!emit(true, header, sizeof(header), context)) {
        goto done;
    }
    for (uint32_t index = 0U; index < BLOCKS; ++index) {
        status.result = COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED;
        if (!security()) {
            goto done;
        }
        status.result = COMPANION_COTA_SNAPSHOT_READ_REJECTED;
        if (esp_flash_read(NULL, plaintext, index * sizeof(plaintext), sizeof(plaintext)) !=
                ESP_OK ||
            esp_flash_read(NULL, frame + 16U, index * sizeof(plaintext), sizeof(plaintext)) !=
                ESP_OK) {
            goto done;
        }
        status.result = COMPANION_COTA_SNAPSHOT_UNSTABLE;
        if (memcmp(plaintext, frame + 16U, sizeof(plaintext)) != 0) {
            goto done;
        }
        status.result = COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED;
        if (!encrypt(&gcm, header_hash, header + 129U, index, sizeof(plaintext))) {
            goto done;
        }
        wipe(plaintext, sizeof(plaintext));
        status.result = COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED;
        if (!emit(false, frame, sizeof(frame), context)) {
            goto done;
        }
        ++status.frames;
        /* Yield at every 4 KiB even with a fast USB endpoint. */
        vTaskDelay(1);
    }
    status.result = COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED;
    if (!security()) {
        goto done;
    }
    status.result = COMPANION_COTA_SNAPSHOT_GEOMETRY_REJECTED;
    if (!geometry()) {
        goto done;
    }
    status.result = COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED;
    if (!encrypt(&gcm, header_hash, header + 129U, BLOCKS, 0U)) {
        goto done;
    }
    status.result = COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED;
    if (!emit(false, frame, 32U, context)) {
        goto done;
    }
    status.covered_bytes = FLASH_BYTES;
    status.result = COMPANION_COTA_SNAPSHOT_READY;
done:
    mbedtls_gcm_free(&gcm);
    wipe(plaintext, sizeof(plaintext));
    wipe(frame, sizeof(frame));
    return status;
}

#else

companion_cota_snapshot_status_t
companion_cota_storage_snapshot_run(const companion_cota_nvs_preserve_status_t *keys,
                                    const companion_cota_storage_status_t *storage,
                                    companion_cota_snapshot_emit_t emit, void *context) {
    (void)keys;
    (void)storage;
    (void)emit;
    (void)context;
    return (companion_cota_snapshot_status_t){.result = COMPANION_COTA_SNAPSHOT_DISABLED};
}

#endif
