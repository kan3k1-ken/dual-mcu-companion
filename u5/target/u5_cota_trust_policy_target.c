#include "u5_cota_trust_policy_target.h"

#include "u5_ota_partitions.h"

#include <string.h>

#include "stm32u5xx_hal.h"
#include "u5_flash_cache.h"

static const uint32_t slot_addresses[COMPANION_U5_COTA_TRUST_SLOT_COUNT] = {
    COMPANION_U5_OTA_TRUST_SLOT0_START,
    COMPANION_U5_OTA_TRUST_SLOT1_START,
};

static bool valid_slot(uint8_t slot, size_t size) {
    return slot < COMPANION_U5_COTA_TRUST_SLOT_COUNT &&
           size == COMPANION_U5_COTA_TRUST_RECORD_BYTES;
}

static bool target_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    (void)context;
    if (!valid_slot(slot, size) || record == NULL) {
        return false;
    }
    memcpy(record, (const void *)(uintptr_t)slot_addresses[slot], size);
    return true;
}

static bool target_erase(void *context, uint8_t slot) {
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = UINT32_MAX;
    HAL_StatusTypeDef lock_status;
    bool success = false;
    (void)context;
    if (slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT || HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    erase.TypeErase = FLASH_TYPEERASE_PAGES;
    erase.Banks = FLASH_BANK_2;
    erase.Page = (slot_addresses[slot] - UINT32_C(0x08100000)) / COMPANION_U5_OTA_FLASH_PAGE_BYTES;
    erase.NbPages = 1U;
    if (HAL_FLASHEx_Erase(&erase, &page_error) == HAL_OK && page_error == UINT32_MAX &&
        companion_u5_flash_invalidate_icache()) {
        success = true;
    }
    lock_status = HAL_FLASH_Lock();
    return success && lock_status == HAL_OK;
}

static bool target_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    HAL_StatusTypeDef lock_status;
    bool success = false;
    (void)context;
    if (!valid_slot(slot, size) || record == NULL ||
        (slot_addresses[slot] % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) != 0U ||
        HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    for (size_t offset = 0U; offset < size; offset += COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, slot_addresses[slot] + (uint32_t)offset,
                              (uint32_t)(uintptr_t)(record + offset)) != HAL_OK) {
            (void)companion_u5_flash_invalidate_icache();
            HAL_FLASH_Lock();
            return false;
        }
    }
    success = companion_u5_flash_invalidate_icache() &&
              memcmp((const void *)(uintptr_t)slot_addresses[slot], record, size) == 0;
    lock_status = HAL_FLASH_Lock();
    return success && lock_status == HAL_OK;
}

const companion_u5_cota_trust_storage_t *companion_u5_cota_trust_target_storage(void) {
    static const companion_u5_cota_trust_storage_t storage = {
        .context = NULL,
        .read = target_read,
        .erase = target_erase,
        .program = target_program,
    };
    return &storage;
}
