/* Reuse the public signed package fixture and run its original regressions. */
#define main package_regression_main
#include "test_u5_cota_package.c"
#undef main
#include "u5_cota_reader.h"

typedef struct {
    package_fixture_t package;
    u5_cota_tx_window_t tx;
    u5_cota_reader_t reader;
    u5_cota_reader_adapter_t adapter;
    uint8_t session[16], hash[32], request[548], previous[548];
    size_t request_size, previous_size;
    uint32_t now;
    unsigned sends, pumps, drops;
    bool fail_clock, fail_send, fail_pump, stopped_clock, queued, short_reply;
    bool inject_previous;
    uint8_t error;
} reader_fixture_t;

static bool reader_clock(void *context, uint32_t *now) {
    reader_fixture_t *f = context;
    *now = f->now;
    return !f->fail_clock;
}
static bool reader_send(void *context, const uint8_t *wire, size_t length) {
    reader_fixture_t *f = context;
    if (f->fail_send)
        return false;
    if (f->queued) {
        assert(length == f->request_size);
        assert(memcmp(wire, f->request, length) == 0);
    }
    memcpy(f->request, wire, length);
    f->request_size = length;
    f->queued = true;
    ++f->sends;
    return true;
}
static bool reader_pump(void *context, u5_cota_reader_t *reader) {
    reader_fixture_t *f = context;
    ++f->pumps;
    if (f->fail_pump)
        return false;
    if (!f->stopped_clock)
        ++f->now;
    if (f->drops != 0U) {
        --f->drops;
        return true;
    }
    if (!f->queued)
        return true;
    u5_cota_frame_t request;
    assert(u5_cota_decode(f->request, f->request_size, &request));
    assert(request.operation == 4 && request.flags == 0 && request.payload_length == 44);
    assert(request.transaction == 7);
    assert(memcmp(request.payload, f->hash, 32) == 0);
    assert(request.payload[42] == 0 && request.payload[43] == 0);
    uint32_t offset = (uint32_t)request.payload[36] | ((uint32_t)request.payload[37] << 8) |
                      ((uint32_t)request.payload[38] << 16) | ((uint32_t)request.payload[39] << 24);
    size_t n = (size_t)request.payload[40] | ((size_t)request.payload[41] << 8);
    assert(offset < TEST_PACKAGE_BYTES && n > 0 && n <= 512 && n <= TEST_PACKAGE_BYTES - offset);
    if (f->inject_previous && f->previous_size != 0) {
        assert(u5_cota_reader_receive(reader, f->previous, f->previous_size, f->now));
        assert(reader->state == U5_COTA_READER_WAIT);
    }
    uint8_t error[2] = {f->error, 0};
    request.flags = f->error ? 3 : 1;
    request.payload = f->error ? error : f->package.bytes + offset;
    request.payload_length = f->error ? 2 : n - (f->short_reply ? 1 : 0);
    uint8_t reply[548];
    size_t length = u5_cota_encode(&request, reply, sizeof(reply));
    assert(length != 0);
    f->queued = false;
    bool ok = u5_cota_reader_receive(reader, reply, length, f->now);
    memcpy(f->previous, reply, length);
    f->previous_size = length;
    return ok;
}
static void reader_setup(reader_fixture_t *f) {
    memset(f, 0, sizeof(*f));
    init_fixture(&f->package);
    memset(f->session, 0x71, sizeof(f->session));
    assert(companion_u5_cota_hash_region(read_package, &f->package, TEST_PACKAGE_BYTES, 0,
                                         TEST_PACKAGE_BYTES, f->hash));
    assert(u5_cota_tx_init(&f->tx, f->session));
    assert(u5_cota_reader_init(&f->reader, &f->tx, 7, f->hash, TEST_PACKAGE_BYTES));
    f->adapter = (u5_cota_reader_adapter_t){.reader = &f->reader,
                                            .clock = reader_clock,
                                            .send = reader_send,
                                            .pump = reader_pump,
                                            .context = f,
                                            .timeout_ms = 10,
                                            .max_pumps = 100};
}
static void test_wire_and_splitting(void) {
    reader_fixture_t f;
    reader_setup(&f);
    uint8_t out[1200];
    f.inject_previous = true;
    assert(u5_cota_reader_read(&f.adapter, 31, out, sizeof(out)));
    assert(memcmp(out, f.package.bytes + 31, sizeof(out)) == 0);
    assert(f.sends == 3 && f.tx.sequence == 3);
    assert(!u5_cota_reader_read(&f.adapter, UINT32_MAX, out, 1));
    assert(!u5_cota_reader_read(&f.adapter, TEST_PACKAGE_BYTES - 1, out, 2));
    assert(!u5_cota_reader_read(&f.adapter, 0, out, 0));
    f.adapter.active = true;
    assert(!u5_cota_reader_read(&f.adapter, 0, out, 1));
    f.adapter.active = false;
    assert(f.sends == 3);
    assert(u5_cota_reader_read(&f.adapter, TEST_PACKAGE_BYTES - 1, out, 1));
    assert(out[0] == f.package.bytes[TEST_PACKAGE_BYTES - 1]);
}
static void test_real_signed_verifier(void) {
    reader_fixture_t f;
    companion_u5_cota_policy_t policy;
    companion_u5_cota_workspace_t workspace;
    companion_u5_cota_manifest_t manifest, before;
    reader_setup(&f);
    init_policy(&policy);
    f.inject_previous = true;
    assert(u5_cota_reader_verify(&f.adapter, &policy, &workspace, &manifest) ==
           COMPANION_U5_COTA_OK);
    assert(memcmp(manifest.manifest_sha256, test_manifest_hash, 32) == 0);
    assert(f.sends > TEST_PACKAGE_BYTES / 512);
    for (unsigned mode = 0; mode < 4; ++mode) {
        reader_setup(&f);
        init_policy(&policy);
        memset(&manifest, 0xa5, sizeof(manifest));
        before = manifest;
        companion_u5_cota_result_t expected;
        if (mode == 0) {
            f.reader.package_hash[0] ^= 1;
            expected = COMPANION_U5_COTA_IMAGE_REJECTED;
        } else if (mode == 1) {
            f.package.bytes[32 + TEST_ENVELOPE_BYTES - 1] ^= 1;
            expected = COMPANION_U5_COTA_SIGNATURE_REJECTED;
        } else if (mode == 2) {
            f.package.bytes[TEST_S3_OFFSET] ^= 1;
            expected = COMPANION_U5_COTA_IMAGE_REJECTED;
        } else {
            policy.rollback_floor[0] = 5;
            expected = COMPANION_U5_COTA_POLICY_REJECTED;
        }
        if (mode == 1 || mode == 2) {
            assert(companion_u5_cota_hash_region(read_package, &f.package, TEST_PACKAGE_BYTES, 0,
                                                 TEST_PACKAGE_BYTES, f.hash));
            memcpy(f.reader.package_hash, f.hash, 32);
        }
        if (mode == 0)
            memcpy(f.hash, f.reader.package_hash, 32);
        assert(u5_cota_reader_verify(&f.adapter, &policy, &workspace, &manifest) == expected);
        assert(memcmp(&manifest, &before, sizeof(before)) == 0);
    }
}
static void test_retries_and_adapter_failures(void) {
    reader_fixture_t f;
    uint8_t out[512];
    reader_setup(&f);
    f.drops = 11;
    assert(u5_cota_reader_read(&f.adapter, 0, out, sizeof(out)));
    assert(f.sends == 2);
    for (unsigned mode = 0; mode < 6; ++mode) {
        reader_setup(&f);
        if (mode == 0)
            f.fail_clock = true;
        if (mode == 1)
            f.fail_send = true;
        if (mode == 2)
            f.fail_pump = true;
        if (mode == 3)
            f.drops = 1000;
        if (mode == 4) {
            f.drops = 1000;
            f.stopped_clock = true;
            f.adapter.max_pumps = 5;
        }
        if (mode == 5)
            f.short_reply = true;
        assert(!u5_cota_reader_read(&f.adapter, 0, out, sizeof(out)));
        assert(f.reader.state == U5_COTA_READER_FAILED && !f.tx.initialized);
        if (mode == 3)
            assert(f.sends == 4);
        if (mode == 4)
            assert(f.pumps == 5);
    }
}
static void test_errors_and_output_backpressure(void) {
    reader_fixture_t f;
    uint8_t out[512];
    for (uint8_t error = 1; error <= 5; ++error) {
        reader_setup(&f);
        f.error = error;
        memset(out, 0xa5, sizeof(out));
        assert(!u5_cota_reader_read(&f.adapter, 0, out, sizeof(out)));
        assert(f.reader.state == U5_COTA_READER_ERROR && f.reader.error == error &&
               f.tx.initialized);
        assert(out[0] == 0xa5);
        f.error = 0;
        assert(u5_cota_reader_read(&f.adapter, 0, out, sizeof(out)));
        assert(f.tx.sequence == 2);
    }
    reader_setup(&f);
    assert(u5_cota_reader_start(&f.reader, 0, 512, 10));
    assert(!u5_cota_reader_start(&f.reader, 0, 1, 10));
    const uint8_t *wire;
    size_t n;
    assert(u5_cota_reader_next(&f.reader, 0, &wire, &n) == U5_COTA_TX_SEND);
    assert(reader_send(&f, wire, n) && reader_pump(&f, &f.reader));
    assert(!u5_cota_reader_take(&f.reader, out, 511));
    assert(!u5_cota_reader_start(&f.reader, 0, 1, 10));
    assert(u5_cota_reader_take(&f.reader, out, 512));
    assert(!u5_cota_reader_take(&f.reader, out, 512));
}
static void test_bad_response_id_and_encoding(void) {
    reader_fixture_t f;
    for (unsigned mode = 0; mode < 9; ++mode) {
        reader_setup(&f);
        assert(u5_cota_reader_start(&f.reader, 0, 2, 10));
        const uint8_t *wire;
        size_t n;
        assert(u5_cota_reader_next(&f.reader, 0, &wire, &n) == U5_COTA_TX_SEND);
        u5_cota_frame_t response;
        assert(u5_cota_decode(wire, n, &response));
        uint8_t payload[3] = {1, 0, 0};
        response.flags = 1;
        response.payload = payload;
        response.payload_length = 2;
        if (mode == 0)
            response.transaction++;
        if (mode == 1)
            response.session[0] ^= 1;
        if (mode == 2)
            response.sequence++;
        if (mode == 3)
            response.operation = 3;
        if (mode == 4)
            response.payload_length = 3;
        if (mode == 5) {
            response.flags = 3;
            payload[0] = 6;
        }
        if (mode == 6) {
            response.flags = 3;
            payload[1] = 1;
        }
        if (mode == 7) {
            response.flags = 3;
            response.payload_length = 1;
        }
        uint8_t raw[548];
        n = u5_cota_encode(&response, raw, sizeof(raw));
        assert(n);
        if (mode == 8)
            raw[n - 1] ^= 1;
        assert(!u5_cota_reader_receive(&f.reader, raw, n, 1));
        assert(!f.tx.initialized && f.reader.state == U5_COTA_READER_FAILED);
    }
}
static void test_sequence_and_session_lifetime(void) {
    reader_fixture_t f;
    uint8_t out[1];
    reader_setup(&f);
    f.tx.sequence = UINT32_MAX - 1;
    assert(u5_cota_reader_read(&f.adapter, 0, out, 1));
    assert(f.tx.sequence == UINT32_MAX);
    assert(!u5_cota_reader_start(&f.reader, 0, 1, 10));
    assert(!f.tx.initialized);
    reader_setup(&f);
    f.tx.session[0] ^= 1;
    assert(!u5_cota_reader_read(&f.adapter, 0, out, 1));
    reader_setup(&f);
    f.now = UINT32_MAX - 1;
    assert(u5_cota_reader_read(&f.adapter, 0, out, 1));
    assert(u5_cota_reader_read(&f.adapter, 1, out, 1));
    f.now = UINT32_MAX - 2;
    assert(!u5_cota_reader_read(&f.adapter, 0, out, 1));
}
static void test_public_wire_vector(void) {
    reader_fixture_t f;
    reader_setup(&f);
    for (unsigned i = 0; i < 32; ++i)
        f.hash[i] = (uint8_t)(i + 1);
    assert(u5_cota_reader_init(&f.reader, &f.tx, 7, f.hash, 8193));
    assert(u5_cota_reader_start(&f.reader, 8192, 1, 10));
    const uint8_t *wire;
    size_t n;
    assert(u5_cota_reader_next(&f.reader, 0, &wire, &n) == U5_COTA_TX_SEND);
    assert(n == 80);
    const uint8_t suffix[12] = {1, 32, 0, 0, 0, 32, 0, 0, 1, 0, 0, 0};
    assert(memcmp(wire + 32, f.hash, 32) == 0);
    assert(memcmp(wire + 64, suffix, sizeof(suffix)) == 0);
    u5_cota_reader_invalidate(&f.reader);
}
int main(void) {
    assert(package_regression_main() == 0);
    test_public_wire_vector();
    test_wire_and_splitting();
    test_real_signed_verifier();
    test_retries_and_adapter_failures();
    test_errors_and_output_backpressure();
    test_bad_response_id_and_encoding();
    test_sequence_and_session_lifetime();
    printf("U5 COTA reader: 7 fault groups plus signed-package regressions PASS; reader=%zu "
           "adapter=%zu\n",
           sizeof(u5_cota_reader_t), sizeof(u5_cota_reader_adapter_t));
    return 0;
}
