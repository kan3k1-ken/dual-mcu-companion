#include "cota_first_provision.h"
#include "sdkconfig.h"

#if defined(CONFIG_COMPANION_COTA_FIRST_PROVISION) && CONFIG_COMPANION_COTA_FIRST_PROVISION

#if !defined(CONFIG_SECURE_BOOT) || !CONFIG_SECURE_BOOT || !defined(CONFIG_NVS_ENCRYPTION) ||      \
    !CONFIG_NVS_ENCRYPTION || !defined(CONFIG_SECURE_SIGNED_ON_UPDATE) ||                          \
    !CONFIG_SECURE_SIGNED_ON_UPDATE
#error "COTA first provisioning requires a Secure Boot and encrypted NVS maintenance build"
#endif

#include "cota_admission.h"
#include "cota_release_root.h"
#include "s3_cota_floor_journal.h"
#include "esp_flash_encrypt.h"
#include "esp_image_format.h"
#include "esp_memory_utils.h"
#include "esp_ota_ops.h"
#include "esp_secure_boot.h"
#include "mbedtls/sha256.h"
#include "nvs_flash.h"

#include <limits.h>
#include <string.h>

typedef struct {
    const char *name;
    const char *keys[2];
    const uint8_t *seed;
    size_t bytes;
    bool present[2];
} seed_namespace_t;

static bool attempted;

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        p[i] = (uint8_t)(value >> (8U * i));
    }
}

static uint32_t crc32(const uint8_t *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

static bool security(void) {
    const uint8_t stack_probe = 0U;
    return esp_ptr_internal(&stack_probe) && esp_secure_boot_enabled() &&
           esp_flash_encryption_enabled() &&
           esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE;
}

static bool source(uint32_t *counter) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    esp_app_desc_t desc;
    esp_ota_img_states_t state;
    esp_image_metadata_t metadata;
    if (running == NULL || boot == NULL || running->type != ESP_PARTITION_TYPE_APP ||
        running->address != boot->address ||
        esp_ota_get_partition_description(running, &desc) != ESP_OK ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD || desc.secure_version == 0U ||
        desc.secure_version > INT32_MAX || memchr(desc.version, 0, sizeof(desc.version)) == NULL ||
        desc.version[0] == 0 || strstr(desc.version, "-dirty") != NULL ||
        esp_ota_get_state_partition(running, &state) != ESP_OK ||
        (state != ESP_OTA_IMG_VALID && state != ESP_OTA_IMG_UNDEFINED)) {
        return false;
    }
    const esp_partition_pos_t position = {.offset = running->address, .size = running->size};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &metadata) != ESP_OK) {
        return false;
    }
    *counter = desc.secure_version;
    return true;
}

static bool mount_protected_nvs(void) {
    const esp_partition_t *keys = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS, "nvs_keys");
    nvs_sec_cfg_t cfg = {0};
    const bool ok = keys != NULL && keys->encrypted &&
                    nvs_flash_read_security_cfg(keys, &cfg) == ESP_OK &&
                    nvs_flash_secure_init(&cfg) == ESP_OK;
    volatile uint8_t *wipe = (volatile uint8_t *)&cfg;
    for (size_t i = 0U; i < sizeof(cfg); ++i) {
        wipe[i] = 0U;
    }
    return ok;
}

static bool history_empty(void) {
    static const struct {
        const char *name;
        const char *keys[2];
    } history[] = {{"joint_ota", {"journal0", "journal1"}},
                   {"cota_decision", {"decision0", "decision1"}},
                   {"cota_boot", {"boot0", "boot1"}},
                   {"cota_health", {"baseline0", "baseline1"}}};
    for (unsigned i = 0U; i < sizeof(history) / sizeof(history[0]); ++i) {
        nvs_handle_t handle;
        const esp_err_t opened = nvs_open(history[i].name, NVS_READONLY, &handle);
        if (opened == ESP_ERR_NVS_NOT_FOUND) {
            continue;
        }
        if (opened != ESP_OK) {
            return false;
        }
        bool empty = true;
        for (unsigned slot = 0U; slot < 2U; ++slot) {
            size_t bytes = 0U;
            if (nvs_get_blob(handle, history[i].keys[slot], NULL, &bytes) !=
                ESP_ERR_NVS_NOT_FOUND) {
                empty = false;
            }
        }
        nvs_close(handle);
        if (!empty) {
            return false;
        }
    }
    return true;
}

static bool inspect(seed_namespace_t *group, uint8_t *readback, size_t capacity) {
    nvs_handle_t handle;
    const esp_err_t opened = nvs_open(group->name, NVS_READONLY, &handle);
    if (opened == ESP_ERR_NVS_NOT_FOUND) {
        return true;
    }
    if (opened != ESP_OK) {
        return false;
    }
    bool ok = true;
    for (unsigned slot = 0U; slot < 2U; ++slot) {
        size_t bytes = capacity;
        const esp_err_t read = nvs_get_blob(handle, group->keys[slot], readback, &bytes);
        if (read == ESP_ERR_NVS_NOT_FOUND) {
            continue;
        }
        if (read != ESP_OK || bytes != group->bytes || memcmp(readback, group->seed, bytes) != 0) {
            ok = false;
            break;
        }
        group->present[slot] = true;
    }
    nvs_close(handle);
    return ok;
}

