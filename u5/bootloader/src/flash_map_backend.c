#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"

#include <limits.h>
#include <string.h>

#include "stm32u5xx_hal.h"
#include "u5_flash_cache.h"

#define FLASH_BASE_ADDRESS UINT32_C(0x08000000)
#define FLASH_TOTAL_BYTES UINT32_C(0x00200000)
#define FLASH_BANK_BYTES UINT32_C(0x00100000)
#define FLASH_PAGE_BYTES UINT32_C(0x00002000)
#define FLASH_WRITE_BYTES UINT32_C(16)

static const struct flash_area areas[] = {
    { FLASH_AREA_IMAGE_PRIMARY(0), FLASH_DEVICE_ID, 0, UINT32_C(0x00020000), UINT32_C(0x000D0000) },
    { FLASH_AREA_IMAGE_SECONDARY(0), FLASH_DEVICE_ID, 0, UINT32_C(0x000F0000), UINT32_C(0x000D0000) },
    { FLASH_AREA_IMAGE_SCRATCH, FLASH_DEVICE_ID, 0, UINT32_C(0x001C0000), UINT32_C(0x00010000) },
};

static int range_valid(const struct flash_area *area, uint32_t off, uint32_t len) {
    return area != NULL && off <= area->fa_size && len <= area->fa_size - off;
}

int flash_device_base(uint8_t device_id, uintptr_t *base) {
    if (device_id != FLASH_DEVICE_ID || base == NULL) {
        return -1;
    }
    *base = FLASH_BASE_ADDRESS;
    return 0;
}

int flash_area_open(uint8_t id, const struct flash_area **area) {
    size_t index;
    if (area == NULL) {
        return -1;
    }
    for (index = 0; index < sizeof(areas) / sizeof(areas[0]); ++index) {
        if (areas[index].fa_id == id) {
            *area = &areas[index];
            return 0;
        }
    }
    *area = NULL;
    return -1;
}

void flash_area_close(const struct flash_area *area) { (void)area; }

int flash_area_read(const struct flash_area *area, uint32_t off, void *dst, uint32_t len) {
    if (!range_valid(area, off, len) || (len > 0u && dst == NULL)) {
        return -1;
    }
    if (len == 0u) {
        return 0;
    }
    memcpy(dst, (const void *)(uintptr_t)(FLASH_BASE_ADDRESS + area->fa_off + off), len);
    return 0;
}

int flash_area_write(const struct flash_area *area, uint32_t off, const void *src, uint32_t len) {
    uint32_t cursor;
    uint32_t address;
    int status = -1;
    if (!range_valid(area, off, len) || src == NULL || (off % FLASH_WRITE_BYTES) != 0u ||
        (len % FLASH_WRITE_BYTES) != 0u) {
        return -1;
    }
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return -1;
    }
    address = FLASH_BASE_ADDRESS + area->fa_off + off;
    for (cursor = 0; cursor < len; cursor += FLASH_WRITE_BYTES) {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, address + cursor,
                              (uint32_t)(uintptr_t)((const uint8_t *)src + cursor)) != HAL_OK) {
            (void)companion_u5_flash_invalidate_icache();
            goto out;
        }
        if (!companion_u5_flash_invalidate_icache() ||
            memcmp((const void *)(uintptr_t)(address + cursor),
                   (const uint8_t *)src + cursor, FLASH_WRITE_BYTES) != 0) {
            goto out;
        }
    }
    status = 0;
out:
    if (HAL_FLASH_Lock() != HAL_OK) {
        status = -1;
    }
    return status;
}

int flash_area_erase(const struct flash_area *area, uint32_t off, uint32_t len) {
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = UINT32_MAX;
    uint32_t absolute;
    uint32_t remaining;
    int status = -1;
    if (!range_valid(area, off, len) || len == 0u || (off % FLASH_PAGE_BYTES) != 0u ||
        (len % FLASH_PAGE_BYTES) != 0u) {
        return -1;
    }
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return -1;
    }
    absolute = FLASH_BASE_ADDRESS + area->fa_off + off;
    remaining = len;
    while (remaining > 0u) {
        uint32_t bank_end = absolute < FLASH_BASE_ADDRESS + FLASH_BANK_BYTES
                                ? FLASH_BASE_ADDRESS + FLASH_BANK_BYTES
                                : FLASH_BASE_ADDRESS + FLASH_TOTAL_BYTES;
        uint32_t chunk = remaining < bank_end - absolute ? remaining : bank_end - absolute;
        erase.TypeErase = FLASH_TYPEERASE_PAGES;
        erase.Banks = absolute < FLASH_BASE_ADDRESS + FLASH_BANK_BYTES ? FLASH_BANK_1 : FLASH_BANK_2;
        erase.Page = (absolute - (erase.Banks == FLASH_BANK_1 ? FLASH_BASE_ADDRESS
                                                              : FLASH_BASE_ADDRESS + FLASH_BANK_BYTES)) /
                     FLASH_PAGE_BYTES;
        erase.NbPages = chunk / FLASH_PAGE_BYTES;
        if (HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK || page_error != UINT32_MAX ||
            !companion_u5_flash_invalidate_icache()) {
            goto out;
        }
        absolute += chunk;
        remaining -= chunk;
    }
    status = 0;
out:
    if (HAL_FLASH_Lock() != HAL_OK) {
        status = -1;
    }
    return status;
}

uint32_t flash_area_align(const struct flash_area *area) { (void)area; return FLASH_WRITE_BYTES; }
uint8_t flash_area_erased_val(const struct flash_area *area) { (void)area; return UINT8_C(0xFF); }

int flash_area_get_sectors(int area_id, uint32_t *count, struct flash_sector *sectors) {
    const struct flash_area *area;
    uint32_t required;
    uint32_t index;
    if (count == NULL || flash_area_open((uint8_t)area_id, &area) != 0) {
        return -1;
    }
    required = area->fa_size / FLASH_PAGE_BYTES;
    if (sectors == NULL || *count < required) {
        *count = required;
        return sectors == NULL ? 0 : -1;
    }
    for (index = 0; index < required; ++index) {
        sectors[index].fs_off = index * FLASH_PAGE_BYTES;
        sectors[index].fs_size = FLASH_PAGE_BYTES;
    }
    *count = required;
    return 0;
}

int flash_area_get_sector(const struct flash_area *area, uint32_t off,
                          struct flash_sector *sector) {
    if (area == NULL || sector == NULL || off >= area->fa_size) {
        return -1;
    }
    sector->fs_off = (off / FLASH_PAGE_BYTES) * FLASH_PAGE_BYTES;
    sector->fs_size = FLASH_PAGE_BYTES;
    return 0;
}

int flash_area_id_from_image_slot(int slot) { return flash_area_id_from_multi_image_slot(0, slot); }
int flash_area_id_from_multi_image_slot(int image_index, int slot) {
    if (image_index != 0) { return -1; }
    if (slot == 0) { return FLASH_AREA_IMAGE_PRIMARY(0); }
    if (slot == 1) { return FLASH_AREA_IMAGE_SECONDARY(0); }
    return -1;
}
int flash_area_id_to_multi_image_slot(int image_index, int area_id) {
    if (image_index != 0) { return -1; }
    if (area_id == FLASH_AREA_IMAGE_PRIMARY(0)) { return 0; }
    if (area_id == FLASH_AREA_IMAGE_SECONDARY(0)) { return 1; }
    return -1;
}
