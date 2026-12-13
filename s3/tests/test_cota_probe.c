#include "s3_cota_probe.h"
#include "s3_cota_admit_owner.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    companion_s3_cota_session_owner_t owner;
    companion_s3_cota_probe_t probe;
    uint32_t now;
    unsigned sends;
    bool fail_clock, fail_send;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t n;
    s3_cota_pair_record_t pair;
    uint8_t peer_session[16], peer_tx_key[32], peer_rx_key[32];
} fixture_t;
static bool entropy(void *ctx, uint8_t *out, size_t n) {
    (void)ctx;
    memset(out, 0x13, n);
    return true;
}
static bool clock_now(void *ctx, uint32_t *now) {
    fixture_t *f = ctx;
    *now = f->now;
    return !f->fail_clock;
}
static bool derive(void *ctx, const uint8_t a[16], const uint8_t b[16], uint8_t out[16]) {
    (void)ctx;
    for (unsigned i = 0; i < 16; i++)
        out[i] = a[i] ^ b[i];
    return true;
}
static bool send_wire(void *ctx, const uint8_t *wire, size_t n) {
    fixture_t *f = ctx;
    memcpy(f->wire, wire, n);
    f->n = n;
    ++f->sends;
    return !f->fail_send;
}
static void setup_pair(fixture_t *f, uint32_t now, bool paired) {
    memset(f, 0, sizeof(*f));
    f->now = now;
    if (paired) {
        memset(f->pair.key, 0x25, sizeof(f->pair.key));
        memset(f->pair.s3_mac, 0x36, sizeof(f->pair.s3_mac));
        memset(f->pair.u5_uid, 0x47, sizeof(f->pair.u5_uid));
        f->pair.generation = 7U;
        assert(s3_cota_auth_pair_key_id(f->pair.key, f->pair.key_id));
    }
    companion_s3_cota_session_config_t config = {.entropy = entropy,
                                                 .clock = clock_now,
                                                 .derive_session = derive,
                                                 .send = send_wire,
                                                 .context = f,
                                                 .pair_record = paired ? &f->pair : NULL,
                                                 .timeout_ms = 1000};
    assert(companion_s3_cota_session_owner_init(&f->owner, &config));
    assert(companion_s3_cota_session_owner_begin(&f->owner));
    uint8_t payload[33] = {1}, wire[548];
    memset(payload + 1, 0x13, 16);
    memset(payload + 17, 0x57, 16);
    companion_s3_cota_frame_t reply = {
        .operation = 1, .flags = 1, .sequence = 1, .payload = payload, .payload_length = 33};
    size_t n = companion_s3_cota_encode(&reply, wire, sizeof(wire));
    assert(companion_s3_cota_session_owner_receive(&f->owner, wire, n));
    if (paired) {
        companion_s3_cota_frame_t request;
        uint8_t transcript[78], proof[32], nonce_u5[16], auth_payload[42];
        assert(companion_s3_cota_decode(f->wire, f->n, &request));
        assert(request.operation == COMPANION_S3_COTA_OP_PAIR_AUTH &&
               request.payload_length == 42U && memcmp(request.payload, "CPA1", 4U) == 0);
        memset(nonce_u5, 0x68, sizeof(nonce_u5));
        assert(s3_cota_auth_transcript(request.session, f->pair.s3_mac, f->pair.u5_uid,
                                       f->pair.generation, request.payload + 26U, nonce_u5, 1U, 1U,
                                       transcript));
        assert(s3_cota_auth_derive(f->pair.key, transcript, f->peer_session, f->peer_rx_key,
                                   f->peer_tx_key));
        memcpy(auth_payload, "CPB1", 4U);
        memcpy(auth_payload + 4U, request.payload + 4U, 22U);
        memcpy(auth_payload + 26U, nonce_u5, sizeof(nonce_u5));
        request.flags = 1U;
        request.payload = auth_payload;
        request.payload_length = sizeof(auth_payload);
        n = companion_s3_cota_encode(&request, wire, sizeof(wire));
        assert(companion_s3_cota_session_owner_receive(&f->owner, wire, n));
        assert(companion_s3_cota_decode(f->wire, f->n, &request));
        assert(request.sequence == 2U && request.payload_length == 36U &&
               memcmp(request.payload, "CPC1", 4U) == 0);
        assert(s3_cota_auth_proof(f->pair.key, true, transcript, proof));
        assert(memcmp(request.payload + 4U, proof, sizeof(proof)) == 0);
        memcpy(auth_payload, "CPD1", 4U);
        assert(s3_cota_auth_proof(f->pair.key, false, transcript, auth_payload + 4U));
        request.flags = 1U;
        request.payload = auth_payload;
        request.payload_length = 36U;
        n = companion_s3_cota_encode(&request, wire, sizeof(wire));
        assert(companion_s3_cota_session_owner_receive(&f->owner, wire, n));
        assert(f->owner.authenticated &&
               memcmp(f->owner.session, f->peer_session, sizeof(f->peer_session)) == 0);
    }
    assert(companion_s3_cota_probe_poll(&f->probe, &f->owner, true) ==
           COMPANION_S3_COTA_PROBE_IDLE);
}
static void setup(fixture_t *f, uint32_t now) { setup_pair(f, now, false); }
static companion_s3_cota_probe_result_t poll(fixture_t *f, uint32_t now) {
    f->now = now;
    (void)companion_s3_cota_session_owner_poll(&f->owner);
    return companion_s3_cota_probe_poll(&f->probe, &f->owner, true);
}

