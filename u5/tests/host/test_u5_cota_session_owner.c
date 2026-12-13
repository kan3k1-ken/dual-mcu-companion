#include "u5_cota_session_owner.h"
#include "u5_cota_pair_auth.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    companion_u5_s3_uart_adapter_t uart;
    u5_cota_session_owner_t owner;
    u5_cota_pair_record_t pair_record;
    uint8_t sent[548];
    size_t sent_size;
    unsigned entropy_calls, sends;
    bool fail_entropy, fail_send, fault_send, fail_pair_record;
} fixture_t;
static bool entropy(void *ctx, uint8_t *out, size_t n) {
    fixture_t *f = ctx;
    ++f->entropy_calls;
    memset(out, 0x39, n);
    return !f->fail_entropy;
}
static bool send_wire(void *ctx, const uint8_t *wire, size_t n) {
    fixture_t *f = ctx;
    ++f->sends;
    if (f->fail_send)
        return false;
    memcpy(f->sent, wire, n);
    f->sent_size = n;
    if (f->fault_send)
        companion_u5_s3_uart_adapter_irq_fault(&f->uart);
    return true;
}
static bool read_pair_record(void *ctx, u5_cota_pair_record_t *record) {
    fixture_t *f = ctx;
    if (f->fail_pair_record || record == NULL)
        return false;
    *record = f->pair_record;
    return true;
}
static void setup(fixture_t *f) {
    memset(f, 0, sizeof(*f));
    companion_u5_s3_uart_adapter_init(&f->uart);
    assert(u5_cota_session_owner_init(&f->owner, &f->uart, entropy, send_wire, f));
}
static size_t hello_wire(uint8_t *wire, uint8_t nonce) {
    uint8_t payload[17];
    payload[0] = 2;
    memset(payload + 1, nonce, 16);
    u5_cota_frame_t f = {.operation = 1, .sequence = 1, .payload = payload, .payload_length = 17};
    return u5_cota_encode(&f, wire, 548);
}
static bool deliver(fixture_t *f, const uint8_t *wire, size_t n) {
    assert(companion_u5_s3_uart_adapter_dma_push(&f->uart, wire, n) == n);
    for (unsigned i = 0; i < 4; ++i)
        if (!u5_cota_session_owner_poll(&f->owner, 10))
            return false;
    return true;
}
static void handshake(fixture_t *f) {
    uint8_t wire[548];
    size_t n = hello_wire(wire, 0x53);
    assert(deliver(f, wire, n));
    assert(f->owner.state == U5_COTA_OWNER_ACTIVE);
    assert(atomic_load(&f->owner.complete_frame_count) == 1U &&
           atomic_load(&f->owner.hello_accepted_count) == 1U);
}
static size_t request_wire(fixture_t *f, uint8_t *wire, uint32_t sequence) {
    uint8_t payload[3] = {1, 2, 3};
    u5_cota_frame_t frame = {.operation = 3,
                             .transaction = 7,
                             .sequence = sequence,
                             .payload = payload,
                             .payload_length = 3};
    memcpy(frame.session, f->owner.hello.session, 16);
    return u5_cota_encode(&frame, wire, 548);
}
static void test_hello_cache_and_recovery(void) {
    fixture_t f;
    setup(&f);
    handshake(&f);
    uint8_t wire[548], saved[548];
    size_t n = hello_wire(wire, 0x53), saved_size = f.sent_size;
    memcpy(saved, f.sent, saved_size);
    assert(deliver(&f, wire, n));
    assert(f.entropy_calls == 1 && f.sends == 2);
    assert(f.sent_size == saved_size && memcmp(f.sent, saved, saved_size) == 0);
    n = hello_wire(wire, 0x54);
    assert(!deliver(&f, wire, n));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY && !f.owner.outgoing.initialized);
    assert(!u5_cota_session_owner_rearm(&f.owner));
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(u5_cota_session_owner_rearm(&f.owner));
    n = hello_wire(wire, 0x53);
    assert(!deliver(&f, wire, n));
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(u5_cota_session_owner_rearm(&f.owner));
    n = hello_wire(wire, 0x55);
    assert(deliver(&f, wire, n));
    assert(f.entropy_calls == 2);
}
static void test_recovered_session_can_request_snapshot(void) {
    fixture_t f;
    uint8_t wire[548], hash[32] = {1U};
    setup(&f);
    handshake(&f);
    assert(u5_cota_session_owner_select_read(&f.owner, 7U, hash, 9000U));
    assert(u5_cota_session_owner_read_start(&f.owner, 0U, 16U, 100U));
    u5_cota_session_owner_invalidate(&f.owner);
    assert(!u5_cota_session_owner_snapshot_start(&f.owner, 8U, 100U));
    assert(!u5_cota_session_owner_rearm(&f.owner));
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(u5_cota_session_owner_rearm(&f.owner));
    const size_t n = hello_wire(wire, 0x54);
    assert(deliver(&f, wire, n));
    assert(f.owner.state == U5_COTA_OWNER_ACTIVE && f.owner.reader.tx == NULL);
    assert(u5_cota_session_owner_snapshot_start(&f.owner, 8U, 100U));
}
static void test_generation_and_callback_faults(void) {
    fixture_t f;
    uint8_t wire[548];
    for (unsigned mode = 0; mode < 4; ++mode) {
        setup(&f);
        if (mode == 0)
            f.fail_entropy = true;
        if (mode == 1)
            f.fail_send = true;
        if (mode == 2)
            f.fault_send = true;
        size_t n = hello_wire(wire, 0x53);
        if (mode == 3) {
            handshake(&f);
            companion_u5_s3_uart_adapter_irq_fault(&f.uart);
        }
        assert(!deliver(&f, wire, n));
        assert(f.owner.state == U5_COTA_OWNER_RECOVERY);
        assert(!f.owner.hello.established && !f.owner.outgoing.initialized);
    }
    setup(&f);
    handshake(&f);
    size_t n = request_wire(&f, wire, 1);
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, wire, n) == n);
    companion_u5_s3_uart_adapter_irq_fault(&f.uart);
    assert(!u5_cota_session_owner_poll(&f.owner, 10));
    assert(f.owner.incoming.request_length == 0);
}
static void test_request_dispatch_and_replay(void) {
    fixture_t f;
    setup(&f);
    handshake(&f);
    uint8_t wire[548], copy[548], changed[548], reply[548];
    size_t length = 0;
    size_t n = request_wire(&f, wire, 1);
    assert(deliver(&f, wire, n));
    unsigned sent = f.sends;
    assert(!u5_cota_session_owner_take(&f.owner, copy, 1, &length));
    assert(u5_cota_session_owner_take(&f.owner, copy, sizeof(copy), &length));
    assert(!u5_cota_session_owner_take(&f.owner, copy, sizeof(copy), &length));
    assert(deliver(&f, wire, n) && f.sends == sent);
    memcpy(changed, copy, length);
    changed[8] ^= 1;
    assert(!u5_cota_session_owner_respond(&f.owner, changed, length, 1, NULL, 0));
    assert(!u5_cota_session_owner_respond(&f.owner, copy, length, 0, NULL, 0));
    assert(u5_cota_session_owner_respond(&f.owner, copy, length, 3, (const uint8_t *)"no", 2));
    memcpy(reply, f.sent, f.sent_size);
    size_t rn = f.sent_size;
    assert(deliver(&f, wire, n));
    assert(f.sent_size == rn && memcmp(reply, f.sent, rn) == 0);
    assert(!u5_cota_session_owner_respond(&f.owner, copy, length, 1, NULL, 0));
    n = request_wire(&f, wire, 2);
    assert(deliver(&f, wire, n));
    assert(u5_cota_session_owner_take(&f.owner, copy, sizeof(copy), &length));
    f.fail_send = true;
    assert(!u5_cota_session_owner_respond(&f.owner, copy, length, 1, NULL, 0));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY);
}
static void test_duplex_reader_and_crc(void) {
    fixture_t f;
    setup(&f);
    handshake(&f);
    uint8_t wire[548], hash[32];
    memset(hash, 1, sizeof(hash));
    size_t n = request_wire(&f, wire, 1);
    assert(deliver(&f, wire, n));
    assert(u5_cota_reader_init(&f.owner.reader, &f.owner.outgoing, 7, hash, 9000));
    assert(u5_cota_reader_start(&f.owner.reader, 0, 512, 100));
    const uint8_t *out;
    size_t out_n;
    assert(u5_cota_reader_next(&f.owner.reader, 0, &out, &out_n) == U5_COTA_TX_SEND);
    u5_cota_frame_t frame;
    assert(u5_cota_decode(out, out_n, &frame));
    uint8_t data[512];
    memset(data, 0xa5, sizeof(data));
    frame.flags = 1;
    frame.payload = data;
    frame.payload_length = 512;
    n = u5_cota_encode(&frame, wire, sizeof(wire));
    assert(deliver(&f, wire, n));
    assert(f.owner.reader.state == U5_COTA_READER_READY);
    assert(f.owner.incoming.response_length == 0);
    uint8_t actual[512];
    assert(u5_cota_reader_take(&f.owner.reader, actual, sizeof(actual)));
    assert(memcmp(actual, data, sizeof(data)) == 0);
    u5_cota_reader_invalidate(&f.owner.reader);
    assert(!u5_cota_session_owner_poll(&f.owner, 11));
    setup(&f);
    handshake(&f);
    wire[n - 1] ^= 1;
    assert(!deliver(&f, wire, n));
    assert(!f.owner.outgoing.initialized);
}
static void test_startup_and_pending_rejection(void) {
    fixture_t f;
    setup(&f);
    uint8_t wire[548];
    memset(f.owner.hello.session, 1, 16);
    size_t n = request_wire(&f, wire, 1);
    assert(!deliver(&f, wire, n));
    setup(&f);
    handshake(&f);
    n = request_wire(&f, wire, 1);
    assert(deliver(&f, wire, n));
    n = request_wire(&f, wire, 2);
    assert(!deliver(&f, wire, n));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY);
    setup(&f);
    handshake(&f);
    n = request_wire(&f, wire, 2);
    assert(!deliver(&f, wire, n));
}
static void test_owner_read_dispatch(void) {
    fixture_t f;
    uint8_t hash[32] = {1}, other[32] = {2}, request[548], reply[548], data[512], actual[512];
    setup(&f);
    assert(!u5_cota_session_owner_select_read(&f.owner, 7, hash, 9000));
    handshake(&f);
    assert(!u5_cota_session_owner_read_start(&f.owner, 0, 512, 100));
    assert(u5_cota_session_owner_select_read(&f.owner, 7, hash, 9000));
    assert(!u5_cota_session_owner_select_read(&f.owner, 8, hash, 9000));
    assert(!u5_cota_session_owner_select_read(&f.owner, 7, other, 9000));
    assert(!u5_cota_session_owner_select_read(&f.owner, 7, hash, 9001));
    unsigned sends = f.sends;
    assert(u5_cota_session_owner_read_start(&f.owner, 8488, 512, 100));
    assert(f.sends == sends);
    assert(!u5_cota_session_owner_read_start(&f.owner, 0, 1, 100));
    assert(u5_cota_session_owner_poll(&f.owner, 10));
    size_t n = f.sent_size;
    memcpy(request, f.sent, n);
    assert(f.sends == sends + 1 && n == 80);
    assert(u5_cota_session_owner_select_read(&f.owner, 7, hash, 9000));
    assert(f.owner.outgoing.sequence == 1 && f.owner.outgoing.pending);
    assert(u5_cota_session_owner_poll(&f.owner, 109) && f.sends == sends + 1);
    assert(u5_cota_session_owner_poll(&f.owner, 110) && f.sends == sends + 2);
    assert(f.sent_size == n && memcmp(f.sent, request, n) == 0);
    u5_cota_frame_t frame;
    assert(u5_cota_decode(request, n, &frame));
    assert(frame.operation == 4 && frame.transaction == 7 && frame.sequence == 1);
    memset(data, 0xa3, sizeof(data));
    frame.flags = 1;
    frame.payload = data;
    frame.payload_length = sizeof(data);
    n = u5_cota_encode(&frame, reply, sizeof(reply));
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, reply, n) == n);
    for (unsigned i = 0; i < 3; ++i)
        assert(u5_cota_session_owner_poll(&f.owner, 111 + i));
    assert(f.owner.reader.state == U5_COTA_READER_READY);
    assert(!u5_cota_session_owner_read_start(&f.owner, 0, 1, 100));
    assert(!u5_cota_session_owner_read_take(&f.owner, actual, 511));
    assert(u5_cota_session_owner_read_take(&f.owner, actual, sizeof(actual)));
    assert(memcmp(data, actual, sizeof(data)) == 0);
    assert(!u5_cota_session_owner_read_take(&f.owner, actual, sizeof(actual)));
    assert(u5_cota_session_owner_read_start(&f.owner, 0, 1, 100));
    assert(u5_cota_session_owner_poll(&f.owner, 114));
    assert(f.owner.outgoing.sequence == 2);
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, reply, n) == n);
    for (unsigned i = 0; i < 3; ++i)
        assert(u5_cota_session_owner_poll(&f.owner, 115 + i));
    assert(f.owner.reader.state == U5_COTA_READER_WAIT);
}
static void test_owner_read_timeout_and_duplex(void) {
    fixture_t f;
    uint8_t hash[32] = {1}, wire[548], request[548];
    for (unsigned mode = 0; mode < 3; ++mode) {
        setup(&f);
        handshake(&f);
        assert(u5_cota_session_owner_select_read(&f.owner, 7, hash, 9000));
        assert(u5_cota_session_owner_read_start(&f.owner, 0, 512, 100));
        f.fail_send = mode == 1;
        f.fault_send = mode == 2;
        if (mode == 0) {
            assert(u5_cota_session_owner_poll(&f.owner, 10));
            size_t n = request_wire(&f, wire, 1), copied = 0;
            assert(deliver(&f, wire, n));
            assert(u5_cota_session_owner_take(&f.owner, request, sizeof(request), &copied));
            assert(u5_cota_session_owner_respond(&f.owner, request, copied, 3,
                                                 (const uint8_t *)"no", 2));
            assert(f.owner.reader.state == U5_COTA_READER_WAIT);
            for (uint32_t now = 110; now <= 310; now += 100)
                assert(u5_cota_session_owner_poll(&f.owner, now));
            assert(!u5_cota_session_owner_poll(&f.owner, 410));
        } else {
            assert(!u5_cota_session_owner_poll(&f.owner, 10));
        }
        assert(f.owner.state == U5_COTA_OWNER_RECOVERY);
        assert(!f.owner.outgoing.initialized && f.owner.reader.state == U5_COTA_READER_FAILED);
        assert(!u5_cota_session_owner_select_read(&f.owner, 7, hash, 9000));
    }
}
static void test_snapshot_success_error_and_timeout(uint32_t transaction) {
    fixture_t f;
    uint8_t wire[548], request[548], payload[288], actual[288], reason = 0U;
    u5_cota_frame_t frame;
    u5_cota_snapshot_provenance_t provenance = {0};
    size_t n = 0U, copied = 0U;
    unsigned sends;

    setup(&f);
    handshake(&f);
    memset(payload, 0x5a, sizeof(payload));
    sends = f.sends;
    assert(u5_cota_session_owner_snapshot_start(&f.owner, transaction, 100U));
    assert(!u5_cota_session_owner_snapshot_start(&f.owner, transaction, 100U));
    assert(u5_cota_session_owner_poll(&f.owner, 10U));
    assert(f.sends == sends + 1U);
    n = f.sent_size;
    memcpy(request, f.sent, n);
    assert(u5_cota_decode(request, n, &frame));
    assert(frame.operation == 2U && frame.transaction == transaction && frame.payload_length == 0U);
    frame.flags = 1U;
    frame.payload = payload;
    frame.payload_length = sizeof(payload);
    n = u5_cota_encode(&frame, wire, sizeof(wire));
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, wire, n) == n);
    assert(u5_cota_session_owner_poll(&f.owner, 11U));
    assert(u5_cota_session_owner_poll(&f.owner, 12U));
    assert(f.owner.snapshot_state == U5_COTA_SNAPSHOT_READY);
    assert(!u5_cota_session_owner_snapshot_take(&f.owner, transaction, actual, sizeof(actual) - 1U,
                                                &copied));
    assert(!u5_cota_session_owner_snapshot_take(&f.owner, transaction + 1U, actual, sizeof(actual),
                                                &copied));
    assert(u5_cota_session_owner_snapshot_take_provenance(&f.owner, transaction, actual,
                                                          sizeof(actual), &copied, &provenance));
    assert(copied == sizeof(payload) && memcmp(actual, payload, sizeof(payload)) == 0);
    assert(provenance.request_sequence == 1U && provenance.received_at_ms == 12U &&
           memcmp(provenance.session, f.owner.hello.session, sizeof(provenance.session)) == 0);
    assert(f.owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE);
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, wire, n) == n);
    assert(u5_cota_session_owner_poll(&f.owner, 13U));
    assert(u5_cota_session_owner_poll(&f.owner, 14U));
    assert(f.owner.state == U5_COTA_OWNER_ACTIVE);
    assert(f.owner.snapshot_received_at_ms == 12U); /* Duplicate cannot refresh evidence. */

    assert(u5_cota_session_owner_snapshot_start(&f.owner, transaction, 100U));
    assert(u5_cota_session_owner_poll(&f.owner, 20U));
    assert(u5_cota_decode(f.sent, f.sent_size, &frame));
    frame.flags = 3U;
    payload[0] = 4U;
    payload[1] = 0U;
    frame.payload = payload;
    frame.payload_length = 2U;
    n = u5_cota_encode(&frame, wire, sizeof(wire));
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, wire, n) == n);
    assert(u5_cota_session_owner_poll(&f.owner, 21U));
    assert(f.owner.snapshot_state == U5_COTA_SNAPSHOT_ERROR);
    assert(u5_cota_session_owner_snapshot_reject_take(&f.owner, transaction, &reason));
    assert(reason == 4U && f.owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE);

    assert(u5_cota_session_owner_snapshot_start(&f.owner, transaction, 100U));
    assert(u5_cota_session_owner_poll(&f.owner, 30U));
    assert(u5_cota_session_owner_poll(&f.owner, 130U));
    assert(u5_cota_session_owner_poll(&f.owner, 230U));
    assert(u5_cota_session_owner_poll(&f.owner, 330U));
    assert(!u5_cota_session_owner_poll(&f.owner, 430U));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY);
}
static size_t pair_auth_request(fixture_t *f, uint8_t *wire, uint32_t sequence,
                                const uint8_t *payload, size_t payload_length) {
    u5_cota_frame_t frame = {.operation = U5_COTA_OP_PAIR_AUTH,
                             .transaction = 0U,
                             .sequence = sequence,
                             .payload = payload,
                             .payload_length = payload_length};
    memcpy(frame.session, f->owner.hello.session, sizeof(frame.session));
    return u5_cota_encode(&frame, wire, 548U);
}
static void init_pair_record(fixture_t *f) {
    for (size_t i = 0U; i < sizeof(f->pair_record.pair_key); ++i)
        f->pair_record.pair_key[i] = (uint8_t)(i + 1U);
    f->pair_record.generation = 3U;
    const uint8_t s3_mac[6] = {0x02U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U};
    const uint8_t u5_uid[12] = {0xa0U, 0xa1U, 0xa2U, 0xa3U, 0xa4U, 0xa5U,
                                0xa6U, 0xa7U, 0xa8U, 0xa9U, 0xaaU, 0xabU};
    memcpy(f->pair_record.s3_mac, s3_mac, sizeof(s3_mac));
    memcpy(f->pair_record.u5_uid, u5_uid, sizeof(u5_uid));
}
static void test_pair_auth_runtime_handshake_and_retries(void) {
    fixture_t f;
    uint8_t wire[548], payload[42] = {0}, transcript[78], expected[32], session[16];
    uint8_t key_s3_to_u5[32], key_u5_to_s3[32], nonce_s3[16], request_copy[548];
    size_t n;
    setup(&f);
    init_pair_record(&f);
    assert(u5_cota_session_owner_bind_pair_record(&f.owner, read_pair_record, &f));
    handshake(&f);
    memset(nonce_s3, 0x21, sizeof(nonce_s3));
    memcpy(payload, "CPA1", 4U);
    payload[4] = 3U;
    memcpy(payload + 8U, f.pair_record.s3_mac, sizeof(f.pair_record.s3_mac));
    memcpy(payload + 14U, f.pair_record.u5_uid, sizeof(f.pair_record.u5_uid));
    memcpy(payload + 26U, nonce_s3, sizeof(nonce_s3));
    n = pair_auth_request(&f, wire, 1U, payload, sizeof(payload));
    assert(deliver(&f, wire, n));
    u5_cota_frame_t response;
    assert(u5_cota_decode(f.sent, f.sent_size, &response));
    assert(response.operation == U5_COTA_OP_PAIR_AUTH && response.flags == 1U &&
           response.sequence == 1U && memcmp(response.payload, "CPB1", 4U) == 0 &&
           memcmp(response.payload + 26U, f.owner.pair_auth_u5_nonce, 16U) == 0);
    memcpy(request_copy, wire, n);
    size_t cpa_response_length = f.sent_size;
    uint8_t cpa_response[96];
    memcpy(cpa_response, f.sent, cpa_response_length);
    unsigned entropy_calls = f.entropy_calls;
    assert(deliver(&f, wire, n));
    assert(f.entropy_calls == entropy_calls && f.sent_size == cpa_response_length &&
           memcmp(f.sent, cpa_response, cpa_response_length) == 0);

    assert(u5_cota_auth_transcript(f.owner.hello.session, f.pair_record.s3_mac,
                                   f.pair_record.u5_uid, f.pair_record.generation, nonce_s3,
                                   f.owner.pair_auth_u5_nonce, 1U, 1U, transcript));
    assert(u5_cota_auth_proof(f.pair_record.pair_key, true, transcript, expected));
    memset(payload, 0, sizeof(payload));
    memcpy(payload, "CPC1", 4U);
    memcpy(payload + 4U, expected, sizeof(expected));
    n = pair_auth_request(&f, wire, 2U, payload, 36U);
    assert(deliver(&f, wire, n));
    assert(f.owner.pair_authenticated);
    assert(u5_cota_decode(f.sent, f.sent_size, &response));
    assert(response.operation == U5_COTA_OP_PAIR_AUTH && response.flags == 1U &&
           response.sequence == 2U && response.payload_length == 36U &&
           memcmp(response.payload, "CPD1", 4U) == 0);
    size_t cpd_length = f.sent_size;
    uint8_t cpd[96];
    memcpy(cpd, f.sent, cpd_length);
    assert(deliver(&f, wire, n));
    assert(f.owner.pair_authenticated && f.sent_size == cpd_length &&
           memcmp(f.sent, cpd, cpd_length) == 0);
    assert(u5_cota_auth_derive(f.pair_record.pair_key, transcript, session, key_s3_to_u5,
                               key_u5_to_s3));
    assert(memcmp(session, f.owner.authenticated_session, sizeof(session)) == 0);
    u5_cota_auth_frame_t authenticated = {
        .operation = 3U, .transaction = 7U, .sequence = 1U, .payload = NULL, .payload_length = 0U};
    memcpy(authenticated.session, session, sizeof(session));
    n = u5_cota_auth_encode(&authenticated, key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5, wire,
                            sizeof(wire));
    assert(n != 0U && deliver(&f, wire, n));
    assert(u5_cota_session_owner_take(&f.owner, request_copy, sizeof(request_copy), &n));
    assert(u5_cota_session_owner_decode(&f.owner, request_copy, n, &response) &&
           response.operation == 3U && response.sequence == 1U);
    assert(u5_cota_session_owner_request_authenticated(&f.owner, &response));
    u5_cota_frame_t changed = response;
    changed.sequence++;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    changed = response;
    changed.transaction++;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    changed = response;
    changed.session[0] ^= 1U;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    assert(u5_cota_session_owner_respond(&f.owner, request_copy, n, 1U, NULL, 0U));
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &response));

    const uint8_t trust_payload[] = {1U, 2U, 3U, 4U};
    authenticated.operation = 14U;
    authenticated.sequence = 2U;
    authenticated.payload = trust_payload;
    authenticated.payload_length = sizeof(trust_payload);
    n = u5_cota_auth_encode(&authenticated, key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5, wire,
                            sizeof(wire));
    assert(n != 0U && deliver(&f, wire, n));
    assert(u5_cota_session_owner_decode(&f.owner, wire, n, &response));
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &response)); /* Not taken. */
    assert(u5_cota_session_owner_take(&f.owner, request_copy, sizeof(request_copy), &n));
    assert(u5_cota_session_owner_request_authenticated(&f.owner, &response));
    changed = response;
    uint8_t modified_payload[sizeof(trust_payload)];
    memcpy(modified_payload, trust_payload, sizeof(modified_payload));
    modified_payload[0] ^= 1U;
    changed.payload = modified_payload;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    changed.payload = NULL;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    changed = response;
    changed.operation++;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    changed = response;
    changed.flags = 1U;
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &changed));
    f.owner.incoming.request[n - 5U] ^= 1U; /* Recheck retained tag, not just state. */
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &response));
    f.owner.incoming.request[n - 5U] ^= 1U;
    atomic_fetch_add(&f.uart.rx_discontinuity_sequence, 1U);
    assert(!u5_cota_session_owner_request_authenticated(&f.owner, &response));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY && !f.owner.pair_authenticated);
}
static void test_pair_auth_fail_closed(void) {
    fixture_t f;
    uint8_t wire[548], payload[42] = {0};
    size_t n;
    setup(&f);
    init_pair_record(&f);
    assert(u5_cota_session_owner_bind_pair_record(&f.owner, read_pair_record, &f));
    handshake(&f);
    f.fail_pair_record = true;
    memcpy(payload, "CPA1", 4U);
    payload[4] = 3U;
    memcpy(payload + 8U, f.pair_record.s3_mac, sizeof(f.pair_record.s3_mac));
    memcpy(payload + 14U, f.pair_record.u5_uid, sizeof(f.pair_record.u5_uid));
    memset(payload + 26U, 0x21, 16U);
    n = pair_auth_request(&f, wire, 1U, payload, sizeof(payload));
    assert(!deliver(&f, wire, n));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY && !f.owner.pair_authenticated);

    setup(&f);
    init_pair_record(&f);
    assert(u5_cota_session_owner_bind_pair_record(&f.owner, read_pair_record, &f));
    handshake(&f);
    payload[4] = 3U;
    memcpy(payload + 8U, f.pair_record.s3_mac, sizeof(f.pair_record.s3_mac));
    memcpy(payload + 14U, f.pair_record.u5_uid, sizeof(f.pair_record.u5_uid));
    memset(payload + 26U, 0x21, 16U);
    n = pair_auth_request(&f, wire, 1U, payload, sizeof(payload));
    assert(deliver(&f, wire, n));
    memset(payload, 0, sizeof(payload));
    memcpy(payload, "CPC1", 4U);
    memset(payload + 4U, 0x5a, 32U);
    n = pair_auth_request(&f, wire, 2U, payload, 36U);
    assert(!deliver(&f, wire, n));
    assert(f.owner.state == U5_COTA_OWNER_RECOVERY && !f.owner.pair_authenticated);
}
int main(void) {
    test_hello_cache_and_recovery();
    test_recovered_session_can_request_snapshot();
    test_generation_and_callback_faults();
    test_request_dispatch_and_replay();
    test_duplex_reader_and_crc();
    test_startup_and_pending_rejection();
    test_owner_read_dispatch();
    test_owner_read_timeout_and_duplex();
    test_snapshot_success_error_and_timeout(7U);
    test_snapshot_success_error_and_timeout(0U);
    test_pair_auth_runtime_handshake_and_retries();
    test_pair_auth_fail_closed();
    printf("U5 COTA session owner: 11 groups PASS; owner=%zu\n", sizeof(u5_cota_session_owner_t));
    return 0;
}
