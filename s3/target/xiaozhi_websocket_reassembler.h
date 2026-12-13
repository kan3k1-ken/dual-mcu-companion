#ifndef COMPANION_S3_XIAOZHI_WEBSOCKET_REASSEMBLER_H
#define COMPANION_S3_XIAOZHI_WEBSOCKET_REASSEMBLER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COMPANION_S3_XIAOZHI_REASSEMBLED_MESSAGE_MAX_BYTES 1280U

enum {
    COMPANION_S3_WEBSOCKET_OPCODE_CONTINUATION = 0,
    COMPANION_S3_WEBSOCKET_OPCODE_TEXT = 1,
    COMPANION_S3_WEBSOCKET_OPCODE_BINARY = 2,
};

typedef enum {
    COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED = -1,
    COMPANION_S3_XIAOZHI_REASSEMBLY_IN_PROGRESS = 0,
    COMPANION_S3_XIAOZHI_REASSEMBLY_COMPLETE = 1,
} companion_s3_xiaozhi_reassembly_result_t;

typedef struct {
    uint8_t payload[COMPANION_S3_XIAOZHI_REASSEMBLED_MESSAGE_MAX_BYTES];
    size_t message_bytes;
    size_t frame_bytes;
    size_t frame_payload_bytes;
    int message_opcode;
    int frame_opcode;
    bool frame_fin;
    bool message_started;
} companion_s3_xiaozhi_websocket_reassembler_t;

static inline void companion_s3_xiaozhi_websocket_reassembler_init(
    companion_s3_xiaozhi_websocket_reassembler_t *reassembler) {
    if (reassembler != NULL) {
        *reassembler = (companion_s3_xiaozhi_websocket_reassembler_t){0};
    }
}

static inline companion_s3_xiaozhi_reassembly_result_t
companion_s3_xiaozhi_websocket_reassembler_append(
    companion_s3_xiaozhi_websocket_reassembler_t *reassembler, int opcode, bool fin,
    int payload_len, int payload_offset, const uint8_t *data, int data_len) {
    const bool starts_frame = payload_offset == 0;
    size_t next_message_bytes;

    if (reassembler == NULL || payload_len <= 0 || payload_offset < 0 || data_len <= 0 ||
        data == NULL || payload_offset > payload_len || data_len > payload_len - payload_offset) {
        return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
    }
    if (starts_frame) {
        if (reassembler->frame_bytes != 0U || reassembler->frame_payload_bytes != 0U) {
            return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
        }
        if (opcode == COMPANION_S3_WEBSOCKET_OPCODE_CONTINUATION) {
            if (!reassembler->message_started) {
                return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
            }
        } else if (opcode == COMPANION_S3_WEBSOCKET_OPCODE_TEXT ||
                   opcode == COMPANION_S3_WEBSOCKET_OPCODE_BINARY) {
            if (reassembler->message_started) {
                return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
            }
            reassembler->message_started = true;
            reassembler->message_opcode = opcode;
            reassembler->message_bytes = 0U;
        } else {
            return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
        }
        reassembler->frame_payload_bytes = (size_t)payload_len;
        reassembler->frame_opcode = opcode;
        reassembler->frame_fin = fin;
    } else if (reassembler->frame_payload_bytes != (size_t)payload_len ||
               reassembler->frame_bytes != (size_t)payload_offset ||
               reassembler->frame_opcode != opcode || reassembler->frame_fin != fin) {
        return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
    }

    next_message_bytes = reassembler->message_bytes + (size_t)data_len;
    if (next_message_bytes > COMPANION_S3_XIAOZHI_REASSEMBLED_MESSAGE_MAX_BYTES) {
        return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
    }
    (void)memcpy(&reassembler->payload[reassembler->message_bytes], data, (size_t)data_len);
    reassembler->message_bytes = next_message_bytes;
    reassembler->frame_bytes += (size_t)data_len;
    if (reassembler->frame_bytes < reassembler->frame_payload_bytes) {
        return COMPANION_S3_XIAOZHI_REASSEMBLY_IN_PROGRESS;
    }
    if (reassembler->frame_bytes != reassembler->frame_payload_bytes) {
        return COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED;
    }

    reassembler->frame_bytes = 0U;
    reassembler->frame_payload_bytes = 0U;
    reassembler->frame_opcode = 0;
    if (!reassembler->frame_fin) {
        reassembler->frame_fin = false;
        return COMPANION_S3_XIAOZHI_REASSEMBLY_IN_PROGRESS;
    }
    reassembler->frame_fin = false;
    reassembler->message_started = false;
    return COMPANION_S3_XIAOZHI_REASSEMBLY_COMPLETE;
}

#endif
