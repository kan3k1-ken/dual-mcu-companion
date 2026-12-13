#include "u5_game_protocol.h"

#include <stddef.h>

static bool companion_game_frame_type_is_valid(uint8_t type) {
    return (type >= (uint8_t)COMPANION_GAME_FRAME_INSTALL_BEGIN) &&
           (type <= (uint8_t)COMPANION_GAME_FRAME_SOUND_EVENT);
}

static void companion_game_frame_put_u32(uint8_t *bytes, size_t offset, uint32_t value) {
    bytes[offset] = (uint8_t)value;
    bytes[offset + 1U] = (uint8_t)(value >> 8U);
    bytes[offset + 2U] = (uint8_t)(value >> 16U);
    bytes[offset + 3U] = (uint8_t)(value >> 24U);
}

static uint32_t companion_game_frame_get_u32(const uint8_t *bytes, size_t offset) {
    return (uint32_t)bytes[offset] | ((uint32_t)bytes[offset + 1U] << 8U) |
           ((uint32_t)bytes[offset + 2U] << 16U) | ((uint32_t)bytes[offset + 3U] << 24U);
}

size_t companion_game_frame_encode(const companion_game_frame_t *frame, uint8_t *bytes,
                                   size_t bytes_capacity) {
    size_t index;

    if ((frame == NULL) || (bytes == NULL) || (bytes_capacity < COMPANION_GAME_FRAME_SIZE) ||
        !companion_game_frame_type_is_valid((uint8_t)frame->type) ||
        (frame->payload_length > COMPANION_GAME_FRAME_PAYLOAD_CAPACITY)) {
        return 0U;
    }
    for (index = 0U; index < COMPANION_GAME_FRAME_SIZE; ++index) {
        bytes[index] = 0U;
    }
    bytes[0] = COMPANION_GAME_FRAME_SYNC_0;
    bytes[1] = COMPANION_GAME_FRAME_SYNC_1;
    bytes[2] = COMPANION_GAME_PACKAGE_VERSION;
    bytes[3] = (uint8_t)frame->type;
    companion_game_frame_put_u32(bytes, 4U, frame->sequence);
    companion_game_frame_put_u32(bytes, 8U, frame->request_id);
    companion_game_frame_put_u32(bytes, 12U, frame->package_id);
    companion_game_frame_put_u32(bytes, 16U, frame->package_version);
    companion_game_frame_put_u32(bytes, 20U, frame->offset);
    bytes[24] = frame->payload_length;
    for (index = 0U; index < frame->payload_length; ++index) {
        bytes[25U + index] = frame->payload[index];
    }
    companion_game_frame_put_u32(
        bytes, COMPANION_GAME_FRAME_CRC_OFFSET,
        companion_game_crc32(&bytes[2], COMPANION_GAME_FRAME_CRC_OFFSET - 2U));
    return COMPANION_GAME_FRAME_SIZE;
}

companion_game_frame_status_t companion_game_frame_decode(const uint8_t *bytes, size_t bytes_length,
                                                          companion_game_frame_t *frame) {
    uint32_t expected_crc;
    uint32_t received_crc;
    size_t index;

    if ((bytes == NULL) || (frame == NULL)) {
        return COMPANION_GAME_FRAME_INVALID_ARGUMENT;
    }
    if (bytes_length != COMPANION_GAME_FRAME_SIZE) {
        return COMPANION_GAME_FRAME_INVALID_LENGTH;
    }
    if ((bytes[0] != COMPANION_GAME_FRAME_SYNC_0) || (bytes[1] != COMPANION_GAME_FRAME_SYNC_1)) {
        return COMPANION_GAME_FRAME_INVALID_SYNC;
    }
    if (bytes[2] != COMPANION_GAME_PACKAGE_VERSION) {
        return COMPANION_GAME_FRAME_INVALID_VERSION;
    }
    if (!companion_game_frame_type_is_valid(bytes[3])) {
        return COMPANION_GAME_FRAME_INVALID_TYPE;
    }
    if (bytes[24] > COMPANION_GAME_FRAME_PAYLOAD_CAPACITY) {
        return COMPANION_GAME_FRAME_INVALID_LENGTH;
    }
    expected_crc = companion_game_crc32(&bytes[2], COMPANION_GAME_FRAME_CRC_OFFSET - 2U);
    received_crc = companion_game_frame_get_u32(bytes, COMPANION_GAME_FRAME_CRC_OFFSET);
    if (expected_crc != received_crc) {
        return COMPANION_GAME_FRAME_INVALID_CRC;
    }
    *frame = (companion_game_frame_t){0};
    frame->type = (companion_game_frame_type_t)bytes[3];
    frame->sequence = companion_game_frame_get_u32(bytes, 4U);
    frame->request_id = companion_game_frame_get_u32(bytes, 8U);
    frame->package_id = companion_game_frame_get_u32(bytes, 12U);
    frame->package_version = companion_game_frame_get_u32(bytes, 16U);
    frame->offset = companion_game_frame_get_u32(bytes, 20U);
    frame->payload_length = bytes[24];
    for (index = 0U; index < frame->payload_length; ++index) {
        frame->payload[index] = bytes[25U + index];
    }
    return COMPANION_GAME_FRAME_OK;
}
