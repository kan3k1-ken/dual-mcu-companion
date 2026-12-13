/* Reuse the exercised UART fixture and its regression groups. */
#define main session_owner_regressions
#include "test_u5_cota_session_owner.c"
#undef main
#include "u5_cota_admit.h"

typedef struct {
    fixture_t link;
    u5_cota_admit_t admit;
    unsigned eligible_calls, steps, publishes, aborts;
    bool deny, complete, publish_fail, fault_publish, bad_body;
} admit_fixture_t;

static uint32_t admit_test_epoch = 3U;

static void put32(uint8_t *out, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i)
        out[i] = (uint8_t)(value >> (i * 8U));
}
static bool eligible(void *context, const u5_cota_admit_selection_t *s) {
    admit_fixture_t *f = context;
    ++f->eligible_calls;
    return !f->deny && s->transaction == 7 && s->epoch == admit_test_epoch;
}
static bool step(void *context, const u5_cota_admit_selection_t *s, u5_cota_admit_progress_t *p) {
    admit_fixture_t *f = context;
    ++f->steps;
    if (!f->complete) {
        p->checked = 512;
        return true;
    }
    p->state = U5_COTA_ADMIT_VERIFIED;
    p->checked = s->bytes;
    memcpy(p->body, "CJD1", 4);
    put32(p->body + 4, s->transaction);
    put32(p->body + 8, s->bytes);
    memcpy(p->body + 12, s->package, 32);
    for (unsigned i = 0; i < 32; ++i)
        p->body[44 + i] = (uint8_t)(65 + i);
    put32(p->body + 76, s->epoch);
    memcpy(p->body + 80, s->policy, 32);
    memset(p->body + 112, 4, 64);
    memset(p->body + 176, 5, 64);
    put32(p->body + 240, 22);
    put32(p->body + 244, 10);
    put32(p->body + 248, 22);
    put32(p->body + 252, 10);
    put32(p->body + 256, 23);
    put32(p->body + 260, 11);
    if (f->bad_body)
        p->body[12] ^= 1;
    return true;
}
static bool publish(void *context, const u5_cota_admit_selection_t *s, const uint8_t *body,
                    size_t length) {
    admit_fixture_t *f = context;
    ++f->publishes;
    assert(length == 264 && s->transaction == 7 && memcmp(body, "CJD1", 4) == 0);
    if (f->fault_publish)
        companion_u5_s3_uart_adapter_irq_fault(&f->link.uart);
    return !f->publish_fail;
}
static void abort_work(void *context) { ++((admit_fixture_t *)context)->aborts; }
static void setup_admit(admit_fixture_t *f) {
    memset(f, 0, sizeof(*f));
    setup(&f->link);
    handshake(&f->link);
    u5_cota_admit_config_t config = {.eligible = eligible,
                                     .step = step,
                                     .publish = publish,
                                     .abort = abort_work,
                                     .context = f,
                                     .deadline_ms = 1000};
    assert(u5_cota_admit_init(&f->admit, &f->link.owner, &config));
}
static size_t admit_request(admit_fixture_t *f, uint8_t *wire, uint8_t action, uint32_t sequence,
                            bool mismatch, bool malformed) {
    uint8_t payload[80] = {'C', 'A', 'D', '1'};
    payload[4] = action;
    for (unsigned i = 0; i < 32; ++i) {
        payload[8 + i] = (uint8_t)(1 + i);
        payload[48 + i] = (uint8_t)(33 + i);
    }
    put32(payload + 40, 9000);
    put32(payload + 44, admit_test_epoch);
    if (mismatch)
        payload[8] ^= 1;
    if (malformed)
        payload[5] = 1;
    u5_cota_frame_t frame = {.operation = 3,
                             .transaction = 7,
                             .sequence = sequence,
                             .payload = payload,
                             .payload_length = sizeof(payload)};
    memcpy(frame.session, f->link.owner.hello.session, 16);
    return u5_cota_encode(&frame, wire, 548);
}
static u5_cota_frame_t last_response(admit_fixture_t *f) {
    u5_cota_frame_t frame;
    assert(u5_cota_decode(f->link.sent, f->link.sent_size, &frame));
    return frame;
}
static void select_admit(admit_fixture_t *f, uint8_t *wire, size_t *n) {
    *n = admit_request(f, wire, 1, 1, false, false);
    assert(deliver(&f->link, wire, *n));
    assert(u5_cota_admit_poll(&f->admit, 10));
    u5_cota_frame_t response = last_response(f);
    assert(response.flags == 1 && response.payload_length == 152 && response.payload[5] == 1);
    assert(f->steps == 0 && f->publishes == 0 && f->eligible_calls == 1);
}
static void test_async_replay_and_durable_result(void) {
    admit_fixture_t f;
    uint8_t wire[548], cached[548];
    size_t n;
    setup_admit(&f);
    select_admit(&f, wire, &n);
    size_t cached_n = f.link.sent_size;
    memcpy(cached, f.link.sent, cached_n);
    f.complete = true;
    assert(u5_cota_admit_poll(&f.admit, 11));
    assert(f.publishes == 1 && f.admit.progress.state == U5_COTA_ADMIT_VERIFIED);
    assert(deliver(&f.link, wire, n));
    assert(f.link.sent_size == cached_n && memcmp(f.link.sent, cached, cached_n) == 0);
    assert(u5_cota_admit_poll(&f.admit, 12));
    assert(f.steps == 1 && f.publishes == 1);
    n = admit_request(&f, wire, 2, 2, false, false);
    assert(deliver(&f.link, wire, n));
    assert(u5_cota_admit_poll(&f.admit, 13));
    u5_cota_frame_t response = last_response(&f);
    assert(response.flags == 1 && response.payload[4] == 2 && response.payload[5] == 2);
    assert(memcmp(response.payload + 88, f.admit.progress.body + 44, 32) == 0);
    printf("ADMIT binding vector: ");
    for (unsigned i = 0; i < 32; ++i)
        printf("%02x", response.payload[120 + i]);
    printf("\n");
}
static void test_rejection_and_faults(void) {
    for (unsigned mode = 0; mode < 4; ++mode) {
        admit_fixture_t f;
        uint8_t wire[548];
        size_t n;
        setup_admit(&f);
        select_admit(&f, wire, &n);
        f.complete = true;
        f.publish_fail = mode == 0;
        f.fault_publish = mode == 1;
        f.bad_body = mode == 2;
        bool ok = u5_cota_admit_poll(&f.admit, mode == 3 ? 1010 : 11);
        if (mode == 1 || mode == 2) {
            assert(!ok && f.link.owner.state == U5_COTA_OWNER_RECOVERY);
            assert(!f.admit.selected_valid);
        } else {
            assert(ok && f.admit.progress.state == U5_COTA_ADMIT_REJECTED);
            assert(f.admit.progress.reason == (mode == 0 ? 6 : 7));
            unsigned steps = f.steps, publishes = f.publishes;
            n = admit_request(&f, wire, 1, 2, false, false);
            assert(deliver(&f.link, wire, n));
            assert(u5_cota_admit_poll(&f.admit, mode == 3 ? 1011 : 12));
            assert(f.steps == steps && f.publishes == publishes && f.eligible_calls == 1);
        }
    }
}
static void test_bad_requests_and_session_loss(void) {
    admit_fixture_t f;
    uint8_t wire[548];
    size_t n;
    setup_admit(&f);
    n = admit_request(&f, wire, 2, 1, false, false);
    assert(deliver(&f.link, wire, n) && u5_cota_admit_poll(&f.admit, 10));
    assert(last_response(&f).flags == 3 && last_response(&f).payload[0] == 3);
    n = admit_request(&f, wire, 1, 2, false, true);
    assert(deliver(&f.link, wire, n) && u5_cota_admit_poll(&f.admit, 11));
    assert(last_response(&f).flags == 3 && last_response(&f).payload[0] == 1);
    assert(f.eligible_calls == 0 && f.steps == 0);
    setup_admit(&f);
    select_admit(&f, wire, &n);
    n = admit_request(&f, wire, 1, 2, true, false);
    assert(deliver(&f.link, wire, n) && u5_cota_admit_poll(&f.admit, 11));
    assert(last_response(&f).flags == 3 && last_response(&f).payload[0] == 2);
    assert(f.eligible_calls == 1);
    admit_test_epoch ^= 1U;
    n = admit_request(&f, wire, 1, 3, false, false);
    admit_test_epoch ^= 1U;
    assert(deliver(&f.link, wire, n) && u5_cota_admit_poll(&f.admit, 12));
    assert(last_response(&f).flags == 3 && last_response(&f).payload[0] == 2);
    assert(f.publishes == 0 && f.eligible_calls == 1);
    companion_u5_s3_uart_adapter_irq_fault(&f.link.uart);
    assert(!u5_cota_admit_poll(&f.admit, 13));
    assert(f.aborts == 1 && !f.admit.selected_valid && f.publishes == 0);
}
/* Real ADMIT dispatcher, with virtual wall time beyond one minute. */
static void test_uart_package_deadline(void) {
    for (unsigned mode = 0U; mode < 3U; ++mode) {
        admit_fixture_t f;
        uint8_t wire[548];
        size_t n;
        setup_admit(&f);
        f.admit.config.deadline_ms = U5_COTA_ADMIT_UART_DEADLINE_MS;
        uint32_t start = mode == 2U ? UINT32_MAX - 30000U : 10U;
        n = admit_request(&f, wire, 1U, 1U, false, false);
        assert(deliver(&f.link, wire, n));
        assert(u5_cota_admit_poll(&f.admit, start));
        assert(u5_cota_admit_poll(&f.admit, start + 60000U));
        assert(f.admit.progress.state == U5_COTA_ADMIT_CHECKING);
        assert(f.steps == 1U && f.aborts == 0U && f.publishes == 0U);
        if (mode == 0U) {
            f.complete = true;
            assert(u5_cota_admit_poll(&f.admit, start + 600000U));
            assert(f.admit.progress.state == U5_COTA_ADMIT_VERIFIED);
            assert(f.publishes == 1U && f.aborts == 0U);
        } else {
            uint32_t end = start + U5_COTA_ADMIT_UART_DEADLINE_MS;
            /* A new STATUS request and progress cannot extend the deadline. */
            n = admit_request(&f, wire, 2U, 2U, false, false);
            assert(deliver(&f.link, wire, n));
            assert(u5_cota_admit_poll(&f.admit, end - 1U));
            assert(f.admit.progress.state == U5_COTA_ADMIT_CHECKING);
            unsigned steps = f.steps;
            f.complete = true;
            assert(u5_cota_admit_poll(&f.admit, end));
            assert(f.admit.progress.state == U5_COTA_ADMIT_REJECTED);
            assert(f.admit.progress.reason == 7U && f.aborts == 1U);
            assert(f.steps == steps && f.publishes == 0U);
            assert(u5_cota_admit_poll(&f.admit, end + 1U));
            assert(f.aborts == 1U && f.publishes == 0U);
        }
    }
}
int main(void) {
    assert(session_owner_regressions() == 0);
    const uint32_t epochs[] = {3U, 0U};
    for (unsigned index = 0U; index < 2U; ++index) {
        admit_test_epoch = epochs[index];
        test_async_replay_and_durable_result();
        test_rejection_and_faults();
        test_bad_requests_and_session_loss();
        test_uart_package_deadline();
    }
    printf("U5 ADMIT: 4 groups at initial/rotated epochs PASS; handler=%zu\n",
           sizeof(u5_cota_admit_t));
    return 0;
}
