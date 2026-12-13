#include "s3_cota_u5_rollback_owner.h"
#include "s3_cota_u5_health_owner.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, failures;
#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value);                                    \
        }                                                                                          \
    } while (0)

typedef struct {
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_rollback_owner_t owner;
    companion_s3_cota_u5_trial_identity_t identity;
    uint32_t now;
    uint8_t nonce, wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    unsigned sends;
    bool send_ok;
} fixture_t;

static bool entropy(void *context, uint8_t *bytes, size_t length) {
    fixture_t *fixture = context;
    memset(bytes, ++fixture->nonce, length);
    return true;
}
static bool clock_ms(void *context, uint32_t *now) {
    *now = ((const fixture_t *)context)->now;
    return true;
}
static bool derive(void *context, const uint8_t s3[16], const uint8_t u5[16], uint8_t session[16]) {
    (void)context;
    for (unsigned index = 0U; index < 16U; ++index) {
        session[index] = s3[index] ^ u5[index];
    }
    return true;
}
static bool send_wire(void *context, const uint8_t *wire, size_t length) {
    fixture_t *fixture = context;
    memcpy(fixture->wire, wire, length);
    fixture->length = length;
    ++fixture->sends;
    return fixture->send_ok;
}
static bool reply(fixture_t *fixture, uint8_t flags, const uint8_t *payload, size_t length) {
    companion_s3_cota_frame_t frame;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    CHECK(companion_s3_cota_decode(fixture->wire, fixture->length, &frame));
    frame.flags = flags;
    frame.payload = payload;
    frame.payload_length = (uint16_t)length;
    const size_t count = companion_s3_cota_encode(&frame, wire, sizeof(wire));
    CHECK(count != 0U);
    return companion_s3_cota_session_owner_receive(&fixture->session, wire, count);
}
static void establish(fixture_t *fixture) {
    CHECK(companion_s3_cota_session_owner_begin(&fixture->session));
    uint8_t payload[33] = {1U};
    memcpy(payload + 1U, fixture->session.s3_nonce, 16U);
    memset(payload + 17U, 0x80, 16U);
    CHECK(reply(fixture, 1U, payload, sizeof(payload)));
    CHECK(companion_s3_cota_session_owner_state(&fixture->session) ==
          COMPANION_S3_COTA_SESSION_ESTABLISHED);
}
static void init(fixture_t *fixture) {
    memset(fixture, 0, sizeof(*fixture));
    fixture->send_ok = true;
    fixture->now = 100U;
    fixture->identity.image_bytes = 4096U;
    fixture->identity.security_counter = 21U;
    memset(fixture->identity.manifest_sha256, 0x11, 32U);
    memset(fixture->identity.admission_sha256, 0x22, 32U);
    memset(fixture->identity.image_sha256, 0x33, 32U);
    const companion_s3_cota_session_config_t config = {.entropy = entropy,
                                                       .clock = clock_ms,
                                                       .derive_session = derive,
                                                       .send = send_wire,
                                                       .context = fixture,
                                                       .timeout_ms = 1000U};
    CHECK(companion_s3_cota_session_owner_init(&fixture->session, &config));
    CHECK(companion_s3_cota_u5_rollback_owner_init(&fixture->owner, &fixture->session, 1000U));
    establish(fixture);
}
static bool start(fixture_t *fixture) {
    return companion_s3_cota_u5_rollback_owner_start(&fixture->owner, 7U, &fixture->identity,
                                                     fixture->now);
}
static void success_payload(const fixture_t *fixture, uint8_t state, uint8_t payload[48]) {
    memset(payload, 0, 48U);
    memcpy(payload, "CRR1", 4U);
    payload[4] = state;
    payload[5] = state == 1U ? 1U : 0U;
    payload[6] = 3U;
    payload[9] = payload[13] = 0x10U;
    memcpy(payload + 16U, fixture->identity.image_sha256, 32U);
}
static void test_ordering(void) {
    fixture_t fixture;
    init(&fixture);
    CHECK(!companion_s3_cota_u5_rollback_owner_source_allowed(&fixture.owner, 0U, 1U));
    CHECK(start(&fixture));
    companion_s3_cota_frame_t request;
    CHECK(companion_s3_cota_decode(fixture.wire, fixture.length, &request));
    CHECK(request.operation == 12U && request.transaction == 7U && request.payload_length == 112U);
    CHECK(memcmp(request.payload, "CIR1", 4U) == 0 && request.payload[4] == 1U &&
          request.payload[5] == 1U && request.payload[6] == 0U && request.payload[7] == 0U);
    CHECK(request.payload[8] == 0U && request.payload[9] == 0x10U && request.payload[12] == 21U);
    CHECK(memcmp(request.payload + 16U, fixture.identity.manifest_sha256, 32U) == 0);
    CHECK(memcmp(request.payload + 48U, fixture.identity.admission_sha256, 32U) == 0);
    CHECK(memcmp(request.payload + 80U, fixture.identity.image_sha256, 32U) == 0);
    CHECK(!companion_s3_cota_u5_rollback_owner_source_allowed(&fixture.owner, 5U, 6U));
    CHECK(!start(&fixture));
    uint8_t original[COMPANION_S3_COTA_FRAME_BYTES];
    const size_t original_length = fixture.length;
    memcpy(original, fixture.wire, original_length);
    fixture.now += 1000U;
    CHECK(companion_s3_cota_session_owner_poll(&fixture.session));
    CHECK(fixture.length == original_length &&
          memcmp(original, fixture.wire, original_length) == 0);
    const uint8_t busy[2] = {4U, 0U};
    CHECK(reply(&fixture, 3U, busy, sizeof(busy)));
    CHECK(companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
    CHECK(fixture.owner.error == 4U && !fixture.owner.pending && !fixture.owner.faulted);
    fixture.now += 1000U;
    const uint32_t sequence = fixture.owner.sequence;
    CHECK(start(&fixture) && fixture.owner.sequence == sequence + 1U);
    uint8_t payload[48];
    success_payload(&fixture, 1U, payload);
    CHECK(reply(&fixture, 1U, payload, sizeof(payload)));
    CHECK(companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
    CHECK(fixture.owner.response_state == 1U);
    CHECK(!companion_s3_cota_u5_rollback_owner_source_allowed(&fixture.owner, 5U, 6U));
    CHECK(!start(&fixture));
    CHECK(!companion_s3_cota_u5_rollback_owner_reconnect_due(&fixture.owner, fixture.now + 3999U));
    CHECK(companion_s3_cota_u5_rollback_owner_reconnect_due(&fixture.owner, fixture.now + 4000U));
    companion_s3_cota_session_owner_invalidate(&fixture.session);
    CHECK(!companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
    CHECK(!fixture.owner.pending && fixture.owner.bound);
    CHECK(!companion_s3_cota_u5_rollback_owner_source_allowed(&fixture.owner, 5U, 6U));
    establish(&fixture);
    CHECK(companion_s3_cota_u5_rollback_owner_source_allowed(&fixture.owner, 2U, 3U));
    CHECK(!companion_s3_cota_u5_rollback_owner_reconnect_due(&fixture.owner, fixture.now + 8000U));
    CHECK(start(&fixture));
    success_payload(&fixture, 2U, payload);
    CHECK(reply(&fixture, 1U, payload, sizeof(payload)));
    CHECK(companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
    CHECK(!companion_s3_cota_u5_rollback_owner_source_allowed(
        &fixture.owner, fixture.owner.sequence, fixture.owner.sequence + 1U));
    CHECK(companion_s3_cota_u5_rollback_owner_source_allowed(
        &fixture.owner, fixture.owner.sequence + 1U, fixture.owner.sequence + 2U));
    fixture.identity.image_sha256[0] ^= 1U;
    CHECK(!start(&fixture) && fixture.owner.faulted);
}
static void test_response_boundaries(void) {
    for (unsigned mutation = 0U; mutation < 11U; ++mutation) {
        fixture_t fixture;
        init(&fixture);
        CHECK(start(&fixture));
        uint8_t payload[49];
        success_payload(&fixture, 1U, payload);
        size_t length = 48U;
        const unsigned offsets[] = {0U, 4U, 5U, 6U, 7U, 8U, 12U, 16U};
        if (mutation < 8U) {
            payload[offsets[mutation]] ^= 4U;
        } else if (mutation == 8U) {
            length = 47U;
        } else if (mutation == 9U) {
            length = 49U;
            payload[48] = 0U;
        } else {
            payload[4] = 2U;
        }
        CHECK(reply(&fixture, 1U, payload, length));
        CHECK(!companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
        CHECK(fixture.owner.faulted && !fixture.owner.pending);
        CHECK(companion_s3_cota_session_owner_needs_recovery(&fixture.session));
        CHECK(!companion_s3_cota_u5_rollback_owner_source_allowed(&fixture.owner, 5U, 6U));
    }
    for (unsigned error = 0U; error <= 13U; ++error) {
        fixture_t fixture;
        init(&fixture);
        CHECK(start(&fixture));
        const uint8_t payload[2] = {(uint8_t)error, 0U};
        CHECK(reply(&fixture, 3U, payload, sizeof(payload)));
        const bool retryable = error == 3U || error == 4U || error == 5U || error == 6U;
        CHECK(companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now) == retryable);
        CHECK(fixture.owner.faulted != retryable);
        CHECK(!start(&fixture));
        fixture.now += 1000U;
        CHECK(start(&fixture) == retryable);
    }
}
static void test_loss_and_identity(void) {
    fixture_t fixture;
    init(&fixture);
    CHECK(!companion_s3_cota_u5_rollback_owner_init(NULL, &fixture.session, 1U));
    CHECK(!companion_s3_cota_u5_rollback_owner_init(&fixture.owner, NULL, 1U));
    CHECK(!companion_s3_cota_u5_rollback_owner_init(&fixture.owner, &fixture.session, 0U));
    CHECK(!companion_s3_cota_u5_rollback_owner_init(&fixture.owner, &fixture.session, INT32_MAX));
    CHECK(!companion_s3_cota_u5_rollback_owner_start(&fixture.owner, 0U, &fixture.identity, 1U));
    fixture.identity.image_bytes = 0U;
    CHECK(!start(&fixture));
    fixture.identity.image_bytes = 4096U;
    CHECK(start(&fixture));
    for (unsigned attempt = 0U; attempt < 4U; ++attempt) {
        fixture.now += 1000U;
        (void)companion_s3_cota_session_owner_poll(&fixture.session);
    }
    CHECK(companion_s3_cota_session_owner_needs_recovery(&fixture.session));
    CHECK(!companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
    CHECK(!fixture.owner.pending && !fixture.owner.faulted);
    establish(&fixture);
    CHECK(start(&fixture));
    fixture.send_ok = false;
    fixture.now += 1000U;
    CHECK(!companion_s3_cota_session_owner_poll(&fixture.session));
    CHECK(!companion_s3_cota_u5_rollback_owner_poll(&fixture.owner, fixture.now));
    fixture.send_ok = true;
    establish(&fixture);
    fixture.identity.admission_sha256[0] ^= 1U;
    CHECK(!start(&fixture) && fixture.owner.faulted);
}

static companion_s3_cota_u5_snapshot_owner_t target_snapshot;
static companion_s3_cota_u5_health_owner_t cota_u5_health_owner;
static companion_s3_cota_u5_snapshot_expected_t target_expected;
static bool cota_u5_health_expected(companion_s3_cota_u5_health_expected_t *expected) {
    *expected = (companion_s3_cota_u5_health_expected_t){
        .transaction = target_expected.transaction,
        .phase = target_expected.phase,
        .rollback_floor = target_expected.rollback_floor,
        .security_counter = target_expected.phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE
                                ? target_expected.source_counter
                                : target_expected.candidate_counter};
    memcpy(expected->package_sha256, target_expected.package_sha256, 32U);
    memcpy(expected->image_sha256,
           target_expected.phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE
               ? target_expected.source_sha256
               : target_expected.candidate_sha256,
           32U);
    memcpy(expected->decision_sha256, target_expected.decision_sha256, 32U);
    return true;
}
static bool cota_u5_snapshot_fresh(uint32_t now, companion_s3_cota_snapshot_t *snapshot,
                                   uint32_t *at) {
    return companion_s3_cota_u5_snapshot_owner_fresh(&target_snapshot, &target_expected, now,
                                                     snapshot, at);
}
#include "cota_u5_source_health_fresh.inc"
#include "cota_u5_candidate_health_fresh.inc"

static void put32(uint8_t *bytes, uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (index * 8U));
    }
}

static void test_actual_peer_proof(void) {
    for (unsigned candidate = 0U; candidate < 2U; ++candidate) {
        fixture_t fixture;
        init(&fixture);
        CHECK(companion_s3_cota_u5_snapshot_owner_init(&target_snapshot, &fixture.session, 1000U));
        CHECK(
            companion_s3_cota_u5_health_owner_init(&cota_u5_health_owner, &fixture.session, 1000U));
        target_expected = (companion_s3_cota_u5_snapshot_expected_t){
            .transaction = 7U,
            .trust_epoch = 1U,
            .rollback_floor = 20U,
            .source_counter = 20U,
            .candidate_counter = 21U,
            .phase = candidate != 0U ? COMPANION_S3_COTA_U5_EXPECT_CANDIDATE
                                     : COMPANION_S3_COTA_U5_EXPECT_SOURCE,
            .hardware = "u5",
            .source_version = "source",
            .candidate_version = "candidate"};
        memset(target_expected.package_sha256, 0x11, 32U);
        memset(target_expected.trust_sha256, 0x22, 32U);
        memset(target_expected.source_sha256, 0x33, 32U);
        memset(target_expected.candidate_sha256, 0x44, 32U);
        memset(target_expected.decision_sha256, 0x55, 32U);
        CHECK(companion_s3_cota_u5_snapshot_owner_start(&target_snapshot, &target_expected,
                                                        fixture.now));
        companion_s3_cota_snapshot_t snapshot = {
            .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                     COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                     COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                     (candidate != 0U ? COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING
                                      : COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED),
            .candidate_running = candidate != 0U,
            .trial_attempts = (uint8_t)candidate,
            .security_counter = candidate != 0U ? 21U : 20U,
            .rollback_floor = 20U,
            .trust_epoch = 1U,
            .active_transaction = 7U,
            .observed_timestamp_ms = fixture.now,
            .hardware = "u5"};
        strcpy(snapshot.version, candidate != 0U ? "candidate" : "source");
        memcpy(snapshot.image_sha256,
               candidate != 0U ? target_expected.candidate_sha256 : target_expected.source_sha256,
               32U);
        memcpy(snapshot.trust_sha256, target_expected.trust_sha256, 32U);
        memcpy(snapshot.active_package_sha256, target_expected.package_sha256, 32U);
        uint8_t payload[COMPANION_S3_COTA_SNAPSHOT_BYTES];
        size_t length = 0U;
        CHECK(companion_s3_cota_snapshot_encode(&snapshot, payload, sizeof(payload), &length));
        CHECK(reply(&fixture, 1U, payload, length));
        CHECK(companion_s3_cota_u5_snapshot_owner_poll(&target_snapshot, &target_expected,
                                                       fixture.now));
        CHECK(target_snapshot.valid);
        companion_s3_cota_u5_health_expected_t health_expected;
        CHECK(cota_u5_health_expected(&health_expected));
        CHECK(companion_s3_cota_u5_health_owner_start(&cota_u5_health_owner, &health_expected,
                                                      fixture.now));
        uint8_t health_payload[COMPANION_S3_COTA_U5_HEALTH_BYTES] = {0};
        memcpy(health_payload, "CHU1", 4U);
        health_payload[4] = COMPANION_S3_COTA_U5_HEALTH_SCHEMA;
        put32(health_payload + 8U, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
        put32(health_payload + 12U, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
        put32(health_payload + 16U, fixture.now);
        put32(health_payload + 20U, snapshot.security_counter);
        put32(health_payload + 24U, 20U);
        memcpy(health_payload + 28U, target_expected.package_sha256, 32U);
        memcpy(health_payload + 60U, snapshot.image_sha256, 32U);
        CHECK(reply(&fixture, 1U, health_payload, sizeof(health_payload)));
        CHECK(companion_s3_cota_u5_health_owner_poll(&cota_u5_health_owner, &health_expected,
                                                     fixture.now));
        companion_s3_cota_u5_health_t health;
        CHECK(cota_u5_source_health_fresh(fixture.now, &health) == (candidate == 0U));
        CHECK(cota_u5_candidate_health_fresh(fixture.now, &health) == (candidate != 0U));
        CHECK(!cota_u5_source_health_fresh(fixture.now + 2001U, &health));
        CHECK(!cota_u5_candidate_health_fresh(fixture.now + 2001U, &health));
        target_snapshot.snapshot.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
        memcpy(target_snapshot.snapshot.durable_decision_sha256, target_expected.decision_sha256,
               32U);
        CHECK(!cota_u5_source_health_fresh(fixture.now, &health));
        CHECK(!cota_u5_candidate_health_fresh(fixture.now, &health));
        target_snapshot.snapshot.flags &=
            (uint16_t)~COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
        memset(target_snapshot.snapshot.durable_decision_sha256, 0, 32U);
        cota_u5_health_owner.health.image_sha256[0] ^= 1U;
        CHECK(!cota_u5_source_health_fresh(fixture.now, &health));
        CHECK(!cota_u5_candidate_health_fresh(fixture.now, &health));
        cota_u5_health_owner.health.image_sha256[0] ^= 1U;
        companion_s3_cota_session_owner_invalidate(&fixture.session);
        establish(&fixture);
        CHECK(!cota_u5_source_health_fresh(fixture.now, &health));
        CHECK(!cota_u5_candidate_health_fresh(fixture.now, &health));
    }
}
int main(void) {
    test_ordering();
    test_response_boundaries();
    test_loss_and_identity();
    test_actual_peer_proof();
    printf("U5 rollback owner: %u checks, %u failures\n", checks, failures);
    return failures == 0U ? 0 : 1;
}
