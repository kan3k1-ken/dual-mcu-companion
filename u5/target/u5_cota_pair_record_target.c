#include "u5_cota_pair_record_target.h"
#include "u5_ota_partitions.h"

#include "stm32u5xx_hal.h"
#include "u5_flash_cache.h"
#include <string.h>

_Static_assert(U5_COTA_PAIR_PROGRAM_BYTES == COMPANION_U5_OTA_FLASH_PROGRAM_BYTES,
               "pair writer must use the target Flash program unit");
_Static_assert(U5_COTA_PAIR_STORAGE_BYTES <= COMPANION_U5_OTA_FLASH_PAGE_BYTES,
               "pair writer must fit inside each allocated page");

#ifndef COMPANION_U5_COTA_PAIR_PROVISION
#define COMPANION_U5_COTA_PAIR_PROVISION 0
#endif
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
#include "u5_cota_deployment_target.h"
#endif

static bool read_copy(void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    (void)context;
    static const uint32_t addresses[] = {COMPANION_U5_COTA_PAIR_SLOT0_START,
                                         COMPANION_U5_COTA_PAIR_SLOT1_START};
    if (slot >= 2U || bytes == NULL || length != U5_COTA_PAIR_RECORD_BYTES) {
        return false;
    }
    memcpy(bytes, (const void *)(uintptr_t)addresses[slot], length);
    return true;
}

bool companion_u5_cota_pair_record_target_read(void *context, u5_cota_pair_record_t *record) {
    (void)context;
    uint8_t local_uid[12];
    const volatile uint8_t *hardware_uid = (const volatile uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < sizeof(local_uid); ++i) {
        local_uid[i] = hardware_uid[i];
    }
    return u5_cota_pair_record_load(read_copy, NULL, local_uid, record);
}

#if COMPANION_U5_COTA_PAIR_PROVISION == 1
typedef struct {
    const u5_cota_pair_record_t *record;
    u5_cota_pair_install_guard_fn guard;
    void *context;
} install_context_t;

static bool allowed(void *context, const u5_cota_pair_record_t *record) {
    const install_context_t *install = context;
    companion_u5_cota_trust_snapshot_t initial;
    uint8_t uid[12];
    const volatile uint8_t *hardware_uid = (const volatile uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < sizeof(uid); ++i) {
        uid[i] = hardware_uid[i];
    }
    return record == install->record && memcmp(uid, record->u5_uid, sizeof(uid)) == 0 &&
           companion_u5_cota_deployment_target_initial_trust(&initial) &&
           install->guard(install->context, record);
}

static bool read_storage(void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    (void)context;
    if (slot >= 2U || bytes == NULL || length != U5_COTA_PAIR_STORAGE_BYTES) {
        return false;
    }
    const uint32_t address =
        slot == 0U ? COMPANION_U5_COTA_PAIR_SLOT0_START : COMPANION_U5_COTA_PAIR_SLOT1_START;
    memcpy(bytes, (const void *)(uintptr_t)address, length);
    return true;
}

static bool program_storage(void *context, uint8_t slot, size_t offset, const uint8_t *bytes,
                            size_t length) {
    const install_context_t *install = context;
    if (slot >= 2U || bytes == NULL || length != U5_COTA_PAIR_PROGRAM_BYTES ||
        offset > U5_COTA_PAIR_STORAGE_BYTES - U5_COTA_PAIR_PROGRAM_BYTES ||
        offset % U5_COTA_PAIR_PROGRAM_BYTES != 0U ||
        (uintptr_t)bytes % U5_COTA_PAIR_PROGRAM_BYTES != 0U || !allowed(context, install->record)) {
        return false;
    }
    const uint32_t address =
        (slot == 0U ? COMPANION_U5_COTA_PAIR_SLOT0_START : COMPANION_U5_COTA_PAIR_SLOT1_START) +
        (uint32_t)offset;
    const volatile uint8_t *current = (const volatile uint8_t *)(uintptr_t)address;
    for (size_t i = 0U; i < length; ++i) {
        if (current[i] != UINT8_MAX) {
            return false;
        }
    }
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    const bool programmed = allowed(context, install->record) &&
                            HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, address,
                                              (uint32_t)(uintptr_t)bytes) == HAL_OK;
    const bool cache_ok = companion_u5_flash_invalidate_icache();
    const HAL_StatusTypeDef locked = HAL_FLASH_Lock();
    return programmed && cache_ok && locked == HAL_OK &&
           memcmp((const void *)(uintptr_t)address, bytes, length) == 0 &&
           allowed(context, install->record);
}
#endif

u5_cota_pair_install_result_t
companion_u5_cota_pair_record_target_install(const u5_cota_pair_record_t *record,
                                             u5_cota_pair_install_guard_fn guard, void *context) {
#if COMPANION_U5_COTA_PAIR_PROVISION != 1
    (void)record;
    (void)guard;
    (void)context;
    return U5_COTA_PAIR_INSTALL_DISABLED;
#else
    if (record == NULL || guard == NULL) {
        return U5_COTA_PAIR_INSTALL_REFUSED;
    }
    install_context_t install = {.record = record, .guard = guard, .context = context};
    const u5_cota_pair_install_config_t config = {
        .context = &install, .read = read_storage, .program = program_storage, .guard = allowed};
    uint8_t uid[12];
    const volatile uint8_t *hardware_uid = (const volatile uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < sizeof(uid); ++i) {
        uid[i] = hardware_uid[i];
    }
    return u5_cota_pair_record_install(&config, uid, record);
#endif
}
