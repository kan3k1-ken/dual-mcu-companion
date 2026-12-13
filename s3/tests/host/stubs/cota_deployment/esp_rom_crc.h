#ifndef COTA_DEPLOYMENT_ROM_CRC_STUB_H
#define COTA_DEPLOYMENT_ROM_CRC_STUB_H
#include <stdint.h>
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *bytes, uint32_t length);
#endif
