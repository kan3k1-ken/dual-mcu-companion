#include "u5_ota_image_confirmation_target.h"

#include "stm32u5xx_hal.h"
#include "u5_flash_cache.h"

#include <stdint.h>
#include <string.h>

#ifndef COMPANION_U5_OTA_PRIMARY_BUILD
#define COMPANION_U5_OTA_PRIMARY_BUILD 0
#endif

static bool target_read(void *context, uint32_t address, void *data, size_t size) {
    (void)context;
    if (data == NULL || size == 0U || size > COMPANION_U5_OTA_PRIMARY_BYTES ||
        address < COMPANION_U5_OTA_PRIMARY_START ||
        address > COMPANION_U5_OTA_PRIMARY_START + COMPANION_U5_OTA_PRIMARY_BYTES - size) {
        return false;
    }
    (void)memcpy(data, (const void *)(uintptr_t)address, size);
    return true;
}

static bool target_program(void *context, uint32_t address, const void *data, size_t size) {
    (void)context;
#if COMPANION_U5_OTA_PRIMARY_BUILD != 1
    (void)address;
    (void)data;
    (void)size;
    return false;
#else
    HAL_StatusTypeDef program_status;
    HAL_StatusTypeDef lock_status;
    bool cache_ok;

    if (data == NULL || size != COMPANION_U5_OTA_FLASH_PROGRAM_BYTES ||
        address != COMPANION_U5_OTA_IMAGE_OK_ADDRESS ||
        (address % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) != 0U ||
        ((uintptr_t)data % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) != 0U) {
        return false;
    }
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    program_status =
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, address, (uint32_t)(uintptr_t)data);
    cache_ok = companion_u5_flash_invalidate_icache();
    lock_status = HAL_FLASH_Lock();
    return program_status == HAL_OK && cache_ok && lock_status == HAL_OK;
#endif
}

bool companion_u5_ota_image_confirmation_target_init(
    companion_u5_ota_image_confirmation_t *confirmation) {
    if (confirmation == NULL) {
        return false;
    }
    *confirmation = (companion_u5_ota_image_confirmation_t){
        .read = target_read,
        .program = target_program,
        .context = NULL,
        .primary_build_enabled = COMPANION_U5_OTA_PRIMARY_BUILD == 1,
    };
    return true;
}
