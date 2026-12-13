#ifndef COMPANION_U5_GAME_PROTOCOL_H
#define COMPANION_U5_GAME_PROTOCOL_H

#include "u5_game_package.h"

#include <stddef.h>
#include <stdint.h>

#define COMPANION_GAME_FRAME_SYNC_0 (0xC3U)
#define COMPANION_GAME_FRAME_SYNC_1 (0x3CU)
#define COMPANION_GAME_FRAME_PAYLOAD_CAPACITY (32U)
#define COMPANION_GAME_FRAME_SIZE (61U)
#define COMPANION_GAME_FRAME_CRC_OFFSET (57U)

typedef enum {
    COMPANION_GAME_FRAME_INSTALL_BEGIN = 1,
    COMPANION_GAME_FRAME_INSTALL_CHUNK,
    COMPANION_GAME_FRAME_INSTALL_COMMIT,
    COMPANION_GAME_FRAME_INSTALL_REJECT,
    COMPANION_GAME_FRAME_START,
    COMPANION_GAME_FRAME_PAUSE,
    COMPANION_GAME_FRAME_RESUME,
    COMPANION_GAME_FRAME_STOP,
    COMPANION_GAME_FRAME_STATUS,
    COMPANION_GAME_FRAME_INPUT,
    COMPANION_GAME_FRAME_SOUND_EVENT
} companion_game_frame_type_t;

typedef enum {
    COMPANION_GAME_FRAME_OK = 0,
    COMPANION_GAME_FRAME_INVALID_ARGUMENT,
    COMPANION_GAME_FRAME_INVALID_SYNC,
    COMPANION_GAME_FRAME_INVALID_VERSION,
    COMPANION_GAME_FRAME_INVALID_TYPE,
    COMPANION_GAME_FRAME_INVALID_LENGTH,
    COMPANION_GAME_FRAME_INVALID_CRC
} companion_game_frame_status_t;

typedef struct {
    companion_game_frame_type_t type;
    uint32_t sequence;
    uint32_t request_id;
    uint32_t package_id;
    uint32_t package_version;
    uint32_t offset;
    uint8_t payload[COMPANION_GAME_FRAME_PAYLOAD_CAPACITY];
    uint8_t payload_length;
} companion_game_frame_t;

/** Owner: S3/U5 game transport. Encodes one fixed-size, CRC-protected frame. */
size_t companion_game_frame_encode(const companion_game_frame_t *frame, uint8_t *bytes,
                                   size_t bytes_capacity);

/** Owner: S3/U5 game transport. Decodes one complete fixed-size frame. */
companion_game_frame_status_t companion_game_frame_decode(const uint8_t *bytes, size_t bytes_length,
                                                          companion_game_frame_t *frame);

#endif
