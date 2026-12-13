#include "s3_cota_reconnect.h"
#include "s3_u5_uart_multiplexer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    companion_s3_cota_session_owner_t owner;
    companion_s3_cota_reconnect_t retry;
    uint32_t now;
    unsigned sends, nonces, reconciles;
    bool ready, fail_send, fail_clock;
    uint8_t wire[548];
    size_t length;
} fixture_t;
static bool entropy(void *ctx, uint8_t *bytes, size_t n) {
    fixture_t *f = ctx;
    memset(bytes, ++f->nonces, n);
    return true;
}
static bool clock_now(void *ctx, uint32_t *out) {
    fixture_t *f = ctx;
    *out = f->now;
    return !f->fail_clock;
}
static bool derive(void *ctx, const uint8_t a[16], const uint8_t b[16], uint8_t out[16]) {
    (void)ctx;
    for (unsigned i = 0; i < 16; i++)
        out[i] = a[i] ^ b[i];
    return true;
}
static bool send_frame(void *ctx, const uint8_t *wire, size_t n) {
    fixture_t *f = ctx;
    ++f->sends;
    memcpy(f->wire, wire, n);
    f->length = n;
    return !f->fail_send;
}
static bool reconcile(void *ctx) {
    fixture_t *f = ctx;
    ++f->reconciles;
    return f->ready;
}
static void setup(fixture_t *f) {
    memset(f, 0, sizeof(*f));
    f->ready = true;
    companion_s3_cota_session_config_t c = {.entropy = entropy,
                                            .clock = clock_now,
                                            .derive_session = derive,
                                            .send = send_frame,
                                            .context = f,
                                            .timeout_ms = 100};
    assert(companion_s3_cota_session_owner_init(&f->owner, &c));
}
static bool poll(fixture_t *f, uint32_t now) {
    f->now = now;
    return companion_s3_cota_reconnect_poll(&f->retry, &f->owner, now, reconcile, f);
}
static void respond(fixture_t *f) {
    uint8_t payload[33] = {1}, wire[548];
    companion_s3_cota_frame_t req;
    assert(companion_s3_cota_decode(f->wire, f->length, &req));
    memcpy(payload + 1, req.payload + 1, 16);
    memset(payload + 17, 0x55, 16);
    companion_s3_cota_frame_t response = {
        .operation = 1, .flags = 1, .sequence = 1, .payload = payload, .payload_length = 33};
    size_t n = companion_s3_cota_encode(&response, wire, sizeof(wire));
    assert(companion_s3_cota_session_owner_receive(&f->owner, wire, n));
}
enum { pdTRUE = 1, ESP_OK = 0 };
typedef struct {
    int port, tx_mutex;
    companion_s3_u5_uart_multiplexer_t multiplexer;
    int64_t last_rx_activity_us;
    bool initialized;
} companion_s3_u5_uart_backend_t;
static bool mutex_available, give_ok, tx_done, rx_ok;
static size_t driver_bytes;
static unsigned takes, gives;
static int64_t now_us;
static int64_t esp_timer_get_time(void) { return now_us; }
static int xSemaphoreTake(int mutex, unsigned ticks) {
    assert(mutex == 7 && ticks == 0);
    ++takes;
    return mutex_available;
}
static int xSemaphoreGive(int mutex) {
    assert(mutex == 7);
    ++gives;
    return give_ok;
}
static int uart_wait_tx_done(int port, unsigned ticks) {
    assert(port == 1 && ticks == 0);
    return tx_done ? ESP_OK : 2;
}
static int uart_get_buffered_data_len(int port, size_t *n) {
    assert(port == 1);
    *n = driver_bytes;
    return rx_ok ? ESP_OK : 2;
}
/* Extracted exact production target function; no UART driver emulation claim. */
#include "boundary.inc"
static void test_boundary(void) {
    companion_s3_u5_uart_backend_t b = {.port = 1, .tx_mutex = 7, .initialized = true};
    mutex_available = give_ok = tx_done = rx_ok = true;
    takes = gives = 0;
    driver_bytes = 0;
    assert(companion_s3_u5_uart_backend_cota_boundary(&b) && gives == 1);
    b.multiplexer.bytes_length = 1;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b));
    b.multiplexer.bytes_length = 0;
    b.multiplexer.cota_present = true;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b));
    b.multiplexer.cota_present = false;
    takes = gives = 1;
    mutex_available = false;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b) && gives == 1);
    mutex_available = true;
    tx_done = false;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b) && gives == 2);
    tx_done = true;
    driver_bytes = 1;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b) && gives == 3);
    driver_bytes = 0;
    rx_ok = false;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b) && gives == 4);
    rx_ok = true;
    give_ok = false;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b) && gives == 5);
    assert(!companion_s3_u5_uart_backend_cota_boundary(NULL));
}
static void test_truncated_stream_recovery(void) {
    companion_s3_u5_uart_backend_t b = {
        .port = 1, .tx_mutex = 7, .last_rx_activity_us = 1000000, .initialized = true};
    uint8_t tail[25] = {0xc3, 0x3c, 2, 6, COMPANION_S3_COTA_OP_ADMIT, 1};
    mutex_available = give_ok = tx_done = rx_ok = true;
    driver_bytes = 0;
    assert(companion_s3_u5_uart_multiplexer_push(&b.multiplexer, tail, sizeof(tail)));
    assert(b.multiplexer.bytes_length == sizeof(tail) && !b.multiplexer.cota_present);
    now_us = 999999;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b));
    now_us = 1499999;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b));
    now_us = 1500000;
    driver_bytes = 1;
    assert(!companion_s3_u5_uart_backend_cota_boundary(&b));
    driver_bytes = 0;
    b.multiplexer.decision_present = true;
    assert(esp_timer_get_time() == 1500000);
    assert(companion_s3_u5_uart_backend_cota_boundary(&b));
    assert(b.multiplexer.bytes_length == 0 && b.multiplexer.decision_present &&
           b.multiplexer.discarded_byte_count == sizeof(tail));
}
static void test_queued_stream_recovery(void) {
    companion_s3_u5_uart_multiplexer_t mux = {0};
    uint8_t cota_wire[COMPANION_S3_COTA_FRAME_BYTES];
    uint8_t legacy_wire[COMPANION_UART_DECISION_FRAME_SIZE];
    const uint8_t payload[17] = {2, 1};
    const companion_s3_cota_frame_t hello = {
        .operation = 1, .sequence = 1, .payload = payload, .payload_length = sizeof(payload)};
    const companion_uart_decision_frame_t deny = {.reason = COMPANION_REASON_SAFETY_REJECTED};
    const size_t cota_bytes = companion_s3_cota_encode(&hello, cota_wire, sizeof(cota_wire));
    const size_t legacy_bytes =
        companion_uart_encode_decision(&deny, legacy_wire, sizeof(legacy_wire));
    assert(cota_bytes > 0 && legacy_bytes == sizeof(legacy_wire));
    assert(companion_s3_u5_uart_multiplexer_push(&mux, cota_wire, cota_bytes));
    assert(companion_s3_u5_uart_multiplexer_push(&mux, cota_wire, cota_bytes));
    assert(companion_s3_u5_uart_multiplexer_push(&mux, legacy_wire, legacy_bytes));
    assert(companion_s3_u5_uart_multiplexer_push(&mux, legacy_wire, legacy_bytes));
    assert(mux.cota_present && !mux.decision_present);
    assert(!companion_s3_u5_uart_multiplexer_reconcile_cota(&mux));
    assert(mux.cota_present && mux.discarded_byte_count == cota_bytes);
    assert(!companion_s3_u5_uart_multiplexer_reconcile_cota(&mux));
    assert(!mux.cota_present && mux.decision_present && mux.bytes_length == legacy_bytes &&
           mux.discarded_byte_count == 2 * cota_bytes);
    companion_uart_decision_frame_t decision;
    assert(companion_s3_u5_uart_multiplexer_take_decision(&mux, &decision));
    assert(companion_s3_u5_uart_multiplexer_reconcile_cota(&mux) && mux.decision_present);
    assert(companion_s3_u5_uart_multiplexer_take_decision(&mux, &decision));
}
int main(void) {
    test_boundary();
    test_truncated_stream_recovery();
    test_queued_stream_recovery();
    fixture_t f;
    setup(&f);
    assert(companion_s3_cota_session_owner_begin(&f.owner));
    uint8_t first[548];
    memcpy(first, f.wire, f.length);
    for (unsigned i = 1; i <= 4; i++) {
        f.now = i * 100;
        bool ok = companion_s3_cota_session_owner_poll(&f.owner);
        assert(ok == (i < 4));
    }
    assert(f.sends == 4 && f.nonces == 1 && memcmp(first, f.wire, f.length) == 0);
    assert(!poll(&f, 400) && !poll(&f, 1399));
    f.ready = false;
    assert(!poll(&f, 1400) && f.nonces == 1);
    f.ready = true;
    assert(poll(&f, 1420) && f.nonces == 2 && f.sends == 5);
    assert(memcmp(first, f.wire, f.length) != 0);
    respond(&f);
    assert(!poll(&f, 1440) && !f.retry.waiting && f.retry.delay_ms == 0);
    companion_s3_cota_session_owner_invalidate(&f.owner);
    assert(!poll(&f, UINT32_MAX - 500U));
    assert(!poll(&f, 498));
    assert(poll(&f, 499)); /* wrap-safe 1000ms */
    f.fail_send = true;
    companion_s3_cota_session_owner_invalidate(&f.owner);
    assert(!poll(&f, 2498));
    assert(!poll(&f, 2499));
    assert(f.retry.delay_ms == 4000);
    assert(!poll(&f, 6499));
    assert(f.retry.delay_ms == 8000);
    unsigned sent = f.sends;
    assert(!poll(&f, 14498) && f.sends == sent);
    assert(!poll(&f, 14499) && f.sends == sent + 1 && f.retry.delay_ms == 8000);
    f.fail_clock = true;
    sent = f.sends;
    assert(!poll(&f, 22499) && f.sends == sent);
    /* Backward clock must re-anchor instead of bypassing delay. */
    assert(!poll(&f, 22000) && f.retry.since_ms == 22000);
    assert(!companion_s3_cota_reconnect_poll(NULL, &f.owner, 0, reconcile, &f));
    puts("S3 reconnect: truncated and stale RX recovery, legacy preservation, "
         "exhaustion, boundary refusal, fresh nonce, wrap/backoff/clock faults PASS");
    return 0;
}
