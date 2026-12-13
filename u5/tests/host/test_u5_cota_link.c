#include "u5_cota_link.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t vectors[4][U5_COTA_FRAME_BYTES];
static size_t lengths[4];

static void load_vector(unsigned index, const char *hex) {
    lengths[index] = strlen(hex) / 2U;
    assert(strlen(hex) % 2U == 0U && lengths[index] <= U5_COTA_FRAME_BYTES);
    for (size_t i = 0; i < lengths[index]; ++i) {
        unsigned byte = 0;
        assert(sscanf(hex + i * 2U, "%2x", &byte) == 1);
        vectors[index][i] = (uint8_t)byte;
    }
}

static void reseal(uint8_t *wire, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < length - 4U; ++i) {
        crc ^= wire[i];
        for (unsigned j = 0; j < 8; ++j) {
            crc = (crc & 1U) ? (crc >> 1U) ^ UINT32_C(0xedb88320) : crc >> 1U;
        }
    }
    crc = ~crc;
    for (unsigned j = 0; j < 4; ++j) {
        wire[length - 4U + j] = (uint8_t)(crc >> (8U * j));
    }
}

static void expect_rejected(const uint8_t *wire, size_t length) {
    u5_cota_frame_t result;
    unsigned char original[sizeof(result)];
    memset(&result, 0x5a, sizeof(result));
    memcpy(original, &result, sizeof(result));
    assert(!u5_cota_decode(wire, length, &result));
    assert(memcmp(original, &result, sizeof(result)) == 0);
}

static void test_vectors_and_corruption(void) {
    for (unsigned v = 0; v < 4; ++v) {
        u5_cota_frame_t frame;
        uint8_t wire[U5_COTA_FRAME_BYTES + 1U];
        assert(u5_cota_decode(vectors[v], lengths[v], &frame));
        assert(u5_cota_encode(&frame, wire, sizeof(wire)) == lengths[v]);
        assert(memcmp(wire, vectors[v], lengths[v]) == 0);
        for (size_t n = 0; n < lengths[v]; ++n) {
            expect_rejected(wire, n);
        }
        expect_rejected(wire, lengths[v] + 1U);
        for (size_t i = 0; i < lengths[v]; ++i) {
            for (unsigned bit = 0; bit < 8; ++bit) {
                wire[i] ^= (uint8_t)(1U << bit);
                expect_rejected(wire, lengths[v]);
                wire[i] ^= (uint8_t)(1U << bit);
            }
        }
        memset(wire, 0xa5, sizeof(wire));
        assert(u5_cota_encode(&frame, wire, lengths[v] - 1U) == 0U);
        for (size_t i = 0; i < sizeof(wire); ++i) {
            assert(wire[i] == 0xa5U);
        }
    }
    expect_rejected(NULL, 36U);
    assert(!u5_cota_decode(vectors[0], lengths[0], NULL));
    assert(u5_cota_encode(NULL, vectors[0], sizeof(vectors[0])) == 0U);
}

static void test_semantics(void) {
    uint8_t wire[U5_COTA_FRAME_BYTES];
    const unsigned offsets[] = {0, 1, 2, 3, 4, 5, 6, 7, 28};
    const uint8_t invalid[] = {0, 0, 2, 7, 18, 2, 1, 3, 0};
    for (unsigned i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
        memcpy(wire, vectors[2], lengths[2]);
        wire[offsets[i]] = invalid[i];
        reseal(wire, lengths[2]);
        expect_rejected(wire, lengths[2]);
    }
    memcpy(wire, vectors[2], lengths[2]);
    memset(wire + 12, 0, 16);
    reseal(wire, lengths[2]);
    expect_rejected(wire, lengths[2]);
    for (unsigned v = 0; v < 2; ++v) {
        const unsigned hello_offsets[] = {8, 12, 32};
        for (unsigned i = 0; i < 3; ++i) {
            memcpy(wire, vectors[v], lengths[v]);
            wire[hello_offsets[i]] ^= 3U;
            reseal(wire, lengths[v]);
            expect_rejected(wire, lengths[v]);
        }
        memcpy(wire, vectors[v], lengths[v]);
        memset(wire + 33, 0, 16);
        reseal(wire, lengths[v]);
        expect_rejected(wire, lengths[v]);
    }
    memcpy(wire, vectors[1], lengths[1]);
    memset(wire + 49, 0, 16);
    reseal(wire, lengths[1]);
    expect_rejected(wire, lengths[1]);

    u5_cota_frame_t request;
    u5_cota_frame_t response;
    assert(u5_cota_decode(vectors[0], lengths[0], &request));
    assert(u5_cota_decode(vectors[1], lengths[1], &response));
    assert(u5_cota_response_matches(&request, &response));
    memcpy(wire, vectors[1], lengths[1]);
    wire[33] ^= 1U;
    reseal(wire, lengths[1]);
    assert(u5_cota_decode(wire, lengths[1], &response));
    assert(!u5_cota_response_matches(&request, &response));
    request.payload = NULL;
    assert(u5_cota_encode(&request, wire, sizeof(wire)) == 0U);
}

