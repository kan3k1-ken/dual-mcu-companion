#include "espclaw_fat_recovery.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "wear_levelling.h"

#include <stdint.h>
#include <string.h>

#define FAT_SECTOR_BYTES 4096U

static const char *const TAG = "s3_claw_fat";

static uint32_t read16(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U);
}

static uint32_t read32(const uint8_t *bytes) { return read16(bytes) | (read16(bytes + 2U) << 16U); }

static uint16_t fat12_entry(const uint8_t *fat, uint32_t cluster) {
    const uint32_t offset = cluster + cluster / 2U;
    const uint32_t pair = read16(fat + offset);
    return (uint16_t)((cluster & 1U) != 0U ? pair >> 4U : pair & 0xfffU);
}

static bool fat12_header_valid(const uint8_t *fat, uint8_t media) {
    return fat12_entry(fat, 0U) == (uint16_t)(0xf00U | media) && fat12_entry(fat, 1U) == 0xfffU;
}

static bool fat12_valid(const uint8_t *fat, uint32_t clusters, uint8_t media) {
    if (!fat12_header_valid(fat, media)) {
        return false;
    }
    for (uint32_t cluster = 2U; cluster < clusters + 2U; ++cluster) {
        const uint16_t next = fat12_entry(fat, cluster);
        if (next != 0U && next < 0xff7U && (next < 2U || next >= clusters + 2U)) {
            return false;
        }
        if (next == 0U || next == 0xff7U) {
            continue;
        }
        uint32_t current = cluster;
        uint32_t remaining = clusters;
        while (fat12_entry(fat, current) < 0xff8U) {
            const uint16_t link = fat12_entry(fat, current);
            if (remaining-- == 0U || link < 2U || link >= clusters + 2U) {
                return false;
            }
            current = link;
        }
    }
    return true;
}

static bool read_pending(uint8_t *pending, bool *present) {
    nvs_handle_t journal;
    const esp_err_t open_status = nvs_open("claw_fat_fix", NVS_READONLY, &journal);
    *present = false;
    if (open_status == ESP_ERR_NVS_NOT_FOUND) {
        return true;
    }
    if (open_status != ESP_OK) {
        return false;
    }
    size_t bytes = 64U;
    const esp_err_t status = nvs_get_blob(journal, "pending", pending, &bytes);
    nvs_close(journal);
    *present = status == ESP_OK && bytes == 64U;
    return status == ESP_ERR_NVS_NOT_FOUND || *present;
}

static bool erased_sector(const uint8_t *sector) {
    for (size_t index = 0U; index < FAT_SECTOR_BYTES; ++index) {
        if (sector[index] != 0xffU) {
            return false;
        }
    }
    return true;
}

static bool recover_fat(wl_handle_t handle, uint8_t *workspace) {
    uint8_t *boot = workspace;
    uint8_t *primary = workspace + FAT_SECTOR_BYTES;
    uint8_t *mirror = workspace + 2U * FAT_SECTOR_BYTES;
    if (wl_sector_size(handle) != FAT_SECTOR_BYTES ||
        wl_read(handle, 0U, boot, FAT_SECTOR_BYTES) != ESP_OK) {
        return false;
    }
    uint8_t pending[64];
    bool resuming;
    if (!read_pending(pending, &resuming)) {
        return false;
    }
    /* Limit repair to the small FAT12 layout used by the internal Claw volume. */
    if (boot[510] != 0x55U || boot[511] != 0xaaU || read16(boot + 11U) != FAT_SECTOR_BYTES ||
        boot[16] != 2U || read16(boot + 22U) != 1U) {
        return !resuming;
    }
    const uint32_t reserved = read16(boot + 14U);
    const uint32_t root_entries = read16(boot + 17U);
    const uint32_t total = read16(boot + 19U) != 0U ? read16(boot + 19U) : read32(boot + 32U);
    const uint32_t cluster_sectors = boot[13];
    const uint32_t overhead =
        reserved + 2U + (root_entries * 32U + FAT_SECTOR_BYTES - 1U) / FAT_SECTOR_BYTES;
    if (reserved == 0U || root_entries == 0U || total <= overhead ||
        total > wl_size(handle) / FAT_SECTOR_BYTES || cluster_sectors == 0U ||
        (cluster_sectors & (cluster_sectors - 1U)) != 0U) {
        return false;
    }
    const uint32_t clusters = (total - overhead) / cluster_sectors;
    if (clusters == 0U || clusters >= 4085U || (clusters + 1U) * 3U / 2U + 1U >= FAT_SECTOR_BYTES) {
        return false;
    }
    const size_t primary_offset = (size_t)reserved * FAT_SECTOR_BYTES;
    if (wl_read(handle, primary_offset, primary, FAT_SECTOR_BYTES) != ESP_OK ||
        wl_read(handle, primary_offset + FAT_SECTOR_BYTES, mirror, FAT_SECTOR_BYTES) != ESP_OK) {
        return false;
    }

    uint8_t expected[64];
    const bool primary_valid = fat12_valid(primary, clusters, boot[21]);
    if (!resuming && primary_valid) {
        return true;
    }
    if ((!resuming && !erased_sector(primary)) || !fat12_valid(mirror, clusters, boot[21]) ||
        mbedtls_sha256(boot, FAT_SECTOR_BYTES, expected, 0) != 0 ||
        mbedtls_sha256(mirror, FAT_SECTOR_BYTES, expected + 32U, 0) != 0 ||
        (resuming && memcmp(pending, expected, sizeof(expected)) != 0)) {
        ESP_LOGW(TAG, "FAT12 damage requires diagnosis; no validated recovery source");
        return false;
    }
    nvs_handle_t journal;
    if (nvs_open("claw_fat_fix", NVS_READWRITE, &journal) != ESP_OK) {
        return false;
    }
    bool ok = resuming || (nvs_set_blob(journal, "pending", expected, sizeof(expected)) == ESP_OK &&
                           nvs_commit(journal) == ESP_OK);
    if (ok && memcmp(primary, mirror, FAT_SECTOR_BYTES) != 0) {
        /* Keep the mirror intact until the primary has passed full readback. */
        ok = wl_erase_range(handle, primary_offset, FAT_SECTOR_BYTES) == ESP_OK &&
             wl_write(handle, primary_offset, mirror, FAT_SECTOR_BYTES) == ESP_OK &&
             wl_read(handle, primary_offset, primary, FAT_SECTOR_BYTES) == ESP_OK &&
             memcmp(primary, mirror, FAT_SECTOR_BYTES) == 0;
    }
    if (ok) {
        ok = nvs_erase_key(journal, "pending") == ESP_OK && nvs_commit(journal) == ESP_OK;
    }
    nvs_close(journal);
    if (ok) {
        ESP_LOGI(TAG, "primary FAT12 restored from validated mirror");
    } else {
        ESP_LOGW(TAG, "FAT12 recovery incomplete; retained mirror and recovery journal");
    }
    return ok;
}

bool companion_s3_espclaw_fat_recover(void) {
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "storage");
    if (partition == NULL) {
        return false;
    }
    uint8_t *workspace =
        heap_caps_malloc(3U * FAT_SECTOR_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (workspace == NULL) {
        return false;
    }
    wl_handle_t handle = WL_INVALID_HANDLE;
    bool ok = wl_mount(partition, &handle) == ESP_OK;
    if (ok) {
        ok = recover_fat(handle, workspace);
        if (wl_unmount(handle) != ESP_OK) {
            ok = false;
        }
    }
    heap_caps_free(workspace);
    return ok;
}
