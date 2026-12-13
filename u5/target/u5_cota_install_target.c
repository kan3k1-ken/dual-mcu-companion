#include "u5_cota_install_target.h"

#include "u5_cota_admission_target.h"
#include "u5_ota_image_confirmation_target.h"
#include "u5_ota_partitions.h"

#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
#include "u5_cota_boot_image.h"
#include "bootutil/bootutil.h"
#include "bootutil_area.h"
#include "bootutil/bootutil_public.h"
#include "bootutil/fault_injection_hardening.h"
#include "bootutil_priv.h"
#include "flash_map_backend/flash_map_backend.h"
#include "storage/flash_map.h"
#include "sysflash/sysflash.h"
#include "stm32u5xx_hal.h"
#include "u5_flash_cache.h"

#include <string.h>

enum {
    COTA_FLASH_BANK2_START = 0x08100000U,
    COTA_MCU_BOOT_HEADER_BYTES = 0x200U,
    COTA_MCU_BOOT_VALIDATE_BUFFER_BYTES = 256U,
};

static bool stable_power(void *context);
static bool safety_ok(void *context);

static bool native_effect_allowed(void *context) {
    return stable_power(context) && safety_ok(context);
}

static bool secondary_range(uint32_t offset, size_t length) {
    return offset <= COMPANION_U5_OTA_SECONDARY_BYTES &&
           length <= COMPANION_U5_OTA_SECONDARY_BYTES - offset;
}

static bool journal_range(uint32_t offset, size_t length) {
    return offset <= COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES &&
           length <= COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES - offset;
}

static bool flash_range(uint32_t address, size_t length) {
    return address >= COMPANION_U5_OTA_FLASH_START && address <= COMPANION_U5_OTA_FLASH_END &&
           length <= COMPANION_U5_OTA_FLASH_END - address;
}

static bool journal_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    (void)context;
    if (bytes == NULL || !journal_range(offset, length)) {
        return false;
    }
    memcpy(bytes, (const void *)(uintptr_t)(COMPANION_U5_COTA_INSTALL_JOURNAL_START + offset),
           length);
    return true;
}

static bool image_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    (void)context;
    if (bytes == NULL || !secondary_range(offset, length)) {
        return false;
    }
    memcpy(bytes, (const void *)(uintptr_t)(COMPANION_U5_OTA_SECONDARY_START + offset), length);
    return true;
}