static bool select_admission(void *context, companion_s3_cota_admit_selection_t *selection) {
    (void)context;
    memset(selection->package, 0xA1, sizeof(selection->package));
    memset(selection->policy, 0xB2, sizeof(selection->policy));
    selection->bytes = 8193U;
    selection->epoch = 1U;
    selection->transaction = 2U;
    return true;
}

static bool accept_admission(void *context, const companion_s3_cota_admit_selection_t *selection,
                             const uint8_t manifest[32], const uint8_t binding[32],
                             uint32_t checked, uint8_t state) {
    (void)context;
    assert(selection->transaction == 2U);
    return (state == 1U && checked == 0U && manifest[0] == 0U && binding[0] == 0U) ||
           (state == 2U && checked == selection->bytes && manifest[0] != 0U && binding[0] != 0U);
}

static void unexpected_admission_abort(void *context) {
    (void)context;
    assert(false && "admission must not enter recovery");
}

static void admission_reply(fixture_t *f, uint8_t action, uint8_t state) {
    s3_cota_auth_frame_t frame;
    uint8_t payload[COMPANION_S3_COTA_ADMIT_RESPONSE_BYTES] = {0};
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    assert(s3_cota_auth_decode(f->wire, f->n, f->peer_rx_key, S3_COTA_AUTH_S3_TO_U5,
                               f->peer_session, &frame));
    assert(frame.operation == COMPANION_S3_COTA_OP_ADMIT && frame.transaction == 2U &&
           frame.payload_length == COMPANION_S3_COTA_ADMIT_REQUEST_BYTES &&
           frame.payload[4] == action);
    memcpy(payload, frame.payload, frame.payload_length);
    memcpy(payload, "CAR1", 4U);
    payload[5] = state;
    if (state == 2U) {
        memcpy(payload + 80U, payload + 40U, 4U);
        memset(payload + 88U, 0xC3, 64U);
    }
    frame.flags = 1U;
    frame.payload = payload;
    frame.payload_length = sizeof(payload);
    const size_t n =
        s3_cota_auth_encode(&frame, f->peer_tx_key, S3_COTA_AUTH_U5_TO_S3, wire, sizeof(wire));
    assert(n != 0U && companion_s3_cota_session_owner_receive(&f->owner, wire, n));
}
static void reply(fixture_t *f) {
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    companion_s3_cota_frame_t frame;
    assert(companion_s3_cota_decode(f->wire, f->n, &frame));
    frame.flags = 1;
    if (frame.operation == 18) {
        frame.payload = (const uint8_t *)"CPR1";
        frame.payload_length = 4;
    }
    size_t n;
    if (f->owner.authenticated) {
        s3_cota_auth_frame_t authenticated;
        assert(s3_cota_auth_decode(f->wire, f->n, f->peer_rx_key, S3_COTA_AUTH_S3_TO_U5,
                                   f->peer_session, &authenticated));
        authenticated.flags = frame.flags;
        authenticated.payload = frame.payload;
        authenticated.payload_length = frame.payload_length;
        n = s3_cota_auth_encode(&authenticated, f->peer_tx_key, S3_COTA_AUTH_U5_TO_S3, wire,
                                sizeof(wire));
    } else {
        n = companion_s3_cota_encode(&frame, wire, sizeof(wire));
    }
    assert(companion_s3_cota_session_owner_receive(&f->owner, wire, n));
}
static void authenticated_probe(void) {
    fixture_t f;
    uint8_t request[56], session[16], wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t n;
    setup_pair(&f, 0U, true);
    memcpy(session, f.owner.session, sizeof(session));
    assert(poll(&f, 1000U) == COMPANION_S3_COTA_PROBE_SENT && f.n == sizeof(request));
    memcpy(request, f.wire, sizeof(request));
    assert(poll(&f, 2000U) == COMPANION_S3_COTA_PROBE_IDLE);
    assert(f.n == sizeof(request) && memcmp(request, f.wire, sizeof(request)) == 0);
    reply(&f);
    assert(poll(&f, 2020U) == COMPANION_S3_COTA_PROBE_VERIFIED);
    assert(memcmp(session, f.owner.session, sizeof(session)) == 0);
    reply(&f); /* Exact authenticated retry is harmless. */
    assert(poll(&f, 3020U) == COMPANION_S3_COTA_PROBE_SENT);
    reply(&f);
    assert(poll(&f, 3040U) == COMPANION_S3_COTA_PROBE_IDLE);
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_ESTABLISHED);
    assert(companion_s3_cota_session_owner_request(&f.owner, 3U, 7U, NULL, 0U, 5000U));
    reply(&f);
    assert(poll(&f, 4050U) == COMPANION_S3_COTA_PROBE_IDLE);
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_RESPONSE_READY);
    assert(companion_s3_cota_session_owner_take_response(&f.owner, wire, sizeof(wire), &n));
    assert(poll(&f, 4070U) == COMPANION_S3_COTA_PROBE_SENT);
    reply(&f);
    (void)poll(&f, 4090U);
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_ESTABLISHED);
    assert(poll(&f, 5090U) == COMPANION_S3_COTA_PROBE_SENT);
    /* A structurally valid legacy reply cannot replace a paired response. */
    companion_s3_cota_frame_t frame;
    assert(companion_s3_cota_decode(f.wire, f.n, &frame));
    frame.flags = 1U;
    frame.payload = (const uint8_t *)"CPR1";
    n = companion_s3_cota_encode(&frame, wire, sizeof(wire));
    assert(n == 40U && !companion_s3_cota_session_owner_receive(&f.owner, wire, n));
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_RECOVERY);
}
static void authenticated_admission_defers_probe(void) {
    fixture_t f;
    companion_s3_cota_admit_owner_t admit;
    setup_pair(&f, 0U, true);
    assert(poll(&f, 1000U) == COMPANION_S3_COTA_PROBE_SENT);
    reply(&f);
    f.now = 1020U;
    /* Deferral must still drain a response for a probe sent before the guard. */
    assert(companion_s3_cota_probe_poll(&f.probe, &f.owner, false) ==
           COMPANION_S3_COTA_PROBE_VERIFIED);

    const companion_s3_cota_admit_owner_config_t config = {
        .session = &f.owner,
        .select = select_admission,
        .result = accept_admission,
        .abort = unexpected_admission_abort,
        .timeout_ms = COMPANION_S3_COTA_ADMIT_RESPONSE_TIMEOUT_MS,
    };
    assert(companion_s3_cota_admit_owner_init(&admit, &config));
    f.now = 1300U;
    assert(companion_s3_cota_admit_owner_start(&admit));
    assert(companion_s3_cota_admit_owner_active(&admit));
    admission_reply(&f, 1U, 1U);
    assert(companion_s3_cota_admit_owner_poll(&admit));
    assert(companion_s3_cota_admit_owner_state(&admit) == COMPANION_S3_COTA_ADMIT_CHECKING);

    f.now = 2020U; /* Probe is due while the next ADMIT query is not. */
    const unsigned after_start = f.sends;
    assert(companion_s3_cota_admit_owner_poll(&admit));
    assert(companion_s3_cota_probe_poll(&f.probe, &f.owner,
                                        !companion_s3_cota_admit_owner_active(&admit)) ==
           COMPANION_S3_COTA_PROBE_IDLE);
    assert(f.sends == after_start && f.owner.state == COMPANION_S3_COTA_SESSION_ESTABLISHED);

    f.now = 2300U;
    assert(companion_s3_cota_admit_owner_poll(&admit) && f.sends == after_start + 1U);
    admission_reply(&f, 2U, 2U);
    assert(companion_s3_cota_admit_owner_poll(&admit));
    assert(companion_s3_cota_admit_owner_state(&admit) == COMPANION_S3_COTA_ADMIT_VERIFIED);
    assert(companion_s3_cota_probe_poll(&f.probe, &f.owner,
                                        !companion_s3_cota_admit_owner_active(&admit)) ==
           COMPANION_S3_COTA_PROBE_SENT);
    reply(&f);
    assert(poll(&f, 2320U) == COMPANION_S3_COTA_PROBE_IDLE);
    assert(f.owner.authenticated && f.owner.state == COMPANION_S3_COTA_SESSION_ESTABLISHED);
}
static void stable_retry(void) {
    fixture_t f;
    setup(&f, 0);
    uint8_t session[16], request[40];
    memcpy(session, f.owner.session, 16);
    assert(poll(&f, 999) == COMPANION_S3_COTA_PROBE_IDLE);
    assert(poll(&f, 1000) == COMPANION_S3_COTA_PROBE_SENT && f.n == 40);
    memcpy(request, f.wire, 40);
    assert(poll(&f, 2000) == COMPANION_S3_COTA_PROBE_IDLE && f.sends == 3);
    assert(memcmp(request, f.wire, 40) == 0);
    reply(&f);
    assert(poll(&f, 2020) == COMPANION_S3_COTA_PROBE_VERIFIED);
    assert(memcmp(session, f.owner.session, 16) == 0 && !f.probe.pending);
    /* Duplicate cached reply does not move the next-probe deadline. */
    reply(&f);
    assert(poll(&f, 2800) == COMPANION_S3_COTA_PROBE_IDLE);
    assert(poll(&f, 3020) == COMPANION_S3_COTA_PROBE_SENT);
    reply(&f);
    (void)poll(&f, 3040);
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_ESTABLISHED);
}
static void lost_and_business(void) {
    fixture_t f;
    setup(&f, 0);
    for (uint32_t now = 1000; now <= 5000; now += 1000)
        (void)poll(&f, now);
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_RECOVERY && f.sends == 5 && !f.probe.armed);
    setup(&f, 0);
    assert(companion_s3_cota_session_owner_request(&f.owner, 3, 7, NULL, 0, 5000));
    (void)poll(&f, 1000);
    assert(!f.probe.pending && f.sends == 2);
    reply(&f);
    (void)poll(&f, 1020);
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_RESPONSE_READY && !f.probe.pending);
    uint8_t wire[548];
    size_t n;
    assert(companion_s3_cota_session_owner_take_response(&f.owner, wire, sizeof(wire), &n));
    assert(poll(&f, 1040) == COMPANION_S3_COTA_PROBE_SENT);
}
static void faults_and_wrap(void) {
    fixture_t f;
    setup(&f, UINT32_MAX - 500);
    assert(poll(&f, 499) == COMPANION_S3_COTA_PROBE_SENT);
    reply(&f);
    assert(poll(&f, 519) == COMPANION_S3_COTA_PROBE_VERIFIED);
    assert(poll(&f, 518) == COMPANION_S3_COTA_PROBE_RECOVERY);
    setup(&f, 0);
    f.fail_clock = true;
    assert(poll(&f, 20) == COMPANION_S3_COTA_PROBE_RECOVERY);
    setup(&f, 0);
    f.fail_send = true;
    assert(poll(&f, 1000) == COMPANION_S3_COTA_PROBE_RECOVERY);
    setup(&f, 0);
    (void)poll(&f, 1000);
    reply(&f);
    f.owner.response[32] = 'X';
    assert(poll(&f, 1020) == COMPANION_S3_COTA_PROBE_RECOVERY);
    setup(&f, 0);
    (void)poll(&f, 1000);
    companion_s3_cota_frame_t frame;
    uint8_t wire[548];
    assert(companion_s3_cota_decode(f.wire, f.n, &frame));
    frame.flags = 1;
    frame.payload = (const uint8_t *)"CPR1";
    frame.sequence++;
    size_t n = companion_s3_cota_encode(&frame, wire, sizeof(wire));
    assert(!companion_s3_cota_session_owner_receive(&f.owner, wire, n));
    assert(f.owner.state == COMPANION_S3_COTA_SESSION_RECOVERY);
}
int main(void) {
    authenticated_probe();
    authenticated_admission_defers_probe();
    stable_retry();
    lost_and_business();
    faults_and_wrap();
    printf("S3 probe: authenticated ADMIT arbitration, retry/freshness, business isolation, "
           "timeout/clock/fault PASS; state=%zu "
           "bytes\n",
           sizeof(companion_s3_cota_probe_t));
    return 0;
}