static size_t make_frame(u5_cota_frame_t *frame, uint8_t *wire);

static void test_pair_auth_shapes(void) {
    static const uint8_t start_request_magic[] = {'C', 'P', 'A', '1'};
    static const uint8_t start_response_magic[] = {'C', 'P', 'B', '1'};
    static const uint8_t proof_request_magic[] = {'C', 'P', 'C', '1'};
    static const uint8_t proof_response_magic[] = {'C', 'P', 'D', '1'};
    uint8_t payload[42] = {0};
    uint8_t wire[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t frame = {.operation = U5_COTA_OP_PAIR_AUTH,
                             .transaction = 0U,
                             .session = {1U},
                             .sequence = 1U,
                             .payload_length = sizeof(payload),
                             .payload = payload};
    memcpy(payload, start_request_magic, sizeof(start_request_magic));
    payload[4] = 1U;
    payload[8] = 1U;
    payload[14] = 1U;
    payload[26] = 1U;
    size_t length = make_frame(&frame, wire);
    u5_cota_frame_t decoded;
    assert(u5_cota_decode(wire, length, &decoded));

    frame.flags = 1U;
    memcpy(payload, start_response_magic, sizeof(start_response_magic));
    length = make_frame(&frame, wire);
    assert(u5_cota_decode(wire, length, &decoded));

    frame.sequence = 2U;
    frame.flags = 0U;
    frame.payload_length = 36U;
    memset(payload, 0, sizeof(payload));
    memcpy(payload, proof_request_magic, sizeof(proof_request_magic));
    payload[4] = 1U;
    length = make_frame(&frame, wire);
    assert(u5_cota_decode(wire, length, &decoded));

    frame.flags = 1U;
    memcpy(payload, proof_response_magic, sizeof(proof_response_magic));
    length = make_frame(&frame, wire);
    assert(u5_cota_decode(wire, length, &decoded));

    frame.flags = 0U;
    frame.payload_length = 35U;
    assert(u5_cota_encode(&frame, wire, sizeof(wire)) == 0U);
    frame.payload_length = 36U;
    frame.sequence = 3U;
    assert(u5_cota_encode(&frame, wire, sizeof(wire)) == 0U);
    frame.sequence = 2U;
    frame.transaction = 1U;
    assert(u5_cota_encode(&frame, wire, sizeof(wire)) == 0U);
    frame.transaction = 0U;
    frame.flags = 3U;
    assert(u5_cota_encode(&frame, wire, sizeof(wire)) == 0U);
    frame.flags = 0U;
    payload[0] = 'X';
    assert(u5_cota_encode(&frame, wire, sizeof(wire)) == 0U);
    payload[0] = 'C';
    memset(payload + 4U, 0, 32U);
    assert(u5_cota_encode(&frame, wire, sizeof(wire)) == 0U);
}

static void test_stream(void) {
    for (unsigned v = 0; v < 4; ++v) {
        for (size_t split = 0; split <= lengths[v]; ++split) {
            u5_cota_stream_t stream;
            u5_cota_frame_t frame;
            u5_cota_stream_reset(&stream);
            assert(u5_cota_stream_feed(&stream, vectors[v], split) == split);
            assert(stream.ready == (split == lengths[v]));
            assert(u5_cota_stream_feed(&stream, vectors[v] + split, lengths[v] - split) ==
                   lengths[v] - split);
            assert(u5_cota_stream_peek(&stream, &frame));
            assert(memcmp(stream.bytes, vectors[v], lengths[v]) == 0);
            assert(u5_cota_stream_feed(&stream, vectors[0], lengths[0]) == 0U);
        }
    }
    uint8_t joined[U5_COTA_FRAME_BYTES * 2U];
    memcpy(joined, vectors[2], lengths[2]);
    memcpy(joined + lengths[2], vectors[0], lengths[0]);
    u5_cota_stream_t stream;
    u5_cota_stream_reset(&stream);
    assert(u5_cota_stream_feed(&stream, joined, lengths[2] + lengths[0]) == lengths[2]);
    u5_cota_stream_reset(&stream);
    assert(u5_cota_stream_feed(&stream, joined + lengths[2], lengths[0]) == lengths[0]);
    assert(stream.ready);
    u5_cota_stream_reset(&stream);
    const uint8_t noise[] = {0x55, 0xc3, 0xc3, 0x3c, 2, 0xc3, 0x3c, 1, 5};
    assert(u5_cota_stream_feed(&stream, noise, sizeof(noise)) == sizeof(noise));
    for (size_t i = 0; i < lengths[2]; ++i) {
        assert(u5_cota_stream_feed(&stream, vectors[2] + i, 1) == 1U);
    }
    assert(stream.ready);
    /* A valid nested OTA frame and legacy command sync in corrupt payload cannot dispatch. */
    memcpy(joined, vectors[2], lengths[2]);
    memcpy(joined + 40, vectors[0], lengths[0]);
    joined[100] = 0xc3;
    joined[101] = 0x3c;
    joined[102] = 1;
    joined[103] = 3;
    u5_cota_stream_reset(&stream);
    assert(u5_cota_stream_feed(&stream, joined, lengths[2]) == lengths[2]);
    assert(!stream.ready);
    assert(u5_cota_stream_feed(&stream, vectors[0], lengths[0]) == lengths[0]);
    assert(stream.ready);
    /* Oversized length is rejected before storage can overflow. */
    memcpy(joined, vectors[2], 8);
    joined[7] = 0xff;
    u5_cota_stream_reset(&stream);
    assert(u5_cota_stream_feed(&stream, joined, 8) == 8U);
    assert(stream.used == 0U && !stream.ready);
    assert(u5_cota_stream_feed(&stream, vectors[0], 10) == 10U);
    u5_cota_stream_reset(&stream);
    assert(!u5_cota_stream_peek(&stream, &(u5_cota_frame_t){0}));
    assert(u5_cota_stream_feed(NULL, vectors[0], 1) == 0U);
    assert(u5_cota_stream_feed(&stream, NULL, 1) == 0U);
}

static size_t make_frame(u5_cota_frame_t *frame, uint8_t *wire) {
    const size_t length = u5_cota_encode(frame, wire, U5_COTA_FRAME_BYTES);
    assert(length != 0U);
    return length;
}

static void test_request_window(void) {
    u5_cota_request_window_t window;
    u5_cota_frame_t request;
    assert(u5_cota_decode(vectors[2], lengths[2], &request));
    assert(!u5_cota_request_init(NULL, request.session));
    assert(!u5_cota_request_init(&window, NULL));
    assert(!u5_cota_request_init(&window, (uint8_t[16]){0}));
    assert(u5_cota_request_receive(&window, vectors[2], lengths[2]) == U5_COTA_REQUEST_REJECT);
    assert(u5_cota_request_init(&window, request.session));
    assert(u5_cota_request_init(&window, window.session));
    assert(memcmp(window.session, request.session, 16) == 0);
    assert(u5_cota_request_receive(&window, vectors[0], lengths[0]) == U5_COTA_REQUEST_REJECT);
    assert(u5_cota_request_receive(&window, vectors[2], lengths[2]) == U5_COTA_REQUEST_NEW);
    assert(u5_cota_request_receive(&window, vectors[2], lengths[2]) == U5_COTA_REQUEST_PENDING);
    uint8_t wire[U5_COTA_FRAME_BYTES];
    size_t length;
    u5_cota_frame_t changed = request;
    changed.transaction++;
    length = make_frame(&changed, wire);
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_REJECT);
    changed = request;
    changed.sequence++;
    length = make_frame(&changed, wire);
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_REJECT);
    changed = request;
    changed.session[0] ^= 1U;
    length = make_frame(&changed, wire);
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_REJECT);
    u5_cota_frame_t response = request;
    response.flags = 1;
    response.payload_length = 0;
    for (unsigned i = 0; i < 4; ++i) {
        changed = response;
        if (i == 0) {
            changed.operation++;
        }
        if (i == 1) {
            changed.sequence++;
        }
        if (i == 2) {
            changed.transaction++;
        }
        if (i == 3) {
            changed.session[0] ^= 1U;
        }
        length = make_frame(&changed, wire);
        assert(!u5_cota_request_finish(&window, wire, length));
    }
    length = make_frame(&response, wire);
    assert(u5_cota_request_finish(&window, wire, length));
    assert(u5_cota_request_finish(&window, wire, length));
    assert(u5_cota_request_receive(&window, vectors[2], lengths[2]) == U5_COTA_REQUEST_REPLAY);
    assert(window.response_length == length && memcmp(window.response, wire, length) == 0);
    response.flags = 3;
    length = make_frame(&response, wire);
    assert(!u5_cota_request_finish(&window, wire, length));
    request.sequence = 2;
    length = make_frame(&request, wire);
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_NEW);
    assert(u5_cota_request_receive(&window, vectors[2], lengths[2]) == U5_COTA_REQUEST_REJECT);
    response.sequence = 2;
    length = make_frame(&response, wire);
    assert(u5_cota_request_finish(&window, wire, length));
    /* Exercise the end of the sequence space without billions of requests. */
    window.sequence = UINT32_MAX - 1U;
    request.sequence = UINT32_MAX;
    length = make_frame(&request, wire);
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_NEW);
    response.sequence = UINT32_MAX;
    length = make_frame(&response, wire);
    assert(u5_cota_request_finish(&window, wire, length));
    assert(u5_cota_request_receive(&window, vectors[2], lengths[2]) == U5_COTA_REQUEST_REJECT);
    length = make_frame(&request, wire);
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_REPLAY);
    assert(u5_cota_request_init(&window, request.session));
    assert(u5_cota_request_receive(&window, wire, length) == U5_COTA_REQUEST_REJECT);
    assert(!u5_cota_request_finish(&window, wire, length));
}

