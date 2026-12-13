#include "u5_cota_trust_commission.h"
#include "u5_ota_partitions.h"
#include <string.h>

static bool erased(const companion_u5_cota_trust_commission_config_t *config, uint32_t address,
                   uint32_t count) {
    uint8_t block[128];
    for (uint32_t offset = 0U; offset < count;) {
        size_t chunk = count - offset;
        if (chunk > sizeof(block))
            chunk = sizeof(block);
        if (!config->read(config->context, address + offset, block, chunk))
            return false;
        for (size_t i = 0U; i < chunk; ++i)
            if (block[i] != UINT8_MAX)
                return false;
        offset += (uint32_t)chunk;
    }
    return true;
}

companion_u5_cota_trust_commission_result_t
companion_u5_cota_trust_commission(const companion_u5_cota_trust_commission_config_t *config) {
    companion_u5_cota_trust_snapshot_t initial = {0};
    companion_u5_cota_trust_state_t current = {0};
    _Alignas(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES)
        uint8_t slot0[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    uint8_t slot1[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    const uint32_t pages[] = {
        COMPANION_U5_OTA_TRUST_SLOT0_START, COMPANION_U5_OTA_TRUST_SLOT1_START,
        COMPANION_U5_OTA_ADMISSION_SLOT0_START, COMPANION_U5_OTA_ADMISSION_SLOT1_START};
    if (config == NULL || config->authenticate == NULL || config->source_ready == NULL ||
        config->effect_allowed == NULL || config->read == NULL || config->program == NULL ||
        !config->read(config->context, pages[0], slot0, sizeof(slot0)) ||
        !config->read(config->context, pages[1], slot1, sizeof(slot1)))
        return COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED;
    if (companion_u5_cota_trust_select(slot0, slot1, &current))
        return COMPANION_U5_COTA_TRUST_COMMISSION_PRESENT;
    if (!config->authenticate(config->context, &initial) ||
        memcmp(initial.environment, "release", sizeof("release")) != 0 || initial.epoch != 0U ||
        !initial.keys[0].enabled || initial.keys[1].enabled ||
        !companion_u5_cota_trust_record_encode(&initial, 1U, slot0, sizeof(slot0)) ||
        !config->source_ready(config->context) || !config->effect_allowed(config->context))
        return COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED;
    for (size_t i = 0U; i < sizeof(pages) / sizeof(pages[0]); ++i)
        if (!erased(config, pages[i], COMPANION_U5_OTA_FLASH_PAGE_BYTES))
            return COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED;
    if (!erased(config, COMPANION_U5_COTA_INSTALL_JOURNAL_START,
                COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES) ||
        !config->source_ready(config->context) || !config->effect_allowed(config->context) ||
        !config->authenticate(config->context, &initial) ||
        !companion_u5_cota_trust_record_encode(&initial, 1U, slot1, sizeof(slot1)) ||
        memcmp(slot0, slot1, sizeof(slot0)) != 0 || !config->effect_allowed(config->context) ||
        !config->program(config->context, pages[0], slot0, sizeof(slot0)) ||
        !config->read(config->context, pages[0], slot1, sizeof(slot1)) ||
        memcmp(slot1, slot0, sizeof(slot0)) != 0 || !config->effect_allowed(config->context))
        return COMPANION_U5_COTA_TRUST_COMMISSION_REFUSED;
    return COMPANION_U5_COTA_TRUST_COMMISSION_PROGRAMMED;
}
