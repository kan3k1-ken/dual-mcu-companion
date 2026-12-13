#include "u5_cota_link.h"
#include "u5_cota_pair_auth.h"

#include <string.h>

static uint32_t read32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8U) | ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static void write32(uint8_t *data, uint32_t value) {
    for (size_t i = 0U; i < 4U; ++i) {
        data[i] = (uint8_t)(value >> (i * 8U));
    }
}

static bool nonzero(const uint8_t *data) {
    for (size_t i = 0U; i < U5_COTA_SESSION_BYTES; ++i) {
        if (data[i] != 0U) {
            return true;
        }
    }
    return false;
}

static bool nonzero_bytes(const uint8_t *data, size_t length) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < length; ++i) {
        value |= data[i];
    }
    return value != 0U;
}

static bool valid(const u5_cota_frame_t *frame) {
    if (frame == NULL || frame->operation == 0U || frame->operation > U5_COTA_OP_PAIR_AUTH ||
        (frame->flags != 0U && frame->flags != 1U && frame->flags != 3U) || frame->sequence == 0U ||
        frame->payload_length > U5_COTA_PAYLOAD_BYTES ||
        (frame->payload_length != 0U && frame->payload == NULL)) {
        return false;
    }
    if (frame->operation == U5_COTA_OP_PAIR_AUTH) {
        static const uint8_t request_start[] = {'C', 'P', 'A', '1'};
        static const uint8_t response_start[] = {'C', 'P', 'B', '1'};
        static const uint8_t request_proof[] = {'C', 'P', 'C', '1'};
        static const uint8_t response_proof[] = {'C', 'P', 'D', '1'};
        const uint8_t *marker;
        size_t expected_length;
        size_t nonzero_offset;
        if (frame->transaction != 0U || (frame->flags != 0U && frame->flags != 1U) ||
            !nonzero(frame->session)) {
            return false;
        }
        if (frame->sequence == 1U) {
            marker = frame->flags == 0U ? request_start : response_start;
            expected_length = 42U;
            nonzero_offset = 4U;
        } else if (frame->sequence == 2U) {
            marker = frame->flags == 0U ? request_proof : response_proof;
            expected_length = 36U;
            nonzero_offset = 4U;
        } else {
            return false;
        }
        if (frame->payload_length != expected_length ||
            memcmp(frame->payload, marker, sizeof(request_start)) != 0) {
            return false;
        }
        if (frame->sequence == 1U) {
            if (!nonzero_bytes(frame->payload + 4U, 4U) ||
                !nonzero_bytes(frame->payload + 8U, 6U) ||
                !nonzero_bytes(frame->payload + 14U, 12U) ||
                !nonzero_bytes(frame->payload + 26U, 16U)) {
                return false;
            }
        } else if (!nonzero_bytes(frame->payload + nonzero_offset,
                                  expected_length - nonzero_offset)) {
            return false;
        }
        return true;
    }
    if (frame->operation == U5_COTA_OP_SESSION_PROBE) {
        const char *marker = frame->flags == 0U ? "CPQ1" : "CPR1";
        return frame->transaction == 0U && nonzero(frame->session) && frame->flags != 3U &&
               frame->payload_length == 4U && memcmp(frame->payload, marker, 4U) == 0;
    }
    if (frame->operation != 1U) {
        return nonzero(frame->session);
    }
    if (frame->transaction != 0U || nonzero(frame->session) || frame->flags == 3U ||
        frame->payload_length != (frame->flags == 0U ? 17U : 33U) ||
        frame->payload[0] != (frame->flags == 0U ? 2U : 1U) || !nonzero(frame->payload + 1U)) {
        return false;
    }
    return frame->flags == 0U || nonzero(frame->payload + 17U);
}

static bool decode_auth_frame(const uint8_t *wire, size_t length, const uint8_t key[32],
                              u5_cota_auth_direction_t direction,
                              const uint8_t session[U5_COTA_SESSION_BYTES],
                              u5_cota_frame_t *frame) {
    u5_cota_auth_frame_t auth;
    if (!u5_cota_auth_decode(wire, length, key, direction, session, &auth)) {
        return false;
    }
    u5_cota_frame_t decoded = {.operation = auth.operation,
                               .flags = auth.flags,
                               .transaction = auth.transaction,
                               .sequence = auth.sequence,
                               .payload_length = auth.payload_length,
                               .payload = auth.payload};
    memcpy(decoded.session, auth.session, sizeof(decoded.session));
    *frame = decoded;
    return true;
}

