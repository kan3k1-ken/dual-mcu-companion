#include "u5_cota_reader.h"
#include "u5_cota_pair_auth.h"

#include <string.h>

static bool nonzero(const uint8_t *data, size_t count) {
    uint8_t bits = 0U;
    for (size_t i = 0U; i < count; ++i) {
        bits |= data[i];
    }
    return bits != 0U;
}

static bool live(const u5_cota_reader_t *reader) {
    return reader != NULL && reader->tx != NULL && reader->tx->initialized &&
           reader->state != U5_COTA_READER_FAILED &&
           memcmp(reader->session, reader->tx->session, sizeof(reader->session)) == 0;
}

void u5_cota_reader_invalidate(u5_cota_reader_t *reader) {
    if (reader != NULL) {
        if (reader->tx != NULL) {
            (void)u5_cota_tx_init(reader->tx, NULL);
        }
        reader->state = U5_COTA_READER_FAILED;
        reader->response_length = 0U;
        memset(reader->response, 0, sizeof(reader->response));
    }
}

bool u5_cota_reader_init(u5_cota_reader_t *reader, u5_cota_tx_window_t *tx, uint32_t transaction,
                         const uint8_t hash[32], uint32_t bytes) {
    if (reader == NULL || tx == NULL || !tx->initialized || tx->pending || transaction == 0U ||
        hash == NULL || !nonzero(hash, 32U) || bytes <= 8192U ||
        bytes > COMPANION_U5_COTA_MAX_PACKAGE_BYTES) {
        return false;
    }
    memset(reader, 0, sizeof(*reader));
    reader->tx = tx;
    reader->transaction = transaction;
    reader->package_bytes = bytes;
    memcpy(reader->session, tx->session, sizeof(reader->session));
    memcpy(reader->package_hash, hash, sizeof(reader->package_hash));
    return true;
}

static void write_u32(uint8_t *out, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        out[i] = (uint8_t)(value >> (i * 8U));
    }
}

bool u5_cota_reader_start(u5_cota_reader_t *reader, uint32_t offset, size_t count,
                          uint32_t timeout_ms) {
    uint8_t payload[44], wire[96];
    if (!live(reader) || reader->state == U5_COTA_READER_WAIT ||
        reader->state == U5_COTA_READER_READY || reader->tx->pending ||
        offset >= reader->package_bytes || count == 0U || count > 512U ||
        count > reader->package_bytes - offset || timeout_ms == 0U || timeout_ms > INT32_MAX) {
        return false;
    }
    if (reader->tx->sequence == UINT32_MAX) {
        u5_cota_reader_invalidate(reader);
        return false;
    }
    memcpy(payload, reader->package_hash, 32U);
    write_u32(payload + 32U, reader->package_bytes);
    write_u32(payload + 36U, offset);
    payload[40] = (uint8_t)count;
    payload[41] = (uint8_t)(count >> 8U);
    payload[42] = 0U;
    payload[43] = 0U;
    u5_cota_frame_t frame = {.operation = 4U,
                             .transaction = reader->transaction,
                             .sequence = reader->tx->sequence + 1U,
                             .payload = payload,
                             .payload_length = sizeof(payload)};
    memcpy(frame.session, reader->session, sizeof(frame.session));
    size_t length;
    if (reader->tx->authenticated) {
        u5_cota_auth_frame_t authenticated = {.operation = frame.operation,
                                              .transaction = frame.transaction,
                                              .sequence = frame.sequence,
                                              .payload = frame.payload,
                                              .payload_length = frame.payload_length};
        memcpy(authenticated.session, frame.session, sizeof(authenticated.session));
        length = u5_cota_auth_encode(&authenticated, reader->tx->tx_key, U5_COTA_AUTH_U5_TO_S3,
                                     wire, sizeof(wire));
    } else {
        length = u5_cota_encode(&frame, wire, sizeof(wire));
    }
    if (length == 0U || !u5_cota_tx_start(reader->tx, wire, length, timeout_ms)) {
        u5_cota_reader_invalidate(reader);
        return false;
    }
    reader->state = U5_COTA_READER_WAIT;
    reader->count = count;
    reader->error = 0U;
    return true;
}

u5_cota_tx_result_t u5_cota_reader_next(u5_cota_reader_t *reader, uint32_t now_ms,
                                        const uint8_t **wire, size_t *length) {
    if (!live(reader)) {
        u5_cota_reader_invalidate(reader);
        return U5_COTA_TX_RECONCILE;
    }
    if (reader->state != U5_COTA_READER_WAIT) {
        return U5_COTA_TX_IDLE;
    }
    const u5_cota_tx_result_t result = u5_cota_tx_next(reader->tx, now_ms, wire, length);
    if (result == U5_COTA_TX_RECONCILE || result == U5_COTA_TX_IDLE) {
        u5_cota_reader_invalidate(reader);
        return U5_COTA_TX_RECONCILE;
    }
    return result;
}

