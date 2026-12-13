#ifndef COMPANION_U5_W25Q128_PROTOCOL_H
#define COMPANION_U5_W25Q128_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_W25Q128_CAPACITY_BYTES (16UL * 1024UL * 1024UL)
#define COMPANION_U5_W25Q128_PAGE_BYTES 256U
#define COMPANION_U5_W25Q128_SECTOR_BYTES 4096U
#define COMPANION_U5_W25Q128_BLOCK_BYTES 65536U
#define COMPANION_U5_W25Q128_JEDEC_MANUFACTURER 0xEFU
#define COMPANION_U5_W25Q128_JEDEC_MEMORY_TYPE 0x40U
#define COMPANION_U5_W25Q128_JEDEC_CAPACITY 0x18U

typedef enum {
    COMPANION_U5_W25Q128_CMD_WRITE_ENABLE = 0x06,
    COMPANION_U5_W25Q128_CMD_READ_STATUS1 = 0x05,
    COMPANION_U5_W25Q128_CMD_PAGE_PROGRAM = 0x02,
    COMPANION_U5_W25Q128_CMD_QUAD_PAGE_PROGRAM = 0x32,
    COMPANION_U5_W25Q128_CMD_READ_DATA = 0x03,
    COMPANION_U5_W25Q128_CMD_FAST_READ_QUAD_IO = 0xEB,
    COMPANION_U5_W25Q128_CMD_SECTOR_ERASE = 0x20,
    COMPANION_U5_W25Q128_CMD_BLOCK_ERASE = 0xD8,
    COMPANION_U5_W25Q128_CMD_READ_JEDEC_ID = 0x9F
} companion_u5_w25q128_command_t;

bool companion_u5_w25q128_validate_jedec(const uint8_t jedec_id[3]);
bool companion_u5_w25q128_range_valid(uint32_t address, size_t length);
bool companion_u5_w25q128_page_chunk(uint32_t address, size_t length, size_t *chunk);
bool companion_u5_w25q128_encode_address(companion_u5_w25q128_command_t command, uint32_t address,
                                         uint8_t header[4]);

#endif