bool u5_cota_decode(const uint8_t *wire, size_t length, u5_cota_frame_t *frame) {
    if (wire == NULL || frame == NULL || length < U5_COTA_HEADER_BYTES + 4U ||
        length > U5_COTA_FRAME_BYTES || wire[0] != 0xc3U || wire[1] != 0x3cU || wire[2] != 1U ||
        wire[3] != 6U) {
        return false;
    }
    const size_t payload_length = (size_t)wire[6] | ((size_t)wire[7] << 8U);
    if (payload_length > U5_COTA_PAYLOAD_BYTES ||
        length != U5_COTA_HEADER_BYTES + payload_length + 4U ||
        read32(wire + length - 4U) != u5_cota_crc32(wire, length - 4U)) {
        return false;
    }
    u5_cota_frame_t decoded = {.operation = wire[4],
                               .flags = wire[5],
                               .transaction = read32(wire + 8U),
                               .sequence = read32(wire + 28U),
                               .payload_length = payload_length,
                               .payload = wire + U5_COTA_HEADER_BYTES};
    memcpy(decoded.session, wire + 12U, sizeof(decoded.session));
    if (!valid(&decoded)) {
        return false;
    }
    *frame = decoded;
    return true;
}

size_t u5_cota_encode(const u5_cota_frame_t *frame, uint8_t *wire, size_t capacity) {
    if (!valid(frame) || wire == NULL ||
        capacity < U5_COTA_HEADER_BYTES + frame->payload_length + 4U) {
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
        memcpy(wire + U5_COTA_HEADER_BYTES, frame->payload, frame->payload_length);
    }
    const size_t prefix = U5_COTA_HEADER_BYTES + frame->payload_length;
    write32(wire + prefix, u5_cota_crc32(wire, prefix));
    return prefix + 4U;
}

bool u5_cota_response_matches(const u5_cota_frame_t *request, const u5_cota_frame_t *response) {
    return valid(request) && valid(response) && request->flags == 0U &&
           (response->flags == 1U || response->flags == 3U) &&
           request->operation == response->operation &&
           request->transaction == response->transaction &&
           request->sequence == response->sequence &&
           memcmp(request->session, response->session, U5_COTA_SESSION_BYTES) == 0 &&
           (request->operation != 1U ||
            memcmp(request->payload + 1U, response->payload + 1U, U5_COTA_SESSION_BYTES) == 0);
}

void u5_cota_stream_reset(u5_cota_stream_t *stream) {
    if (stream != NULL) {
        memset(stream, 0, sizeof(*stream));
    }
}

static void restart(u5_cota_stream_t *stream, uint8_t byte) {
    stream->used = byte == 0xc3U ? 1U : 0U;
    stream->bytes[0] = byte;
    stream->expected = 0U;
}

size_t u5_cota_stream_feed(u5_cota_stream_t *stream, const uint8_t *bytes, size_t length) {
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
        stream->bytes[stream->used++] = byte;
        if (stream->used == 8U) {
            const size_t payload_length =
                (size_t)stream->bytes[6] | ((size_t)stream->bytes[7] << 8U);
            if (payload_length > U5_COTA_PAYLOAD_BYTES) {
                restart(stream, byte);
                continue;
            }
            stream->expected = U5_COTA_HEADER_BYTES + payload_length + 4U;
        }
        if (stream->expected != 0U && stream->used == stream->expected) {
            u5_cota_frame_t frame;
            stream->ready = u5_cota_decode(stream->bytes, stream->used, &frame);
            if (!stream->ready) {
                /* Never dispatch a nested frame from a corrupt outer payload. */
                restart(stream, byte);
            }
        }
    }
    return consumed;
}

bool u5_cota_stream_peek(const u5_cota_stream_t *stream, u5_cota_frame_t *frame) {
    return stream != NULL && stream->ready && u5_cota_decode(stream->bytes, stream->used, frame);
}

