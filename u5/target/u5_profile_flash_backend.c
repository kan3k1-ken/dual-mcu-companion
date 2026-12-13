#include "u5_profile_flash_backend.h"

#include "u5_ota_partitions.h"

#include "stm32u5xx_hal.h"

#include <stdint.h>
#include <string.h>

#define COMPANION_U5_PROFILE_FLASH_PAGE_BYTES (0x2000UL)
#define COMPANION_U5_PROFILE_FLASH_SLOT_COUNT (2U)
#define COMPANION_U5_PROFILE_FLASH_MAGIC (0x46505231UL)
#define COMPANION_U5_PROFILE_FLASH_HEADER_BYTES (16U)
#define COMPANION_U5_PROFILE_FLASH_PROGRAM_BYTES (16U)

typedef struct {
    uint32_t magic;
    uint32_t length;
    uint32_t generation;
    uint32_t header_crc;
} companion_u5_profile_flash_header_t;

static uintptr_t slot_address(uint8_t slot) {
    if (slot == 0U) {
        return COMPANION_U5_PROFILE_PERSISTENT_SLOT0_START;
    }
    if (slot == 1U) {
        return COMPANION_U5_PROFILE_PERSISTENT_SLOT1_START;
    }
    return 0U;
}

static uintptr_t legacy_slot_address(uint8_t slot) {
    if (slot == 0U) {
        return COMPANION_U5_PROFILE_LEGACY_SLOT0_START;
    }
    if (slot == 1U) {
        return COMPANION_U5_PROFILE_LEGACY_SLOT1_START;
    }
    return 0U;
}

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    size_t index;
    uint8_t bit;

    if (bytes == NULL) {
        return 0U;
    }
    for (index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) == 0U ? crc >> 1U : (crc >> 1U) ^ 0xEDB88320UL;
        }
    }
    return ~crc;
}

static bool wrapped_record(uintptr_t address, const uint8_t **payload, size_t *payload_length) {
    const companion_u5_profile_flash_header_t *header;

    if (address == 0U || payload == NULL || payload_length == NULL) {
        return false;
    }
    header = (const companion_u5_profile_flash_header_t *)address;
    if (header->magic != COMPANION_U5_PROFILE_FLASH_MAGIC || header->length == 0U ||
        header->length > COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES ||
        header->length >
            COMPANION_U5_PROFILE_FLASH_PAGE_BYTES - COMPANION_U5_PROFILE_FLASH_HEADER_BYTES) {
        return false;
    }
    if (crc32((const uint8_t *)header, 12U) != header->header_crc) {
        return false;
    }
    *payload_length = (size_t)header->length;
    *payload = (const uint8_t *)(address + COMPANION_U5_PROFILE_FLASH_HEADER_BYTES);
    return true;
}

static bool read_slot(void *context, uint8_t slot, uint8_t *bytes, size_t capacity,
                      size_t *length) {
    const uint8_t *persistent = NULL;
    const uint8_t *legacy = NULL;
    const uint8_t *selected;
    size_t persistent_length = 0U;
    size_t legacy_length = 0U;
    companion_u5_profile_journal_source_t source;
    uint32_t generation;

    (void)context;
    if (bytes == NULL || length == NULL || capacity == 0U ||
        capacity > COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES ||
        slot >= COMPANION_U5_PROFILE_FLASH_SLOT_COUNT) {
        return false;
    }
    (void)wrapped_record(slot_address(slot), &persistent, &persistent_length);
    (void)wrapped_record(legacy_slot_address(slot), &legacy, &legacy_length);
    if (persistent == NULL && legacy == NULL &&
        *(const uint32_t *)slot_address(slot) == UINT32_MAX &&
        *(const uint32_t *)legacy_slot_address(slot) == UINT32_MAX) {
        *length = 0U;
        return true;
    }
    if (!companion_u5_profile_journal_select_migration_source(
            persistent, persistent_length, legacy, legacy_length, &source, &generation)) {
        return false;
    }
    (void)generation;
    selected = source == COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT ? persistent : legacy;
    *length = source == COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT ? persistent_length
                                                                       : legacy_length;
    if (*length > capacity) {
        *length = 0U;
        return false;
    }
    (void)memcpy(bytes, selected, *length);
    return true;
}

static bool program_bytes(uintptr_t address, const uint8_t *bytes, size_t length) {
    _Alignas(COMPANION_U5_PROFILE_FLASH_PROGRAM_BYTES)
        uint8_t block[COMPANION_U5_PROFILE_FLASH_PROGRAM_BYTES];
    size_t offset = 0U;

    while (offset < length) {
        const size_t remaining = length - offset;
        const size_t block_length = remaining < sizeof(block) ? remaining : sizeof(block);
        (void)memset(block, 0xFF, sizeof(block));
        (void)memcpy(block, &bytes[offset], block_length);
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD, (uint32_t)(address + offset),
                              (uint32_t)(uintptr_t)block) != HAL_OK) {
            return false;
        }
        offset += block_length;
    }
    return true;
}

static bool write_slot(void *context, uint8_t slot, const uint8_t *bytes, size_t length) {
    companion_u5_profile_flash_header_t header;
    uint8_t encoded_header[COMPANION_U5_PROFILE_FLASH_HEADER_BYTES];
    uintptr_t address;
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = 0U;
    size_t verify_length = 0U;
    const uint8_t *verify = NULL;

    (void)context;
    if (bytes == NULL || length == 0U || length > COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES ||
        length > COMPANION_U5_PROFILE_FLASH_PAGE_BYTES - COMPANION_U5_PROFILE_FLASH_HEADER_BYTES) {
        return false;
    }
    address = slot_address(slot);
    if (address == 0U || address < 0x08100000UL ||
        (address != COMPANION_U5_PROFILE_PERSISTENT_SLOT0_START &&
         address != COMPANION_U5_PROFILE_PERSISTENT_SLOT1_START)) {
        return false;
    }
    header = (companion_u5_profile_flash_header_t){
        .magic = COMPANION_U5_PROFILE_FLASH_MAGIC,
        .length = (uint32_t)length,
        .generation = 0U,
        .header_crc = 0U,
    };
    header.header_crc = crc32((const uint8_t *)&header, 12U);
    (void)memcpy(encoded_header, &header, sizeof(encoded_header));
    erase.TypeErase = FLASH_TYPEERASE_PAGES;
    erase.Banks = FLASH_BANK_2;
    erase.Page = (uint32_t)((address - 0x08100000UL) / COMPANION_U5_PROFILE_FLASH_PAGE_BYTES);
    erase.NbPages = 1U;
    if (HAL_FLASH_Unlock() != HAL_OK || HAL_FLASHEx_Erase(&erase, &page_error) != HAL_OK ||
        !program_bytes(address, encoded_header, sizeof(encoded_header)) ||
        !program_bytes(address + sizeof(encoded_header), bytes, length) ||
        !wrapped_record(address, &verify, &verify_length) || verify_length != length ||
        memcmp(verify, bytes, length) != 0) {
        (void)HAL_FLASH_Lock();
        return false;
    }
    (void)HAL_FLASH_Lock();
    return true;
}

bool companion_u5_profile_flash_backend_init(companion_u5_profile_journal_t *journal) {
    const companion_u5_profile_journal_config_t config = {
        .context = NULL,
        .read_slot = read_slot,
        .write_slot = write_slot,
    };
    return companion_u5_profile_journal_init(journal, &config);
}
