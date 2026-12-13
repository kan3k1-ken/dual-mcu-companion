#include "cota_partition_identity.h"

#include "esp_flash_encrypt.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_secure_boot.h"
#include "mbedtls/sha256.h"
#include "sdkconfig.h"

#include <string.h>

#define SIGNATURE_SECTOR_BYTES UINT32_C(4096)

#if defined(CONFIG_SECURE_BOOT) && CONFIG_SECURE_BOOT && defined(CONFIG_SECURE_BOOT_V2_ENABLED) && \
    CONFIG_SECURE_BOOT_V2_ENABLED && defined(CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME) &&              \
    CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME && defined(CONFIG_SECURE_SIGNED_ON_UPDATE) &&             \
    CONFIG_SECURE_SIGNED_ON_UPDATE
#define COTA_NATIVE_VERIFIER_AVAILABLE 1
#else
#define COTA_NATIVE_VERIFIER_AVAILABLE 0
#endif

#if COTA_NATIVE_VERIFIER_AVAILABLE
static const esp_partition_t *measured_running;
static uint8_t running_digest[COMPANION_S3_COTA_IDENTITY_HASH_BYTES];
static uint32_t running_bytes;

static bool security_ready(void) {
    return esp_secure_boot_enabled() && esp_flash_encryption_enabled() &&
           esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE;
}
#endif

static bool measure_partition(const esp_partition_t *partition, uint32_t expected_bytes,
                              uint8_t digest[COMPANION_S3_COTA_IDENTITY_HASH_BYTES],
                              uint32_t *image_bytes) {
    if (image_bytes != NULL) {
        *image_bytes = 0U;
    }
    if (digest == NULL) {
        return false;
    }
    memset(digest, 0, COMPANION_S3_COTA_IDENTITY_HASH_BYTES);
#if !COTA_NATIVE_VERIFIER_AVAILABLE
    (void)partition;
    (void)expected_bytes;
    return false;
#else
    if (partition == NULL || partition->type != ESP_PARTITION_TYPE_APP ||
        partition->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
        partition->subtype > ESP_PARTITION_SUBTYPE_APP_OTA_1 ||
        partition->size < 2U * SIGNATURE_SECTOR_BYTES ||
        partition->size > COMPANION_S3_COTA_IDENTITY_MAX_BYTES ||
        partition->address > UINT32_MAX - partition->size || expected_bytes > partition->size ||
        !security_ready()) {
        return false;
    }
    const esp_partition_pos_t position = {
        .offset = partition->address,
        .size = partition->size,
    };
    esp_image_metadata_t metadata = {0};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &metadata) != ESP_OK ||
        metadata.start_addr != partition->address ||
        metadata.image.magic != ESP_IMAGE_HEADER_MAGIC || metadata.image.segment_count == 0U ||
        metadata.image.segment_count > ESP_IMAGE_MAX_SEGMENTS ||
        metadata.image.hash_appended != 1U || metadata.image_len < 2U * SIGNATURE_SECTOR_BYTES ||
        metadata.image_len > partition->size || metadata.image_len % SIGNATURE_SECTOR_BYTES != 0U ||
        (expected_bytes != 0U && metadata.image_len != expected_bytes)) {
        return false;
    }

    /* With the compiled and actual SBv2 RSA verifier above, image_len includes
     * the complete native signature sector. Never infer a length from the
     * SDK app digest, a client header, or the whole application-slot capacity. */
    mbedtls_sha256_context sha;
    uint8_t buffer[512];
    uint8_t computed[COMPANION_S3_COTA_IDENTITY_HASH_BYTES];
    uint32_t offset = 0U;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts(&sha, 0) == 0;
    while (ok && offset < metadata.image_len) {
        const uint32_t remaining = metadata.image_len - offset;
        const size_t bytes = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        ok = esp_partition_read(partition, offset, buffer, bytes) == ESP_OK &&
             mbedtls_sha256_update(&sha, buffer, bytes) == 0;
        offset += (uint32_t)bytes;
    }
    ok = ok && mbedtls_sha256_finish(&sha, computed) == 0 && security_ready();
    mbedtls_sha256_free(&sha);
    if (!ok) {
        return false;
    }
    memcpy(digest, computed, sizeof(computed));
    if (image_bytes != NULL) {
        *image_bytes = metadata.image_len;
    }
    return true;
#endif
}

bool companion_s3_cota_measure_running_image(void) {
#if COTA_NATIVE_VERIFIER_AVAILABLE
    measured_running = esp_ota_get_running_partition();
    return measure_partition(measured_running, 0U, running_digest, &running_bytes);
#else
    return false;
#endif
}

bool companion_s3_cota_partition_identity(const esp_partition_t *partition, uint32_t expected_bytes,
                                          uint8_t digest[COMPANION_S3_COTA_IDENTITY_HASH_BYTES],
                                          uint32_t *image_bytes) {
#if COTA_NATIVE_VERIFIER_AVAILABLE
    if (partition != NULL && partition == esp_ota_get_running_partition()) {
        if (image_bytes != NULL) {
            *image_bytes = 0U;
        }
        if (digest == NULL) {
            return false;
        }
        if (partition != measured_running || running_bytes == 0U ||
            (expected_bytes != 0U && running_bytes != expected_bytes) || !security_ready()) {
            memset(digest, 0, sizeof(running_digest));
            return false;
        }
        memcpy(digest, running_digest, sizeof(running_digest));
        if (image_bytes != NULL) {
            *image_bytes = running_bytes;
        }
        return true;
    }
#endif
    return measure_partition(partition, expected_bytes, digest, image_bytes);
}
