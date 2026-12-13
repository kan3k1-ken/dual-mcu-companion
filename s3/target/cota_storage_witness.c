#include "cota_storage_witness.h"
#include "sdkconfig.h"

#if defined(CONFIG_COMPANION_COTA_STORAGE_WITNESS) && CONFIG_COMPANION_COTA_STORAGE_WITNESS

#if !defined(CONFIG_COMPANION_COTA_NVS_PRESERVE) || !CONFIG_COMPANION_COTA_NVS_PRESERVE
#error "Storage witness requires the safe read-only NVS maintenance profile"
#endif

#include "esp_flash.h"
#include "esp_flash_encrypt.h"
#include "esp_memory_utils.h"
#include "esp_secure_boot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/md5.h"
#include "mbedtls/sha256.h"
#include <string.h>

enum { FLASH_BYTES = 0x1000000, KEY_ADDRESS = 0xfff000, IO_BYTES = 1024 };
static uint8_t io[IO_BYTES];
static const companion_cota_storage_range_t layout[] = {
    {.name = "bootloader", .address = 0, .bytes = 0x8000},
    {.name = "partition-table", .address = 0x8000, .bytes = 0x1000},
    {.name = "nvs", .address = 0x9000, .bytes = 0x4000},
    {.name = "otadata", .address = 0xd000, .bytes = 0x2000},
    {.name = "phy-init", .address = 0xf000, .bytes = 0x1000},
    {.name = "model", .address = 0x10000, .bytes = 0x400000},
    {.name = "ota0-full", .address = 0x410000, .bytes = 0x500000},
    {.name = "ota1-full", .address = 0x910000, .bytes = 0x500000},
    {.name = "filesystems", .address = 0xe10000, .bytes = 0x1ef000},
    /* Supplemental comparison to the original protected descriptor snapshot. */
    {.name = "ota1-descriptor", .address = 0x910000, .bytes = 0x1000}};

static void wipe(void *data, size_t bytes) {
    volatile uint8_t *p = data;
    for (size_t i = 0U; i < bytes; ++i) {
        p[i] = 0U;
    }
}

static bool security(void) {
    return esp_ptr_internal(io) && !esp_secure_boot_enabled() && !esp_flash_encryption_enabled();
}

static bool geometry(void) {
    uint32_t bytes = 0U;
    return esp_flash_get_size(NULL, &bytes) == ESP_OK && bytes == FLASH_BYTES;
}

static bool digest(companion_cota_storage_range_t *range) {
    mbedtls_md5_context md5;
    mbedtls_sha256_context sha;
    mbedtls_md5_init(&md5);
    mbedtls_sha256_init(&sha);
    bool ok = range->bytes != 0U && range->address < KEY_ADDRESS &&
              range->bytes <= KEY_ADDRESS - range->address && mbedtls_md5_starts(&md5) == 0 &&
              mbedtls_sha256_starts(&sha, 0) == 0;
    for (uint32_t offset = 0U; offset < range->bytes && ok;) {
        const uint32_t remaining = range->bytes - offset;
        const uint32_t bytes = remaining < sizeof(io) ? remaining : (uint32_t)sizeof(io);
        ok = esp_flash_read(NULL, io, range->address + offset, bytes) == ESP_OK &&
             mbedtls_md5_update(&md5, io, bytes) == 0 &&
             mbedtls_sha256_update(&sha, io, bytes) == 0;
        offset += bytes;
        if ((offset & 0xffffU) == 0U) {
            vTaskDelay(1);
        }
    }
    ok = ok && mbedtls_md5_finish(&md5, range->md5) == 0 &&
         mbedtls_sha256_finish(&sha, range->sha256) == 0;
    mbedtls_md5_free(&md5);
    mbedtls_sha256_free(&sha);
    wipe(io, sizeof(io));
    return ok;
}

companion_cota_storage_status_t
companion_cota_storage_witness_run(const companion_cota_nvs_preserve_status_t *keys,
                                   companion_cota_storage_emit_t emit, void *context) {
    companion_cota_storage_status_t status = {.result = COMPANION_COTA_STORAGE_GATE_REJECTED};
    if (keys == NULL || emit == NULL || keys->result != COMPANION_COTA_NVS_READY ||
        keys->writes != 0U || !keys->nvs_unchanged || keys->source_counter == 0U) {
        return status;
    }
    if (!geometry()) {
        status.result = COMPANION_COTA_STORAGE_GEOMETRY_REJECTED;
        return status;
    }
    for (size_t i = 0U; i < sizeof(layout) / sizeof(layout[0]); ++i) {
        if (!security()) {
            status.result = COMPANION_COTA_STORAGE_SECURITY_REJECTED;
            return status;
        }
        companion_cota_storage_range_t first = layout[i], second = layout[i];
        if (!digest(&first) || !digest(&second)) {
            status.result = COMPANION_COTA_STORAGE_READ_REJECTED;
            return status;
        }
        if (memcmp(first.md5, second.md5, sizeof(first.md5)) != 0 ||
            memcmp(first.sha256, second.sha256, sizeof(first.sha256)) != 0) {
            status.result = COMPANION_COTA_STORAGE_UNSTABLE;
            return status;
        }
        emit(&first, context);
        ++status.ranges;
    }
    if (!security()) {
        status.result = COMPANION_COTA_STORAGE_SECURITY_REJECTED;
    } else if (!geometry()) {
        status.result = COMPANION_COTA_STORAGE_GEOMETRY_REJECTED;
    } else {
        status.covered_bytes = KEY_ADDRESS;
        status.result = COMPANION_COTA_STORAGE_READY;
    }
    return status;
}

#else

companion_cota_storage_status_t
companion_cota_storage_witness_run(const companion_cota_nvs_preserve_status_t *keys,
                                   companion_cota_storage_emit_t emit, void *context) {
    (void)keys;
    (void)emit;
    (void)context;
    return (companion_cota_storage_status_t){.result = COMPANION_COTA_STORAGE_DISABLED};
}

#endif
