#include "u5_w25q128_protocol.h"

#include <stddef.h>

bool companion_u5_w25q128_validate_jedec(const uint8_t jedec_id[3]) {
    return jedec_id != NULL && jedec_id[0] == COMPANION_U5_W25Q128_JEDEC_MANUFACTURER &&
           jedec_id[1] == COMPANION_U5_W25Q128_JEDEC_MEMORY_TYPE &&
           jedec_id[2] == COMPANION_U5_W25Q128_JEDEC_CAPACITY;
}

bool companion_u5_w25q128_range_valid(uint32_t address, size_t length) {
    return address < COMPANION_U5_W25Q128_CAPACITY_BYTES &&
           length <= (size_t)COMPANION_U5_W25Q128_CAPACITY_BYTES - address;
}

bool companion_u5_w25q128_page_chunk(uint32_t address, size_t length, size_t *chunk) {
    const size_t page_offset = (size_t)address % COMPANION_U5_W25Q128_PAGE_BYTES;
    const size_t available = COMPANION_U5_W25Q128_PAGE_BYTES - page_offset;
    if (chunk == NULL || length == 0U || !companion_u5_w25q128_range_valid(address, length))
        return false;
    *chunk = length < available ? length : available;
    return true;
}

bool companion_u5_w25q128_encode_address(companion_u5_w25q128_command_t command, uint32_t address,
                                         uint8_t header[4]) {
    if (header == NULL ||
        (command != COMPANION_U5_W25Q128_CMD_PAGE_PROGRAM &&
         command != COMPANION_U5_W25Q128_CMD_QUAD_PAGE_PROGRAM &&
         command != COMPANION_U5_W25Q128_CMD_READ_DATA &&
         command != COMPANION_U5_W25Q128_CMD_FAST_READ_QUAD_IO &&
         command != COMPANION_U5_W25Q128_CMD_SECTOR_ERASE &&
         command != COMPANION_U5_W25Q128_CMD_BLOCK_ERASE) ||
        !companion_u5_w25q128_range_valid(address, 1U))
        return false;
    header[0] = (uint8_t)command;
    header[1] = (uint8_t)(address >> 16U);
    header[2] = (uint8_t)(address >> 8U);
    header[3] = (uint8_t)address;
    return true;
}
