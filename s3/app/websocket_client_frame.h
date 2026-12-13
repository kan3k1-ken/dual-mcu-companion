#ifndef COMPANION_S3_WEBSOCKET_CLIENT_FRAME_H
#define COMPANION_S3_WEBSOCKET_CLIENT_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_WEBSOCKET_CLIENT_MASK_BYTES 4U
#define COMPANION_S3_WEBSOCKET_CLIENT_MAX_PAYLOAD_BYTES 65535U
#define COMPANION_S3_WEBSOCKET_CLIENT_MAX_HEADER_BYTES 8U

#define COMPANION_S3_WEBSOCKET_OPCODE_CONTINUATION 0x00U
#define COMPANION_S3_WEBSOCKET_OPCODE_TEXT 0x01U
#define COMPANION_S3_WEBSOCKET_OPCODE_BINARY 0x02U
#define COMPANION_S3_WEBSOCKET_OPCODE_CLOSE 0x08U
#define COMPANION_S3_WEBSOCKET_OPCODE_PING 0x09U
#define COMPANION_S3_WEBSOCKET_OPCODE_PONG 0x0AU

size_t companion_s3_websocket_client_frame_size(size_t payload_bytes);

bool companion_s3_websocket_client_frame_encode(
    uint8_t opcode, bool fin, const uint8_t *payload, size_t payload_bytes,
    const uint8_t mask[COMPANION_S3_WEBSOCKET_CLIENT_MASK_BYTES], uint8_t *frame,
    size_t frame_capacity, size_t *frame_bytes);

#endif
