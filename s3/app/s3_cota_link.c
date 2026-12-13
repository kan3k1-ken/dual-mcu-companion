#include "s3_cota_link.h"

#include <string.h>

static uint32_t read32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8U) | ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static void write32(uint8_t *data, uint32_t value) {
    for (size_t i = 0U; i < 4U; ++i) {
        data[i] = (uint8_t)(value >> (8U * i));
    }
}

static bool nonzero(const uint8_t *data, size_t length) {
    uint8_t value = 0U;
    if (data == NULL) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        value |= data[i];
    }
    return value != 0U;
}

static uint32_t crc32(const uint8_t *data, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

static bool valid(const companion_s3_cota_frame_t *frame) {
    if (frame == NULL || frame->operation < COMPANION_S3_COTA_OP_HELLO ||
        frame->operation > COMPANION_S3_COTA_OP_PAIR_AUTH ||
        (frame->flags != 0U && frame->flags != 1U && frame->flags != 3U) || frame->sequence == 0U ||
        frame->payload_length > COMPANION_S3_COTA_PAYLOAD_BYTES ||
        (frame->payload_length != 0U && frame->payload == NULL)) {
        return false;
    }
    if (frame->operation == COMPANION_S3_COTA_OP_SESSION_PROBE) {
        return frame->transaction == 0U && nonzero(frame->session, sizeof(frame->session)) &&
               frame->flags != 3U && frame->payload_length == 4U &&
               memcmp(frame->payload, frame->flags == 0U ? "CPQ1" : "CPR1", 4U) == 0;
    }
    if (frame->operation == COMPANION_S3_COTA_OP_PAIR_AUTH) {
        const bool start = frame->payload_length == 42U && frame->sequence == 1U &&
                           (frame->flags == 0U ? memcmp(frame->payload, "CPA1", 4U) == 0
                                               : memcmp(frame->payload, "CPB1", 4U) == 0);
        const bool finish = frame->payload_length == 36U && frame->sequence == 2U &&
                            (frame->flags == 0U ? memcmp(frame->payload, "CPC1", 4U) == 0
                                                : memcmp(frame->payload, "CPD1", 4U) == 0);
        return frame->transaction == 0U && nonzero(frame->session, sizeof(frame->session)) &&
               frame->flags != 3U && (start || finish);
    }
    if (frame->operation != COMPANION_S3_COTA_OP_HELLO) {
        return nonzero(frame->session, sizeof(frame->session));
    }
    if (frame->transaction != 0U || nonzero(frame->session, sizeof(frame->session)) ||
        frame->flags == 3U || frame->payload_length != (frame->flags == 0U ? 17U : 33U) ||
        frame->payload[0] != (frame->flags == 0U ? 2U : 1U) ||
        !nonzero(frame->payload + 1U, COMPANION_S3_COTA_SESSION_BYTES)) {
        return false;
    }
    return frame->flags == 0U || nonzero(frame->payload + 17U, COMPANION_S3_COTA_SESSION_BYTES);
}

bool companion_s3_cota_decode(const uint8_t *wire, size_t length,
                              companion_s3_cota_frame_t *frame) {
    if (wire == NULL || frame == NULL || length < COMPANION_S3_COTA_HEADER_BYTES + 4U ||
        length > COMPANION_S3_COTA_FRAME_BYTES || wire[0] != 0xc3U || wire[1] != 0x3cU ||
        (wire[2] != 1U && wire[2] != 2U) || wire[3] != 6U) {
        return false;
    }
    const size_t payload_length = (size_t)wire[6] | ((size_t)wire[7] << 8U);
    const size_t body_length = COMPANION_S3_COTA_HEADER_BYTES + payload_length;
    const size_t trailer_length = wire[2] == 1U ? 4U : 20U;
    if (payload_length > COMPANION_S3_COTA_PAYLOAD_BYTES ||
        length != body_length + trailer_length ||
        read32(wire + body_length + trailer_length - 4U) !=
            crc32(wire, body_length + trailer_length - 4U)) {
        return false;
    }
    companion_s3_cota_frame_t decoded = {
        .operation = wire[4],
        .flags = wire[5],
        .transaction = read32(wire + 8U),
        .sequence = read32(wire + 28U),
        .payload_length = payload_length,
        .payload = wire + COMPANION_S3_COTA_HEADER_BYTES,
    };
    memcpy(decoded.session, wire + 12U, sizeof(decoded.session));
    if ((wire[2] == 1U && !valid(&decoded)) ||
        (wire[2] == 2U &&
         (decoded.operation <= COMPANION_S3_COTA_OP_HELLO ||
          decoded.operation >= COMPANION_S3_COTA_OP_PAIR_AUTH ||
          (decoded.flags != 0U && decoded.flags != 1U && decoded.flags != 3U) ||
          decoded.sequence == 0U || !nonzero(decoded.session, sizeof(decoded.session))))) {
        return false;
    }
    *frame = decoded;
    return true;
}

size_t companion_s3_cota_encode(const companion_s3_cota_frame_t *frame, uint8_t *wire,
                                size_t capacity) {
    if (!valid(frame) || wire == NULL ||
        capacity < COMPANION_S3_COTA_HEADER_BYTES + frame->payload_length + 4U) {
        return 0U;
    }
    wire[0] = 0xc3U;
    wire[1] = 0x3cU;
    wire[2] = 1U;
    wire[3] = 6U;
    wire[4] = frame->operation;
    wire[5] = frame->flags;
    wire[6] = (uint8_t)frame->payload_length;
    wire[7] = (uint8_t)(frame->payload_length >> 8U);
    write32(wire + 8U, frame->transaction);
    memcpy(wire + 12U, frame->session, sizeof(frame->session));
    write32(wire + 28U, frame->sequence);
    if (frame->payload_length != 0U) {
        memcpy(wire + COMPANION_S3_COTA_HEADER_BYTES, frame->payload, frame->payload_length);
    }
    const size_t prefix = COMPANION_S3_COTA_HEADER_BYTES + frame->payload_length;
    write32(wire + prefix, crc32(wire, prefix));
    return prefix + 4U;
}

bool companion_s3_cota_response_matches(const companion_s3_cota_frame_t *request,
                                        const companion_s3_cota_frame_t *response) {
    return valid(request) && valid(response) && request->flags == 0U &&
           (response->flags == 1U || response->flags == 3U) &&
           request->operation == response->operation &&
           request->transaction == response->transaction &&
           request->sequence == response->sequence &&
           memcmp(request->session, response->session, sizeof(request->session)) == 0 &&
           (request->operation != COMPANION_S3_COTA_OP_HELLO ||
            memcmp(request->payload + 1U, response->payload + 1U,
                   COMPANION_S3_COTA_SESSION_BYTES) == 0);
}

void companion_s3_cota_stream_reset(companion_s3_cota_stream_t *stream) {
    if (stream != NULL) {
        memset(stream, 0, sizeof(*stream));
    }
}

static void restart(companion_s3_cota_stream_t *stream, uint8_t byte) {
    stream->used = byte == 0xc3U ? 1U : 0U;
    stream->bytes[0] = byte;
    stream->expected = 0U;
    stream->ready = false;
}

size_t companion_s3_cota_stream_feed(companion_s3_cota_stream_t *stream, const uint8_t *bytes,
                                     size_t length) {
    size_t consumed = 0U;
    if (stream == NULL || bytes == NULL) {
        return 0U;
    }
    while (consumed < length && !stream->ready) {
        const uint8_t byte = bytes[consumed++];
        if (stream->used == 0U || (stream->used == 1U && byte != 0x3cU) ||
            (stream->used == 2U && byte != 1U) || (stream->used == 3U && byte != 6U)) {
            restart(stream, byte);
            continue;
        }
        if (stream->used >= sizeof(stream->bytes)) {
            restart(stream, byte);
            continue;
        }
        stream->bytes[stream->used++] = byte;
        if (stream->used == 8U) {
            const size_t payload_length =
                (size_t)stream->bytes[6] | ((size_t)stream->bytes[7] << 8U);
            if (payload_length > COMPANION_S3_COTA_PAYLOAD_BYTES) {
                restart(stream, byte);
                continue;
            }
            stream->expected = COMPANION_S3_COTA_HEADER_BYTES + payload_length + 4U;
        }
        if (stream->expected != 0U && stream->used == stream->expected) {
            companion_s3_cota_frame_t frame;
            stream->ready = companion_s3_cota_decode(stream->bytes, stream->used, &frame);
            if (!stream->ready) {
                restart(stream, byte);
            }
        }
    }
    return consumed;
}

bool companion_s3_cota_stream_peek(const companion_s3_cota_stream_t *stream,
                                   companion_s3_cota_frame_t *frame) {
    return stream != NULL && stream->ready &&
           companion_s3_cota_decode(stream->bytes, stream->used, frame);
}