bool u5_cota_request_init(u5_cota_request_window_t *window, const uint8_t *session) {
    if (window == NULL) {
        return false;
    }
    if (session == NULL || !nonzero(session)) {
        memset(window, 0, sizeof(*window));
        return false;
    }
    uint8_t session_copy[U5_COTA_SESSION_BYTES];
    memcpy(session_copy, session, sizeof(session_copy));
    memset(window, 0, sizeof(*window));
    memcpy(window->session, session_copy, sizeof(window->session));
    window->initialized = true;
    return true;
}

bool u5_cota_request_init_auth(u5_cota_request_window_t *window, const uint8_t *session,
                               const uint8_t rx_key[32], const uint8_t tx_key[32]) {
    if (rx_key == NULL || tx_key == NULL || !nonzero_bytes(rx_key, 32U) ||
        !nonzero_bytes(tx_key, 32U) || !u5_cota_request_init(window, session)) {
        if (window != NULL) {
            memset(window, 0, sizeof(*window));
        }
        return false;
    }
    memcpy(window->rx_key, rx_key, sizeof(window->rx_key));
    memcpy(window->tx_key, tx_key, sizeof(window->tx_key));
    window->authenticated = true;
    return true;
}

u5_cota_request_result_t u5_cota_request_receive(u5_cota_request_window_t *window,
                                                 const uint8_t *wire, size_t length) {
    u5_cota_frame_t frame;
    if (window == NULL || !window->initialized ||
        !(window->authenticated ? decode_auth_frame(wire, length, window->rx_key,
                                                    U5_COTA_AUTH_S3_TO_U5, window->session, &frame)
                                : u5_cota_decode(wire, length, &frame)) ||
        frame.operation == 1U || frame.flags != 0U ||
        memcmp(frame.session, window->session, sizeof(window->session)) != 0) {
        return U5_COTA_REQUEST_REJECT;
    }
    if (frame.sequence == window->sequence) {
        if (length != window->request_length || memcmp(wire, window->request, length) != 0) {
            return U5_COTA_REQUEST_REJECT;
        }
        return window->response_length == 0U ? U5_COTA_REQUEST_PENDING : U5_COTA_REQUEST_REPLAY;
    }
    if (window->sequence == UINT32_MAX || frame.sequence != window->sequence + 1U ||
        (window->request_length != 0U && window->response_length == 0U)) {
        return U5_COTA_REQUEST_REJECT;
    }
    memmove(window->request, wire, length);
    window->request_length = length;
    window->response_length = 0U;
    window->sequence = frame.sequence;
    return U5_COTA_REQUEST_NEW;
}

bool u5_cota_request_finish(u5_cota_request_window_t *window, const uint8_t *wire, size_t length) {
    uint8_t encoded[U5_COTA_MAX_FRAME_BYTES];
    u5_cota_frame_t request;
    u5_cota_frame_t response;
    if (window == NULL || !window->initialized ||
        !(window->authenticated
              ? decode_auth_frame(window->request, window->request_length, window->rx_key,
                                  U5_COTA_AUTH_S3_TO_U5, window->session, &request)
              : u5_cota_decode(window->request, window->request_length, &request)) ||
        !(window->authenticated
              ? decode_auth_frame(wire, length, window->tx_key, U5_COTA_AUTH_U5_TO_S3,
                                  window->session, &response)
              : u5_cota_decode(wire, length, &response)) ||
        !u5_cota_response_matches(&request, &response)) {
        return false;
    }
    if (window->response_length != 0U) {
        return length == window->response_length && memcmp(window->response, wire, length) == 0;
    }
    size_t cached_length = length;
    const uint8_t *cached_wire = wire;
    if (window->authenticated) {
        u5_cota_auth_frame_t authenticated = {.operation = response.operation,
                                              .flags = response.flags,
                                              .transaction = response.transaction,
                                              .sequence = response.sequence,
                                              .payload = response.payload,
                                              .payload_length = response.payload_length};
        memcpy(authenticated.session, response.session, sizeof(authenticated.session));
        cached_length = u5_cota_auth_encode(&authenticated, window->tx_key, U5_COTA_AUTH_U5_TO_S3,
                                            encoded, sizeof(encoded));
        if (cached_length == 0U) {
            return false;
        }
        cached_wire = encoded;
    }
    memmove(window->response, cached_wire, cached_length);
    window->response_length = cached_length;
    return true;
}

