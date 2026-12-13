#include "websocket_client_frame.h"

#include <string.h>

static bool opcode_is_valid(uint8_t opcode, bool fin, size_t payload_bytes) {
    switch (opcode) {
    case COMPANION_S3_WEBSOCKET_OPCODE_CONTINUATION:
    case COMPANION_S3_WEBSOCKET_OPCODE_TEXT:
    case COMPANION_S3_WEBSOCKET_OPCODE_BINARY:
        return true;
    case COMPANION_S3_WEBSOCKET_OPCODE_CLOSE:
    case COMPANION_S3_WEBSOCKET_OPCODE_PING:
    case COMPANION_S3_WEBSOCKET_OPCODE_PONG:
        return fin && payload_bytes <= 125U;
    default:
        return false;
    }
}

size_t companion_s3_websocket_client_frame_size(size_t payload_bytes) {
    size_t header_bytes;

    if (payload_bytes > COMPANION_S3_WEBSOCKET_CLIENT_MAX_PAYLOAD_BYTES) {
        return 0U;
    }
    header_bytes = payload_bytes < 126U ? 6U : COMPANION_S3_WEBSOCKET_CLIENT_MAX_HEADER_BYTES;
    return header_bytes + payload_bytes;
}

bool companion_s3_websocket_client_frame_encode(
    uint8_t opcode, bool fin, const uint8_t *payload, size_t payload_bytes,
    const uint8_t mask[COMPANION_S3_WEBSOCKET_CLIENT_MASK_BYTES], uint8_t *frame,
    size_t frame_capacity, size_t *frame_bytes) {
    size_t header_bytes;
    size_t required_bytes;

    if (frame_bytes == NULL) {
        return false;
    }
    *frame_bytes = 0U;
    required_bytes = companion_s3_websocket_client_frame_size(payload_bytes);
    if (required_bytes == 0U || !opcode_is_valid(opcode, fin, payload_bytes) || mask == NULL ||
        frame == NULL || (payload == NULL && payload_bytes != 0U) ||
        frame_capacity < required_bytes) {
        return false;
    }

    frame[0] = (uint8_t)((fin ? 0x80U : 0U) | opcode);
    if (payload_bytes < 126U) {
        frame[1] = (uint8_t)(0x80U | payload_bytes);
        header_bytes = 2U;
    } else {
        frame[1] = 0xFEU;
        frame[2] = (uint8_t)(payload_bytes >> 8U);
        frame[3] = (uint8_t)payload_bytes;
        header_bytes = 4U;
    }
    (void)memcpy(&frame[header_bytes], mask, COMPANION_S3_WEBSOCKET_CLIENT_MASK_BYTES);
    header_bytes += COMPANION_S3_WEBSOCKET_CLIENT_MASK_BYTES;
    for (size_t index = 0U; index < payload_bytes; ++index) {
        frame[header_bytes + index] =
            (uint8_t)(payload[index] ^ mask[index % COMPANION_S3_WEBSOCKET_CLIENT_MASK_BYTES]);
    }
    *frame_bytes = required_bytes;
    return true;
}
