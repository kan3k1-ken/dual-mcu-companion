#include "u5_ota_transport.h"

#include <string.h>

static uint32_t crc32(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    size_t i;
    uint8_t bit;
    for (i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit)
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ 0xEDB88320UL : crc >> 1U;
    }
    return crc ^ 0xFFFFFFFFUL;
}

static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8U);
    p[2] = (uint8_t)(value >> 16U);
    p[3] = (uint8_t)(value >> 24U);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U) |
           ((uint32_t)p[3] << 24U);
}

static uint16_t get16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U));
}

void companion_u5_ota_transport_init(companion_u5_ota_transport_t *transport) {
    if (transport == NULL)
        return;
    memset(transport, 0, sizeof(*transport));
    transport->state = COMPANION_U5_OTA_TRANSPORT_IDLE;
    transport->baud_rate = COMPANION_U5_OTA_RATE_INITIAL;
}

bool companion_u5_ota_transport_begin_data(companion_u5_ota_transport_t *transport,
                                           uint32_t sequence, uint32_t offset,
                                           const uint8_t *payload, uint16_t length, uint32_t now_ms,
                                           uint32_t timeout_ms) {
    uint16_t total;
    if (transport == NULL || payload == NULL || length == 0U ||
        length > COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD ||
        transport->state == COMPANION_U5_OTA_TRANSPORT_WAIT_ACK ||
        transport->state == COMPANION_U5_OTA_TRANSPORT_FAILED || sequence == UINT32_MAX ||
        timeout_ms == 0U || timeout_ms > COMPANION_U5_OTA_TRANSPORT_MAX_TIMEOUT_MS)
        return false;
    total = (uint16_t)(16U + length);
    transport->pending_frame[0] = COMPANION_U5_OTA_TRANSPORT_SOF;
    transport->pending_frame[1] = COMPANION_U5_OTA_FRAME_DATA;
    put32(&transport->pending_frame[2], sequence);
    put32(&transport->pending_frame[6], offset);
    transport->pending_frame[10] = (uint8_t)length;
    transport->pending_frame[11] = (uint8_t)(length >> 8U);
    memcpy(&transport->pending_frame[12], payload, length);
    put32(&transport->pending_frame[12U + length],
          crc32(&transport->pending_frame[1], 11U + length));
    transport->pending_bytes = total;
    transport->sequence = sequence;
    transport->offset = offset;
    transport->deadline_ms = now_ms + timeout_ms;
    transport->timeout_ms = timeout_ms;
    transport->retries = 0U;
    transport->state = COMPANION_U5_OTA_TRANSPORT_WAIT_ACK;
    return true;
}

bool companion_u5_ota_transport_on_frame(companion_u5_ota_transport_t *transport,
                                         const uint8_t *frame, size_t frame_bytes,
                                         uint32_t now_ms) {
    companion_u5_ota_frame_type_t type;
    uint32_t sequence;
    if (transport == NULL || transport->state != COMPANION_U5_OTA_TRANSPORT_WAIT_ACK ||
        !companion_u5_ota_transport_decode_control(frame, frame_bytes, &type, &sequence))
        return false;
    if ((type != COMPANION_U5_OTA_FRAME_ACK && type != COMPANION_U5_OTA_FRAME_NACK) ||
        sequence != transport->sequence)
        return false;
    if (type == COMPANION_U5_OTA_FRAME_ACK) {
        transport->state = COMPANION_U5_OTA_TRANSPORT_COMPLETE;
        transport->deadline_ms = now_ms;
        return true;
    }
    if (transport->retries >= COMPANION_U5_OTA_TRANSPORT_MAX_RETRIES) {
        transport->state = COMPANION_U5_OTA_TRANSPORT_FAILED;
        return false;
    }
    transport->retries++;
    transport->deadline_ms = now_ms + transport->timeout_ms;
    return true;
}

bool companion_u5_ota_transport_poll_timeout(companion_u5_ota_transport_t *transport,
                                             uint32_t now_ms, uint32_t timeout_ms) {
    if (transport == NULL || timeout_ms == 0U || timeout_ms != transport->timeout_ms ||
        transport->state != COMPANION_U5_OTA_TRANSPORT_WAIT_ACK ||
        (int32_t)(now_ms - transport->deadline_ms) < 0)
        return false;
    if (transport->retries >= COMPANION_U5_OTA_TRANSPORT_MAX_RETRIES) {
        transport->state = COMPANION_U5_OTA_TRANSPORT_FAILED;
        return false;
    }
    transport->retries++;
    transport->deadline_ms = now_ms + timeout_ms;
    return true;
}

size_t companion_u5_ota_transport_pending_frame(const companion_u5_ota_transport_t *transport,
                                                const uint8_t **frame) {
    if (frame != NULL)
        *frame = transport != NULL ? transport->pending_frame : NULL;
    return transport != NULL ? transport->pending_bytes : 0U;
}