static bool erase_pages(void *context, uint32_t address, uint32_t bytes) {
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = UINT32_MAX;
    uint32_t remaining;
    bool success = false;

    if (bytes == 0U || address % COMPANION_U5_OTA_FLASH_PAGE_BYTES != 0U ||
        bytes % COMPANION_U5_OTA_FLASH_PAGE_BYTES != 0U || !flash_range(address, bytes) ||
        !native_effect_allowed(context) || HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    remaining = bytes;
    while (remaining != 0U) {
        const uint32_t bank_start = address < COTA_FLASH_BANK2_START ? COMPANION_U5_OTA_FLASH_START
                                                                     : COTA_FLASH_BANK2_START;
        const uint32_t bank_end =
            address < COTA_FLASH_BANK2_START ? COTA_FLASH_BANK2_START : COMPANION_U5_OTA_FLASH_END;
        const uint32_t chunk = remaining < bank_end - address ? remaining : bank_end - address;

        erase.TypeErase = FLASH_TYPEERASE_PAGES;
        erase.Banks = address < COTA_FLASH_BANK2_START ? FLASH_BANK_1 : FLASH_BANK_2;
        erase.Page = (address - bank_start) / COMPANION_U5_OTA_FLASH_PAGE_BYTES;
        erase.NbPages = chunk / COMPANION_U5_OTA_FLASH_PAGE_BYTES;
        if (!native_effect_allowed(context) || HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK ||
            page_error != UINT32_MAX || !companion_u5_flash_invalidate_icache() ||
            !native_effect_allowed(context)) {
            goto out;
        }
        address += chunk;
        remaining -= chunk;
    }
    success = true;

out:
    return HAL_FLASH_Lock() == HAL_OK && success;
}

static bool journal_erase_page(void *context, uint32_t offset) {
    return offset % COMPANION_U5_OTA_FLASH_PAGE_BYTES == 0U &&
           journal_range(offset, COMPANION_U5_OTA_FLASH_PAGE_BYTES) &&
           erase_pages(context, COMPANION_U5_COTA_INSTALL_JOURNAL_START + offset,
                       COMPANION_U5_OTA_FLASH_PAGE_BYTES);
}

static bool image_erase(void *context, uint32_t address, uint32_t bytes) {
    return address >= COMPANION_U5_OTA_SECONDARY_START &&
           address <= COMPANION_U5_OTA_SECONDARY_START + COMPANION_U5_OTA_SECONDARY_BYTES &&
           bytes == COMPANION_U5_OTA_FLASH_PAGE_BYTES &&
           secondary_range(address - COMPANION_U5_OTA_SECONDARY_START, bytes) &&
           erase_pages(context, address, bytes);
}

static bool program(void *context, uint32_t address, const uint8_t *bytes, size_t length) {
    _Alignas(16) uint8_t quadword[COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];
    size_t offset = 0U;
    bool success = false;

    if (bytes == NULL || length == 0U || address % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U ||
        !flash_range(address, length) || !native_effect_allowed(context) ||
        HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    while (offset < length) {
        const size_t count =
            length - offset < sizeof(quadword) ? length - offset : sizeof(quadword);
        memset(quadword, UINT8_MAX, sizeof(quadword));
        memcpy(quadword, bytes + offset, count);
        if (!flash_range(address + offset, sizeof(quadword)) || !native_effect_allowed(context) ||
            HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, address + offset,
                              (uint32_t)(uintptr_t)quadword) != HAL_OK ||
            !companion_u5_flash_invalidate_icache() ||
            memcmp((const void *)(uintptr_t)(address + offset), quadword, sizeof(quadword)) != 0 ||
            !native_effect_allowed(context)) {
            goto out;
        }
        offset += count;
    }
    success = true;

out:
    memset(quadword, 0, sizeof(quadword));
    return HAL_FLASH_Lock() == HAL_OK && success;
}

static bool journal_program(void *context, uint32_t offset, const uint8_t *bytes, size_t length) {
    return bytes != NULL && offset % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES == 0U &&
           length % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES == 0U && journal_range(offset, length) &&
           program(context, COMPANION_U5_COTA_INSTALL_JOURNAL_START + offset, bytes, length);
}

static bool image_program(void *context, uint32_t address, const uint8_t *bytes, size_t length) {
    return bytes != NULL && address >= COMPANION_U5_OTA_SECONDARY_START &&
           address <= COMPANION_U5_OTA_SECONDARY_START + COMPANION_U5_OTA_SECONDARY_BYTES &&
           secondary_range(address - COMPANION_U5_OTA_SECONDARY_START, length) &&
           program(context, address, bytes, length);
}

static bool staging_read(void *context, uint32_t address, uint8_t *bytes, size_t length) {
    (void)context;
    return bytes != NULL && address >= COMPANION_U5_OTA_SECONDARY_START &&
           address <= COMPANION_U5_OTA_SECONDARY_START + COMPANION_U5_OTA_SECONDARY_BYTES &&
           secondary_range(address - COMPANION_U5_OTA_SECONDARY_START, length) &&
           image_read(NULL, address - COMPANION_U5_OTA_SECONDARY_START, bytes, length);
}

static bool validate_boot_image(void *context, const companion_u5_cota_image_identity_t *identity) {
    struct boot_loader_state boot_state;
    const struct flash_area *secondary = NULL;
    struct image_header header;
    uint8_t scratch[COTA_MCU_BOOT_VALIDATE_BUFFER_BYTES];
    const uint32_t trailer_bytes = boot_trailer_sz(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES);
    bool valid = false;

    (void)context;
    if (identity == NULL || identity->image_bytes == 0U || trailer_bytes == 0U ||
        trailer_bytes >= COMPANION_U5_OTA_SECONDARY_BYTES ||
        identity->image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES - trailer_bytes ||
        identity->security_counter == 0U) {
        return false;
    }
    boot_state_init(&boot_state);
    if (boot_open_all_flash_areas(&boot_state) != 0) {
        boot_state_clear(&boot_state);
        return false;
    }
    secondary = BOOT_IMG_AREA(&boot_state, BOOT_SLOT_SECONDARY);
    if (secondary != NULL && boot_read_sectors(&boot_state, NULL) == 0 &&
        boot_image_load_header(secondary, &header) == 0 &&
        (header.ih_load_addr == 0U || header.ih_load_addr == COMPANION_U5_OTA_PRIMARY_START) &&
        header.ih_hdr_size == COTA_MCU_BOOT_HEADER_BYTES &&
        companion_u5_cota_boot_counter_matches(&header, secondary, identity->security_counter,
                                               identity->image_bytes)) {
        const fih_ret result = bootutil_img_validate(&boot_state, &header, secondary, scratch,
                                                     sizeof(scratch), NULL, 0, NULL);
        valid = FIH_EQ(result, FIH_SUCCESS);
    }
    boot_close_all_flash_areas(&boot_state);
    boot_state_clear(&boot_state);
    return valid;
}

static bool arm_trial(void *context, const companion_u5_cota_image_identity_t *identity) {
    const uint32_t trailer_bytes = boot_trailer_sz(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES);

    (void)context;
    return identity != NULL && identity->image_bytes != 0U && trailer_bytes != 0U &&
           trailer_bytes < COMPANION_U5_OTA_SECONDARY_BYTES &&
           identity->image_bytes <= COMPANION_U5_OTA_SECONDARY_BYTES - trailer_bytes &&
           boot_set_pending(0) == 0 && boot_swap_type() == BOOT_SWAP_TYPE_TEST;
}

static companion_u5_cota_trial_boot_state_t
trial_boot_state(void *context, const companion_u5_cota_image_identity_t *identity) {
    uint8_t image_sha256[COMPANION_U5_COTA_HASH_BYTES];
    companion_u5_ota_image_state_t confirmation_state;
    uint32_t image_bytes;
    uint32_t security_counter;
    const int swap_type = boot_swap_type();

    (void)context;
    if (identity == NULL ||
        !companion_u5_cota_admission_target_read_running_image_identity(
            &image_bytes, image_sha256, &security_counter, &confirmation_state)) {
        return COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
    }
    if (image_bytes == identity->image_bytes && security_counter == identity->security_counter &&
        memcmp(image_sha256, identity->image_sha256, sizeof(image_sha256)) == 0) {
        return confirmation_state == COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE
                   ? COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING
                   : COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
    }
    if (confirmation_state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED &&
        swap_type == BOOT_SWAP_TYPE_TEST) {
        return COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET;
    }
    return confirmation_state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED
               ? COMPANION_U5_COTA_TRIAL_BOOT_ROLLED_BACK
               : COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
}

static bool stable_power(void *context) {
    companion_u5_cota_install_target_t *target = context;
    return target != NULL && target->initialized && target->config.stable_power != NULL &&
           target->config.stable_power(target->config.facts_context);
}

static bool safety_ok(void *context) {
    companion_u5_cota_install_target_t *target = context;
    return target != NULL && target->initialized && target->config.safety_ok != NULL &&
           target->config.safety_ok(target->config.facts_context);
}

static void request_reset(void *context) {
    (void)context;
    NVIC_SystemReset();
}

static bool trial_reset_ready(void *context) {
    companion_u5_ota_image_confirmation_t confirmation;
    companion_u5_ota_image_state_t state;
    return stable_power(context) && safety_ok(context) && boot_swap_type() == BOOT_SWAP_TYPE_TEST &&
           companion_u5_ota_image_confirmation_target_init(&confirmation) &&
           companion_u5_ota_image_confirmation_state(&confirmation, &state) &&
           state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
}

static bool confirmed_reset_ready(void *context) {
    companion_u5_ota_image_confirmation_t confirmation;
    companion_u5_ota_image_state_t state;
    return stable_power(context) && safety_ok(context) && boot_swap_type() == BOOT_SWAP_TYPE_NONE &&
           companion_u5_ota_image_confirmation_target_init(&confirmation) &&
           companion_u5_ota_image_confirmation_state(&confirmation, &state) &&
           state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
}

static uint32_t rollback_read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool old_metadata_unchanged(companion_u5_cota_install_target_t *target) {
    const companion_u5_cota_primary_measurement_t *measurement = &target->old_measurement;
    const uint32_t payload_end =
        measurement->header_view.header_size + measurement->header_view.image_size;
    uint8_t header[32], protected_tlv[4], regular_tlv[4], counter[8];
    return measurement->counter_offset >= 4U && image_read(target, 0U, header, sizeof(header)) &&
           image_read(target, payload_end, protected_tlv, sizeof(protected_tlv)) &&
           image_read(target, payload_end + measurement->header_view.protected_tlv_size,
                      regular_tlv, sizeof(regular_tlv)) &&
           image_read(target, measurement->counter_offset - 4U, counter, sizeof(counter)) &&
           memcmp(header, measurement->header, sizeof(header)) == 0 &&
           memcmp(protected_tlv, measurement->protected_tlv, sizeof(protected_tlv)) == 0 &&
           memcmp(regular_tlv, measurement->regular_tlv, sizeof(regular_tlv)) == 0 &&
           counter[0] == 0x50U && counter[1] == 0U && counter[2] == 4U && counter[3] == 0U &&
           rollback_read32(counter + 4U) == measurement->security_counter;
}
#endif

companion_u5_cota_image_error_t
companion_u5_cota_install_target_read_rollback_boot(void *context,
                                                    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                                    bool source_running, bool advance) {
#if COMPANION_U5_COTA_INSTALL_ENABLED != 1
    (void)context;
    (void)body;
    (void)source_running;
    (void)advance;
    return COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
#else
    companion_u5_cota_install_target_t *target = context;
    uint32_t image_bytes = 0U, counter = 0U;
    uint8_t digest[32];
    companion_u5_ota_image_confirmation_t confirmation;
    companion_u5_ota_image_state_t state;
    companion_u5_cota_snapshot_target_t *snapshot;
    companion_u5_cota_mcuboot_header_view_t header;
    const int expected_swap = source_running ? BOOT_SWAP_TYPE_NONE : BOOT_SWAP_TYPE_REVERT;
    if (target == NULL || !target->initialized || body == NULL ||
        (snapshot = target->config.snapshot) == NULL || !snapshot->initialized ||
        !companion_u5_ota_image_confirmation_target_init(&confirmation) ||
        !companion_u5_ota_image_confirmation_state(&confirmation, &state) ||
        state != (source_running ? COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED
                                 : COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE) ||
        boot_swap_type() != expected_swap ||
        !companion_u5_cota_primary_measurement_result(&snapshot->measurement, &image_bytes, digest,
                                                      &counter, &header) ||
        counter != rollback_read32(body + (source_running ? 240U : 256U)) ||
        memcmp(digest, body + (source_running ? 112U : 176U), sizeof(digest)) != 0) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE;
    }
    if (!stable_power(target)) {
        return COMPANION_U5_COTA_IMAGE_ERROR_POWER;
    }
    if (!safety_ok(target)) {
        return COMPANION_U5_COTA_IMAGE_ERROR_SAFETY;
    }
    if (source_running) {
        return (companion_u5_cota_image_error_t)0;
    }
    if (target->old_measurement.state == COMPANION_U5_COTA_MEASURE_IDLE) {
        if (!advance) {
            return COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
        }
        memcpy(target->rollback_body, body, sizeof(target->rollback_body));
        if (!companion_u5_cota_primary_measurement_begin(&target->old_measurement, image_read,
                                                         target)) {
            target->old_faulted = true;
        }
        return target->old_faulted ? COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE
                                   : COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
    }
    if (target->old_faulted ||
        memcmp(target->rollback_body, body, sizeof(target->rollback_body)) != 0) {
        return COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE;
    }
    if (!target->old_verified) {
        if (!advance) {
            return COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
        }
        if (!companion_u5_cota_primary_measurement_step(&target->old_measurement)) {
            target->old_faulted = true;
            return COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE;
        }
        if (target->old_measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
            return COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
        }
        const uint32_t trailer_bytes = boot_trailer_sz(COMPANION_U5_OTA_FLASH_PROGRAM_BYTES);
        /* Exact full signed-image hash is bound to the protected admitted,
         * previously
         * confirmed source. No new signature trust or request hash
         * may substitute for
         * it. Secondary is immutable in restricted rollback. */
        if (!companion_u5_cota_primary_measurement_result(&target->old_measurement, &image_bytes,
                                                          digest, &counter, &header) ||
            trailer_bytes == 0U || trailer_bytes >= COMPANION_U5_OTA_SECONDARY_BYTES ||
            image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES - trailer_bytes ||
            counter != rollback_read32(body + 240U) || counter != rollback_read32(body + 248U) ||
            memcmp(digest, body + 112U, sizeof(digest)) != 0) {
            target->old_faulted = true;
            return COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE;
        }
        target->old_verified = true;
    }
    return old_metadata_unchanged(target) ? (companion_u5_cota_image_error_t)0
                                          : COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE;
#endif
}