static bool install(const seed_namespace_t *group, uint8_t *readback, size_t capacity,
                    uint32_t counter, unsigned *written) {
    if (group->present[0] && group->present[1]) {
        return true;
    }
    uint32_t current_counter;
    nvs_handle_t handle;
    if (!security() || !source(&current_counter) || current_counter != counter ||
        nvs_open(group->name, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    bool ok = true;
    for (unsigned slot = 0U; slot < 2U && ok; ++slot) {
        if (group->present[slot]) {
            continue;
        }
        /* Recheck absence immediately before a write; unexpected SDK errors or
         * a changed existing record are never permission to overwrite it. */
        size_t bytes = 0U;
        ok = security() &&
             nvs_get_blob(handle, group->keys[slot], NULL, &bytes) == ESP_ERR_NVS_NOT_FOUND &&
             nvs_set_blob(handle, group->keys[slot], group->seed, group->bytes) == ESP_OK &&
             security() && nvs_commit(handle) == ESP_OK;
        if (ok) {
            bytes = capacity;
            ok = nvs_get_blob(handle, group->keys[slot], readback, &bytes) == ESP_OK &&
                 bytes == group->bytes && memcmp(readback, group->seed, bytes) == 0;
            if (ok) {
                ++*written;
            }
        }
    }
    nvs_close(handle);
    return ok;
}

companion_cota_provision_status_t companion_cota_first_provision_run(void) {
    companion_cota_provision_status_t status = {.result = COMPANION_COTA_PROVISION_WRITE_UNCERTAIN};
    if (attempted) {
        return status;
    }
    attempted = true;
    if (!security()) {
        status.result = COMPANION_COTA_PROVISION_SECURITY_REJECTED;
        return status;
    }
    if (!source(&status.source_counter)) {
        status.result = COMPANION_COTA_PROVISION_SOURCE_REJECTED;
        return status;
    }
    if (!mount_protected_nvs()) {
        status.result = COMPANION_COTA_PROVISION_STORAGE_REJECTED;
        return status;
    }
    if (!history_empty()) {
        status.result = COMPANION_COTA_PROVISION_HISTORY_REJECTED;
        return status;
    }
    companion_cota_trust_t trust = {.environment = "release", .epoch = 1U};
    trust.keys[0].enabled = true;
    trust.keys[0].id_bytes = 32U;
    memcpy(trust.keys[0].public_key, companion_cota_release_public_key, 65U);
    uint8_t trust_record[24U + COMPANION_COTA_TRUST_BYTES] = {0};
    uint8_t admission_record[COMPANION_COTA_ADMISSION_RECORD_BYTES] = {0};
    uint8_t floor_record[COMPANION_S3_COTA_FLOOR_RECORD_BYTES];
    uint8_t readback[COMPANION_COTA_ADMISSION_RECORD_BYTES];
    size_t policy_bytes;
    const companion_s3_cota_floor_record_t floor = {.generation = 1U,
                                                    .floor = status.source_counter};
    if (mbedtls_sha256(trust.keys[0].public_key, 65U, trust.keys[0].id, 0) != 0 ||
        !companion_cota_trust_encode(&trust, trust_record + 20U, COMPANION_COTA_TRUST_BYTES,
                                     &policy_bytes) ||
        !companion_s3_cota_floor_record_encode(&floor, floor_record)) {
        status.result = COMPANION_COTA_PROVISION_STORAGE_REJECTED;
        return status;
    }
    memcpy(trust_record, "CTP1", 4U);
    put32(trust_record + 12U, (uint32_t)policy_bytes);
    const size_t trust_bytes = 24U + policy_bytes;
    put32(trust_record + trust_bytes - 4U, crc32(trust_record, trust_bytes - 4U));
    memcpy(admission_record, "CAB1", 4U);
    put32(admission_record + 767U, crc32(admission_record, 767U));
    seed_namespace_t groups[] = {{.name = "cota_trust",
                                  .keys = {"policy0", "policy1"},
                                  .seed = trust_record,
                                  .bytes = trust_bytes},
                                 {.name = "cota_admit",
                                  .keys = {"binding0", "binding1"},
                                  .seed = admission_record,
                                  .bytes = sizeof(admission_record)},
                                 {.name = "cota_floor",
                                  .keys = {"floor0", "floor1"},
                                  .seed = floor_record,
                                  .bytes = sizeof(floor_record)}};
    /* Preflight every namespace before writing any: a used or conflicting
     * floor/admission must also prevent earlier trust initialization. */
    for (unsigned i = 0U; i < sizeof(groups) / sizeof(groups[0]); ++i) {
        if (!inspect(&groups[i], readback, sizeof(readback))) {
            status.result = COMPANION_COTA_PROVISION_HISTORY_REJECTED;
            return status;
        }
    }
    for (unsigned i = 0U; i < sizeof(groups) / sizeof(groups[0]); ++i) {
        if (!install(&groups[i], readback, sizeof(readback), status.source_counter,
                     &status.records_written)) {
            return status;
        }
    }
    for (unsigned i = 0U; i < sizeof(groups) / sizeof(groups[0]); ++i) {
        groups[i].present[0] = groups[i].present[1] = false;
        if (!inspect(&groups[i], readback, sizeof(readback)) || !groups[i].present[0] ||
            !groups[i].present[1]) {
            return status;
        }
    }
    uint32_t final_counter;
    if (!security() || !source(&final_counter) || final_counter != status.source_counter) {
        return status;
    }
    status.policy_epoch = trust.epoch;
    status.result = COMPANION_COTA_PROVISION_READY;
    return status;
}

#else

companion_cota_provision_status_t companion_cota_first_provision_run(void) {
    return (companion_cota_provision_status_t){.result = COMPANION_COTA_PROVISION_DISABLED};
}

#endif
