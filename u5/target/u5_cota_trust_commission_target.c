#include "u5_cota_trust_commission_target.h"

#include "u5_cota_admission_target.h"
#include "u5_cota_deployment_target.h"
#include "u5_ota_rollback_counter_target.h"
#include "u5_ota_partitions.h"
#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING == 1
#include "bootutil/bootutil_public.h"
#include "stm32u5xx_hal.h"
#include "u5_flash_cache.h"
#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

typedef struct {
    bool (*guard)(void *context);
    void *context;
} target_config_t;
/* cppcheck-suppress constParameterCallback -- shared effect callback ABI is void *. */
static bool effect_allowed(void *context) {
    const target_config_t *target = context;
    return target->guard(target->context);
}
static bool authenticate(void *context, companion_u5_cota_trust_snapshot_t *initial) {
    (void)context;
    return companion_u5_cota_deployment_target_initial_trust(initial);
}
static bool source_ready(void *context) {
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_ota_image_state_t confirmation;
    uint8_t digest[32];
    uint32_t count, counter;
    (void)context;
    return boot_swap_type() == BOOT_SWAP_TYPE_NONE &&
           companion_u5_ota_rollback_counter_load(companion_u5_ota_rollback_target_storage(),
                                                  &rollback) &&
           companion_u5_cota_admission_target_read_running_image_identity(&count, digest, &counter,
                                                                          &confirmation) &&
           count != 0U && counter != 0U && counter == rollback.counter &&
           confirmation == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED &&
           boot_swap_type() == BOOT_SWAP_TYPE_NONE;
}
static bool read_flash(void *context, uint32_t address, uint8_t *bytes, size_t count) {
    (void)context;
    const uint32_t pages_end =
        COMPANION_U5_OTA_ADMISSION_SLOT1_START + COMPANION_U5_OTA_FLASH_PAGE_BYTES;
    const uint32_t install_end =
        COMPANION_U5_COTA_INSTALL_JOURNAL_START + COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES;
    bool in_pages = address >= COMPANION_U5_OTA_TRUST_SLOT0_START && address <= pages_end &&
                    count <= pages_end - address;
    bool in_install = address >= COMPANION_U5_COTA_INSTALL_JOURNAL_START &&
                      address <= install_end && count <= install_end - address;
    if (bytes == NULL || count == 0U || (!in_pages && !in_install))
        return false;
    memcpy(bytes, (const void *)(uintptr_t)address, count);
    return true;
}
static bool program_flash(void *context, uint32_t address, const uint8_t *bytes, size_t count) {
    if (address != COMPANION_U5_OTA_TRUST_SLOT0_START || bytes == NULL ||
        count != COMPANION_U5_COTA_TRUST_RECORD_BYTES ||
        (uintptr_t)bytes % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U || !effect_allowed(context) ||
        HAL_FLASH_Unlock() != HAL_OK)
        return false;
    bool success = true;
    for (size_t offset = 0U; offset < count; offset += COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) {
        if (!effect_allowed(context) ||
            HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, address + (uint32_t)offset,
                              (uint32_t)(uintptr_t)(bytes + offset)) != HAL_OK) {
            success = false;
            break;
        }
    }
    const bool cache_ok = companion_u5_flash_invalidate_icache();
    HAL_StatusTypeDef locked = HAL_FLASH_Lock();
    return success && cache_ok && locked == HAL_OK && effect_allowed(context);
}
#endif

companion_u5_cota_trust_commission_result_t
companion_u5_cota_trust_commission_target(bool (*guard)(void *context), void *context) {
#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING != 1
    (void)guard;
    (void)context;
    return COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED;
#else
    if (guard == NULL)
        return COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED;
    target_config_t target = {.guard = guard, .context = context};
    const companion_u5_cota_trust_commission_config_t config = {.context = &target,
                                                                .authenticate = authenticate,
                                                                .source_ready = source_ready,
                                                                .effect_allowed = effect_allowed,
                                                                .read = read_flash,
                                                                .program = program_flash};
    return companion_u5_cota_trust_commission(&config);
#endif
}

bool companion_u5_cota_trust_commission_target_observe(
    companion_u5_cota_commission_observation_t *observation,
    companion_u5_cota_trust_commission_result_t result) {
#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING != 1
    (void)observation;
    (void)result;
    return false;
#else
    uint8_t records[2][COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    companion_u5_cota_trust_state_t selected = {0};
    companion_u5_ota_rollback_counter_t rollback = {0};
    companion_u5_ota_image_state_t confirmation;
    uint32_t image_bytes;
    struct tc_sha256_state_struct hash;
    if (observation == NULL) {
        return false;
    }
    memset(observation, 0, sizeof(*observation));
    if (!companion_u5_cota_deployment_target_observe(observation)) {
        return false;
    }
    for (size_t slot = 0U; slot < 2U; ++slot) {
        uint32_t address =
            slot == 0U ? COMPANION_U5_OTA_TRUST_SLOT0_START : COMPANION_U5_OTA_TRUST_SLOT1_START;
        if (!read_flash(NULL, address, records[slot], sizeof(records[slot])) ||
            tc_sha256_init(&hash) != TC_CRYPTO_SUCCESS ||
            tc_sha256_update(&hash, records[slot], sizeof(records[slot])) != TC_CRYPTO_SUCCESS ||
            tc_sha256_final(observation->trust_hash[slot], &hash) != TC_CRYPTO_SUCCESS) {
            return false;
        }
    }
    if (companion_u5_cota_trust_select(records[0], records[1], &selected)) {
        observation->trust[0] = 1U;
        observation->trust[1] = selected.generation;
        observation->trust[2] = selected.snapshot.epoch;
        observation->trust[3] = selected.slot;
    }
    if (companion_u5_ota_rollback_counter_load(companion_u5_ota_rollback_target_storage(),
                                               &rollback)) {
        observation->source[2] = rollback.counter;
    }
    if (companion_u5_cota_admission_target_read_running_image_identity(
            &image_bytes, observation->image_hash, &observation->source[1], &confirmation)) {
        observation->source[0] = image_bytes != 0U ? 1U : 0U;
        observation->source[3] = confirmation == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED ? 1U : 0U;
    }
    observation->source[4] = boot_swap_type() == BOOT_SWAP_TYPE_NONE ? 1U : 0U;
    observation->result = (uint32_t)result;
    observation->schema = 1U;
    return true;
#endif
}