bool companion_u5_cota_install_target_init(companion_u5_cota_install_target_t *target,
                                           const companion_u5_cota_install_target_config_t *config,
                                           companion_u5_cota_install_owner_config_t *owner_config) {
#if COMPANION_U5_COTA_INSTALL_ENABLED != 1
    (void)target;
    (void)config;
    (void)owner_config;
    return false;
#else
    if (target == NULL || config == NULL || owner_config == NULL || config->stable_power == NULL ||
        config->safety_ok == NULL) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    target->config = *config;
    target->initialized = true;
    *owner_config = (companion_u5_cota_install_owner_config_t){
        .journal_storage = {.context = target,
                            .read = journal_read,
                            .erase_page = journal_erase_page,
                            .program = journal_program,
                            .read_image = image_read},
        .staging_backend = {.context = target,
                            .erase = image_erase,
                            .write = image_program,
                            .read = staging_read},
        .stable_power = stable_power,
        .safety_ok = safety_ok,
        .validate_boot_image = validate_boot_image,
        .arm_trial = arm_trial,
        .trial_boot_state = trial_boot_state,
        .request_reset = request_reset,
        .trial_reset_ready = trial_reset_ready,
        .confirmed_reset_ready = confirmed_reset_ready,
        .resume_admission = companion_u5_cota_snapshot_target_install_resume,
        .resume_trial_admission = companion_u5_cota_snapshot_target_trial_resume,
        .resume_context = config->snapshot,
        .context = target,
    };
    return true;
#endif
}