static void test_outbound(void) {
    u5_cota_tx_window_t window;
    u5_cota_frame_t request;
    uint8_t wire[U5_COTA_FRAME_BYTES];
    assert(u5_cota_decode(vectors[2], lengths[2], &request));
    assert(!u5_cota_tx_init(NULL, request.session));
    assert(!u5_cota_tx_init(&window, NULL));
    assert(u5_cota_tx_next(&window, 0, NULL, NULL) == U5_COTA_TX_RECONCILE);
    assert(u5_cota_tx_init(&window, request.session));
    assert(u5_cota_tx_init(&window, window.session));
    assert(!u5_cota_tx_start(&window, vectors[0], lengths[0], 100));
    assert(!u5_cota_tx_start(&window, vectors[2], lengths[2], 0));
    assert(!u5_cota_tx_start(&window, vectors[2], lengths[2], UINT32_MAX));
    assert(u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    assert(!u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    u5_cota_frame_t response = request;
    response.flags = 1;
    response.payload_length = 0;
    size_t size = make_frame(&response, wire);
    assert(!u5_cota_tx_receive(&window, wire, size, 0));
    const uint8_t *out = NULL;
    size_t out_size = 0;
    assert(u5_cota_tx_next(&window, 0, NULL, &out_size) == U5_COTA_TX_WAIT);
    assert(window.attempts == 0);
    for (uint32_t attempt = 0; attempt < U5_COTA_TX_ATTEMPTS; ++attempt) {
        assert(u5_cota_tx_next(&window, attempt * 100, &out, &out_size) == U5_COTA_TX_SEND);
        assert(out_size == lengths[2] && memcmp(out, vectors[2], out_size) == 0);
        assert(u5_cota_tx_next(&window, attempt * 100 + 99, &out, &out_size) == U5_COTA_TX_WAIT);
        assert(window.attempts == attempt + 1);
    }
    assert(!u5_cota_tx_receive(&window, wire, size, 400));
    assert(u5_cota_tx_next(&window, 400, &out, &out_size) == U5_COTA_TX_RECONCILE);
    assert(!u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    assert(u5_cota_tx_init(&window, request.session));
    assert(u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    assert(u5_cota_tx_next(&window, 0, &out, &out_size) == U5_COTA_TX_SEND);
    for (unsigned field = 0; field < 6; ++field) {
        u5_cota_frame_t bad = response;
        if (field == 0) {
            ++bad.transaction;
        }
        if (field == 1) {
            ++bad.sequence;
        }
        if (field == 2) {
            ++bad.operation;
        }
        if (field == 3) {
            bad.session[0] ^= 1;
        }
        if (field == 4) {
            bad.flags = 0;
        }
        size = make_frame(&bad, wire);
        if (field == 5) {
            wire[35] ^= 1;
        }
        assert(!u5_cota_tx_receive(&window, wire, size, 1));
        assert(window.pending && window.attempts == 1);
    }
    /* A valid delayed reply before final expiry still completes the one request. */
    response.flags = 3;
    size = make_frame(&response, wire);
    assert(u5_cota_tx_receive(&window, wire, size, 150));
    assert(!u5_cota_tx_receive(&window, wire, size, 150));
    assert(u5_cota_tx_next(&window, 150, &out, &out_size) == U5_COTA_TX_IDLE);
    assert(!u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    request.sequence = 2;
    size = make_frame(&request, wire);
    assert(u5_cota_tx_start(&window, wire, size, 100));
    memset(wire, 0, sizeof(wire));
    assert(u5_cota_tx_next(&window, 150, &out, &out_size) == U5_COTA_TX_SEND);
    u5_cota_frame_t decoded;
    assert(u5_cota_decode(out, out_size, &decoded) && decoded.sequence == 2);
    response.sequence = 1;
    size = make_frame(&response, wire);
    assert(!u5_cota_tx_receive(&window, wire, size, 151));
    response.sequence = 2;
    size = make_frame(&response, wire);
    assert(u5_cota_tx_receive(&window, wire, size, 151));

    /* Natural millisecond wrap, explicit clock regression, and sequence exhaustion. */
    assert(u5_cota_tx_init(&window, request.session));
    assert(u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    assert(u5_cota_tx_next(&window, UINT32_MAX - 50, &out, &out_size) == U5_COTA_TX_SEND);
    assert(u5_cota_tx_next(&window, 48, &out, &out_size) == U5_COTA_TX_WAIT);
    assert(u5_cota_tx_next(&window, 49, &out, &out_size) == U5_COTA_TX_SEND);
    assert(u5_cota_tx_next(&window, 48, &out, &out_size) == U5_COTA_TX_RECONCILE);
    assert(u5_cota_tx_init(&window, request.session));
    window.sequence = UINT32_MAX - 1;
    request.sequence = UINT32_MAX;
    size = make_frame(&request, wire);
    assert(u5_cota_tx_start(&window, wire, size, 100));
    assert(u5_cota_tx_next(&window, 0, &out, &out_size) == U5_COTA_TX_SEND);
    response.sequence = UINT32_MAX;
    size = make_frame(&response, wire);
    assert(u5_cota_tx_receive(&window, wire, size, 99));
    assert(u5_cota_tx_next(&window, 99, &out, &out_size) == U5_COTA_TX_RECONCILE);
    assert(!u5_cota_tx_start(&window, vectors[2], lengths[2], 100));
    assert(!u5_cota_tx_init(&window, (uint8_t[16]){0}));
    assert(!u5_cota_tx_receive(&window, wire, size, 99));
}

int main(int argc, char **argv) {
    assert(argc == 5);
    for (unsigned i = 0; i < 4; ++i) {
        load_vector(i, argv[i + 1U]);
    }
    test_vectors_and_corruption();
    test_semantics();
    test_pair_auth_shapes();
    test_stream();
    test_request_window();
    test_outbound();
    printf("U5 COTA link: 5 groups passed (public vectors, corruption/semantics, "
           "stream/backpressure, replay, outbound retry).\n");
    printf("Host sizes: stream=%zu request_window=%zu tx_window=%zu "
           "(target sizes measured separately).\n",
           sizeof(u5_cota_stream_t), sizeof(u5_cota_request_window_t), sizeof(u5_cota_tx_window_t));
    return 0;
}