bool u5_cota_reader_receive(u5_cota_reader_t *reader, const uint8_t *wire, size_t length,
                            uint32_t now_ms) {
    uint8_t flags;
    size_t payload_length;
    const uint8_t *payload;
    if (!live(reader) || wire == NULL) {
        u5_cota_reader_invalidate(reader);
        return false;
    }
    if (length == reader->response_length && length != 0U &&
        memcmp(wire, reader->response, length) == 0) {
        return true;
    }
    bool decoded;
    if (reader->tx->authenticated) {
        u5_cota_auth_frame_t response;
        decoded = u5_cota_auth_decode(wire, length, reader->tx->rx_key, U5_COTA_AUTH_S3_TO_U5,
                                      reader->session, &response);
        flags = decoded ? response.flags : 0U;
        payload_length = decoded ? response.payload_length : 0U;
        payload = decoded ? response.payload : NULL;
    } else {
        u5_cota_frame_t response;
        decoded = u5_cota_decode(wire, length, &response);
        flags = decoded ? response.flags : 0U;
        payload_length = decoded ? response.payload_length : 0U;
        payload = decoded ? response.payload : NULL;
    }
    if (reader->state != U5_COTA_READER_WAIT || !decoded ||
        !u5_cota_tx_receive(reader->tx, wire, length, now_ms) ||
        (flags == 1U && payload_length != reader->count) ||
        (flags == 3U &&
         (payload_length != 2U || payload[0] < 1U || payload[0] > 5U || payload[1] != 0U))) {
        u5_cota_reader_invalidate(reader);
        return false;
    }
    memcpy(reader->response, wire, length);
    reader->response_length = length;
    reader->state = flags == 1U ? U5_COTA_READER_READY : U5_COTA_READER_ERROR;
    reader->error = flags == 3U ? payload[0] : 0U;
    return true;
}

bool u5_cota_reader_take(u5_cota_reader_t *reader, uint8_t *out, size_t capacity) {
    if (!live(reader) || reader->state != U5_COTA_READER_READY || out == NULL ||
        capacity < reader->count) {
        return false;
    }
    memcpy(out, reader->response + U5_COTA_HEADER_BYTES, reader->count);
    reader->state = U5_COTA_READER_IDLE;
    return true;
}

static bool read_chunk(u5_cota_reader_adapter_t *adapter, uint32_t offset, uint8_t *out,
                       size_t count) {
    u5_cota_reader_t *reader = adapter->reader;
    if (!u5_cota_reader_start(reader, offset, count, adapter->timeout_ms)) {
        return false;
    }
    for (uint32_t i = 0U; i < adapter->max_pumps; ++i) {
        uint32_t now_ms;
        const uint8_t *wire = NULL;
        size_t length = 0U;
        if (!adapter->clock(adapter->context, &now_ms)) {
            break;
        }
        const u5_cota_tx_result_t next = u5_cota_reader_next(reader, now_ms, &wire, &length);
        if (next == U5_COTA_TX_RECONCILE ||
            (next == U5_COTA_TX_SEND && !adapter->send(adapter->context, wire, length)) ||
            !adapter->pump(adapter->context, reader)) {
            break;
        }
        if (reader->state == U5_COTA_READER_READY) {
            return u5_cota_reader_take(reader, out, count);
        }
        if (reader->state == U5_COTA_READER_ERROR || reader->state == U5_COTA_READER_FAILED) {
            return false;
        }
    }
    u5_cota_reader_invalidate(reader);
    return false;
}

bool u5_cota_reader_read(void *context, uint32_t offset, uint8_t *out, size_t bytes) {
    u5_cota_reader_adapter_t *adapter = context;
    if (adapter == NULL || adapter->active || !live(adapter->reader) || out == NULL ||
        adapter->clock == NULL || adapter->send == NULL || adapter->pump == NULL ||
        adapter->max_pumps == 0U || adapter->timeout_ms == 0U || adapter->timeout_ms > INT32_MAX ||
        bytes == 0U || offset >= adapter->reader->package_bytes ||
        bytes > adapter->reader->package_bytes - offset) {
        return false;
    }
    adapter->active = true;
    size_t done = 0U;
    while (done < bytes) {
        const size_t count = bytes - done > 512U ? 512U : bytes - done;
        if (!read_chunk(adapter, offset + (uint32_t)done, out + done, count)) {
            adapter->active = false;
            return false;
        }
        done += count;
    }
    adapter->active = false;
    return true;
}

companion_u5_cota_result_t u5_cota_reader_verify(u5_cota_reader_adapter_t *adapter,
                                                 const companion_u5_cota_policy_t *policy,
                                                 companion_u5_cota_workspace_t *workspace,
                                                 companion_u5_cota_manifest_t *manifest) {
    uint8_t hash[32];
    if (adapter == NULL || !live(adapter->reader) || policy == NULL || workspace == NULL ||
        manifest == NULL) {
        return COMPANION_U5_COTA_INVALID_INPUT;
    }
    if (!companion_u5_cota_hash_region(u5_cota_reader_read, adapter, adapter->reader->package_bytes,
                                       0U, adapter->reader->package_bytes, hash)) {
        return COMPANION_U5_COTA_READ_FAILED;
    }
    if (memcmp(hash, adapter->reader->package_hash, sizeof(hash)) != 0) {
        u5_cota_reader_invalidate(adapter->reader);
        return COMPANION_U5_COTA_IMAGE_REJECTED;
    }
    return companion_u5_cota_package_verify(
        u5_cota_reader_read, adapter, adapter->reader->package_bytes, policy, workspace, manifest);
}
