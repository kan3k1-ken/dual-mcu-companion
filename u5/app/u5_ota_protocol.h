#ifndef U5_OTA_PROTOCOL_H
#define U5_OTA_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_OTA_MAGIC 0x554F5441UL
#define COMPANION_U5_OTA_MAX_IMAGE_BYTES (832UL * 1024UL)
#define COMPANION_U5_OTA_MAX_CHUNK_BYTES 512U

typedef struct {
    uint32_t magic;
    uint16_t format_version;
    uint16_t header_bytes;
    uint32_t board_id;
    uint32_t image_version;
    uint32_t image_bytes;
    uint32_t image_crc32;
} companion_u5_ota_manifest_t;

typedef struct {
    companion_u5_ota_manifest_t manifest;
    uint32_t rollback_floor;
    uint32_t received_bytes;
    uint32_t next_sequence;
    uint32_t image_crc32;
    bool active;
    bool complete;
} companion_u5_ota_receiver_t;

uint32_t companion_u5_ota_crc32(const uint8_t *data, size_t length);
bool companion_u5_ota_begin(companion_u5_ota_receiver_t *receiver,
                            const companion_u5_ota_manifest_t *manifest, uint32_t expected_board_id,
                            uint32_t rollback_floor);
bool companion_u5_ota_accept_chunk(companion_u5_ota_receiver_t *receiver, uint32_t sequence,
                                   uint32_t absolute_offset, const uint8_t *data, uint16_t length,
                                   uint32_t chunk_crc32);
bool companion_u5_ota_finish(companion_u5_ota_receiver_t *receiver, uint32_t image_crc32);

#endif