size_t
companion_u5_ota_transport_encode_control(uint8_t frame[COMPANION_U5_OTA_CONTROL_FRAME_BYTES],
                                          companion_u5_ota_frame_type_t type, uint32_t sequence) {
    if (frame == NULL ||
        (type != COMPANION_U5_OTA_FRAME_ACK && type != COMPANION_U5_OTA_FRAME_NACK &&
         type != COMPANION_U5_OTA_FRAME_RATE))
        return 0U;
    frame[0] = COMPANION_U5_OTA_TRANSPORT_SOF;
    frame[1] = (uint8_t)type;
    put32(&frame[2], sequence);
    put32(&frame[6], crc32(&frame[1], 5U));
    return COMPANION_U5_OTA_CONTROL_FRAME_BYTES;
}

bool companion_u5_ota_transport_decode_control(const uint8_t *frame, size_t frame_bytes,
                                               companion_u5_ota_frame_type_t *type,
                                               uint32_t *value) {
    companion_u5_ota_frame_type_t decoded_type;
    uint32_t decoded_value;
    if (frame == NULL || type == NULL || value == NULL ||
        frame_bytes != COMPANION_U5_OTA_CONTROL_FRAME_BYTES ||
        frame[0] != COMPANION_U5_OTA_TRANSPORT_SOF || get32(&frame[6]) != crc32(&frame[1], 5U))
        return false;
    decoded_type = (companion_u5_ota_frame_type_t)frame[1];
    decoded_value = get32(&frame[2]);
    if (decoded_type != COMPANION_U5_OTA_FRAME_ACK && decoded_type != COMPANION_U5_OTA_FRAME_NACK &&
        decoded_type != COMPANION_U5_OTA_FRAME_RATE)
        return false;
    if (decoded_type == COMPANION_U5_OTA_FRAME_RATE &&
        decoded_value != COMPANION_U5_OTA_RATE_INITIAL &&
        decoded_value != COMPANION_U5_OTA_RATE_NEGOTIATED)
        return false;
    *type = decoded_type;
    *value = decoded_value;
    return true;
}

bool companion_u5_ota_transport_decode_data(const uint8_t *frame, size_t frame_bytes,
                                            companion_u5_ota_data_frame_t *data_frame) {
    uint16_t payload_bytes;
    uint32_t expected_crc;
    if (frame == NULL || data_frame == NULL || frame_bytes < 16U ||
        frame[0] != COMPANION_U5_OTA_TRANSPORT_SOF || frame[1] != COMPANION_U5_OTA_FRAME_DATA)
        return false;
    payload_bytes = get16(&frame[10]);
    if (payload_bytes == 0U || payload_bytes > COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD ||
        frame_bytes != (size_t)payload_bytes + 16U)
        return false;
    expected_crc = get32(&frame[12U + payload_bytes]);
    if (expected_crc != crc32(&frame[1], 11U + payload_bytes))
        return false;
    *data_frame =
        (companion_u5_ota_data_frame_t){.sequence = get32(&frame[2]),
                                        .offset = get32(&frame[6]),
                                        .payload = &frame[12],
                                        .length = payload_bytes,
                                        .payload_crc32 = crc32(&frame[12], payload_bytes)};
    return true;
}

void companion_u5_ota_stream_decoder_reset(companion_u5_ota_stream_decoder_t *decoder) {
    if (decoder == NULL)
        return;
    decoder->frame_bytes = 0U;
    decoder->expected_bytes = 0U;
}

void companion_u5_ota_stream_decoder_init(companion_u5_ota_stream_decoder_t *decoder) {
    if (decoder == NULL)
        return;
    memset(decoder, 0, sizeof(*decoder));
}

bool companion_u5_ota_stream_decoder_feed(companion_u5_ota_stream_decoder_t *decoder, uint8_t byte,
                                          companion_u5_ota_data_frame_t *data_frame) {
    if (decoder == NULL || data_frame == NULL)
        return false;
    if (decoder->frame_bytes == 0U) {
        if (byte != COMPANION_U5_OTA_TRANSPORT_SOF)
            return false;
        decoder->frame[decoder->frame_bytes++] = byte;
        return false;
    }
    if (decoder->frame_bytes >= sizeof(decoder->frame)) {
        decoder->rejected_frames++;
        companion_u5_ota_stream_decoder_reset(decoder);
        return false;
    }
    decoder->frame[decoder->frame_bytes++] = byte;
    if (decoder->frame_bytes == 2U && byte != COMPANION_U5_OTA_FRAME_DATA) {
        decoder->rejected_frames++;
        companion_u5_ota_stream_decoder_reset(decoder);
        return false;
    }
    if (decoder->frame_bytes == 12U) {
        const uint16_t payload_bytes = get16(&decoder->frame[10]);
        if (payload_bytes == 0U || payload_bytes > COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD) {
            decoder->rejected_frames++;
            companion_u5_ota_stream_decoder_reset(decoder);
            return false;
        }
        decoder->expected_bytes = (uint16_t)(16U + payload_bytes);
    }
    if (decoder->expected_bytes != 0U && decoder->frame_bytes == decoder->expected_bytes) {
        const bool decoded = companion_u5_ota_transport_decode_data(
            decoder->frame, decoder->frame_bytes, data_frame);
        if (!decoded)
            decoder->rejected_frames++;
        companion_u5_ota_stream_decoder_reset(decoder);
        return decoded;
    }
    return false;
}