bool u5_cota_tx_init(u5_cota_tx_window_t *window, const uint8_t *session) {
    if (window == NULL) {
        return false;
    }
    if (session == NULL || !nonzero(session)) {
        memset(window, 0, sizeof(*window));
        return false;
    }
    uint8_t session_copy[U5_COTA_SESSION_BYTES];
    memcpy(session_copy, session, sizeof(session_copy));
    memset(window, 0, sizeof(*window));
    memcpy(window->session, session_copy, sizeof(window->session));
    window->initialized = true;
    return true;
}

bool u5_cota_tx_init_auth(u5_cota_tx_window_t *window, const uint8_t *session,
                          const uint8_t rx_key[32], const uint8_t tx_key[32]) {
    if (rx_key == NULL || tx_key == NULL || !nonzero_bytes(rx_key, 32U) ||
        !nonzero_bytes(tx_key, 32U) || !u5_cota_tx_init(window, session)) {
        if (window != NULL) {
            memset(window, 0, sizeof(*window));
        }
        return false;
    }
    memcpy(window->rx_key, rx_key, sizeof(window->rx_key));
    memcpy(window->tx_key, tx_key, sizeof(window->tx_key));
    window->authenticated = true;
    return true;
}

bool u5_cota_tx_start(u5_cota_tx_window_t *window, const uint8_t *wire, size_t length,
                      uint32_t timeout_ms) {
    u5_cota_frame_t frame;
    if (window == NULL || !window->initialized || window->pending ||
        window->sequence == UINT32_MAX || timeout_ms == 0U || timeout_ms > INT32_MAX ||
        !(window->authenticated ? decode_auth_frame(wire, length, window->tx_key,
                                                    U5_COTA_AUTH_U5_TO_S3, window->session, &frame)
                                : u5_cota_decode(wire, length, &frame)) ||
        frame.flags != 0U || frame.operation == 1U || frame.sequence != window->sequence + 1U ||
        memcmp(frame.session, window->session, sizeof(window->session)) != 0) {
        return false;
    }
    memmove(window->request, wire, length);
    window->request_length = length;
    window->sequence = frame.sequence;
    window->timeout_ms = timeout_ms;
    window->attempts = 0U;
    window->pending = true;
    return true;
}

static bool tx_observe(u5_cota_tx_window_t *window, uint32_t now_ms) {
    if (!window->initialized) {
        return false;
    }
    if ((window->clock_started && now_ms - window->observed_ms > INT32_MAX) ||
        (window->pending && window->attempts == U5_COTA_TX_ATTEMPTS &&
         now_ms - window->sent_ms >= window->timeout_ms)) {
        window->initialized = false;
        return false;
    }
    window->observed_ms = now_ms;
    window->clock_started = true;
    return true;
}

u5_cota_tx_result_t u5_cota_tx_next(u5_cota_tx_window_t *window, uint32_t now_ms,
                                    const uint8_t **wire, size_t *length) {
    if (window == NULL || !tx_observe(window, now_ms)) {
        return U5_COTA_TX_RECONCILE;
    }
    if (!window->pending) {
        return window->sequence == UINT32_MAX ? U5_COTA_TX_RECONCILE : U5_COTA_TX_IDLE;
    }
    if ((window->attempts != 0U && now_ms - window->sent_ms < window->timeout_ms) || wire == NULL ||
        length == NULL) {
        return U5_COTA_TX_WAIT;
    }
    ++window->attempts;
    window->sent_ms = now_ms;
    *wire = window->request;
    *length = window->request_length;
    return U5_COTA_TX_SEND;
}

bool u5_cota_tx_receive(u5_cota_tx_window_t *window, const uint8_t *wire, size_t length,
                        uint32_t now_ms) {
    u5_cota_frame_t request;
    u5_cota_frame_t response;
    if (window == NULL || !tx_observe(window, now_ms) || !window->pending ||
        window->attempts == 0U ||
        !(window->authenticated
              ? decode_auth_frame(window->request, window->request_length, window->tx_key,
                                  U5_COTA_AUTH_U5_TO_S3, window->session, &request)
              : u5_cota_decode(window->request, window->request_length, &request)) ||
        !(window->authenticated
              ? decode_auth_frame(wire, length, window->rx_key, U5_COTA_AUTH_S3_TO_U5,
                                  window->session, &response)
              : u5_cota_decode(wire, length, &response)) ||
        !u5_cota_response_matches(&request, &response)) {
        return false;
    }
    window->pending = false;
    return true;
}
