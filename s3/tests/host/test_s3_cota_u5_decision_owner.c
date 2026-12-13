#include "s3_cota_u5_decision_owner.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t now_ms;
    uint8_t sent[COMPANION_S3_COTA_FRAME_BYTES];
    size_t sent_length;
} fixture_t;

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static void put32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static bool entropy(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    memset(bytes, 0x31, length);
    return true;
}

static bool clock_now(void *context, uint32_t *now_ms) {
    *now_ms = ((fixture_t *)context)->now_ms;
    return true;
}

static bool derive(void *context, const uint8_t s3_nonce[16], const uint8_t u5_nonce[16],
                   uint8_t session[16]) {
    (void)context;
    (void)s3_nonce;
    (void)u5_nonce;
    memset(session, 0xa5, 16U);
    return true;
}

static bool send_frame(void *context, const uint8_t *wire, size_t length) {
    fixture_t *fixture = context;
    if (length > sizeof(fixture->sent)) {
        return false;
    }
    memcpy(fixture->sent, wire, length);
    fixture->sent_length = length;
    return true;
}

static bool establish(fixture_t *fixture, companion_s3_cota_session_owner_t *session) {
    const companion_s3_cota_session_config_t config = {
        .entropy = entropy,
        .clock = clock_now,
        .derive_session = derive,
        .send = send_frame,
        .context = fixture,
        .timeout_ms = 100U,
    };
    companion_s3_cota_frame_t hello;
    companion_s3_cota_frame_t response = {0};
    uint8_t payload[33] = {1U};
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    if (!companion_s3_cota_session_owner_init(session, &config) ||
        !companion_s3_cota_session_owner_begin(session) ||
        !companion_s3_cota_decode(fixture->sent, fixture->sent_length, &hello)) {
        return false;
    }
    memcpy(payload + 1U, hello.payload + 1U, 16U);
    memset(payload + 17U, 0x42, 16U);
    response.operation = COMPANION_S3_COTA_OP_HELLO;
    response.flags = 1U;
    response.sequence = hello.sequence;
    response.payload = payload;
    response.payload_length = sizeof(payload);
    length = companion_s3_cota_encode(&response, wire, sizeof(wire));
    return length != 0U && companion_s3_cota_session_owner_receive(session, wire, length);
}

static void decision_body(uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]) {
    static const size_t hash_offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    memset(body, 0, COMPANION_S3_COTA_DECISION_BODY_BYTES);
    memcpy(body, "CJD1", 4U);
    put32(body + 4U, 7U);
    put32(body + 8U, 9000U);
    put32(body + 76U, 3U);
    for (size_t index = 0U; index < sizeof(hash_offsets) / sizeof(hash_offsets[0]); ++index) {
        memset(body + hash_offsets[index], (int)(0x10U + index), 32U);
    }
    put32(body + 240U, 4U);
    put32(body + 244U, 6U);
    put32(body + 248U, 4U);
    put32(body + 252U, 6U);
    put32(body + 256U, 5U);
    put32(body + 260U, 7U);
}

static bool reply(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                  const uint8_t *payload, size_t payload_length, uint8_t flags) {
    companion_s3_cota_frame_t response;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    if (!companion_s3_cota_decode(fixture->sent, fixture->sent_length, &response)) {
        return false;
    }
    response.flags = flags;
    response.payload = payload;
    response.payload_length = payload_length;
    length = companion_s3_cota_encode(&response, wire, sizeof(wire));
    return length != 0U && companion_s3_cota_session_owner_receive(session, wire, length);
}

static companion_s3_cota_u5_snapshot_expected_t
expected_snapshot(const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                  const uint8_t digest[32]) {
    companion_s3_cota_u5_snapshot_expected_t expected = {
        .transaction = 7U,
        .trust_epoch = 3U,
        .rollback_floor = 4U,
        .source_counter = 4U,
        .candidate_counter = 5U,
        .phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE,
        .require_decision = true,
    };
    memcpy(expected.package_sha256, body + 12U, 32U);
    memcpy(expected.trust_sha256, body + 80U, 32U);
    memcpy(expected.source_sha256, body + 112U, 32U);
    memcpy(expected.candidate_sha256, body + 176U, 32U);
    memcpy(expected.decision_sha256, digest, 32U);
    memcpy(expected.hardware, "STM32U575", sizeof("STM32U575"));
    memcpy(expected.source_version, "1.0.0", sizeof("1.0.0"));
    memcpy(expected.candidate_version, "1.0.1", sizeof("1.0.1"));
    return expected;
}

static companion_s3_cota_snapshot_t
candidate_snapshot(const companion_s3_cota_u5_snapshot_expected_t *expected) {
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT,
        .trial_attempts = 1U,
        .candidate_running = true,
        .security_counter = expected->candidate_counter,
        .rollback_floor = expected->rollback_floor,
        .trust_epoch = expected->trust_epoch,
        .active_transaction = expected->transaction,
        .observed_timestamp_ms = 100U,
    };
    memcpy(snapshot.image_sha256, expected->candidate_sha256, 32U);
    memcpy(snapshot.trust_sha256, expected->trust_sha256, 32U);
    memcpy(snapshot.active_package_sha256, expected->package_sha256, 32U);
    memcpy(snapshot.durable_decision_sha256, expected->decision_sha256, 32U);
    memcpy(snapshot.hardware, expected->hardware, sizeof(snapshot.hardware));
    memcpy(snapshot.version, expected->candidate_version, sizeof(snapshot.version));
    return snapshot;
}

static void set_fresh_snapshot(companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
                               companion_s3_cota_session_owner_t *session,
                               const companion_s3_cota_u5_snapshot_expected_t *expected,
                               uint32_t received_at_ms) {
    memset(snapshot_owner, 0, sizeof(*snapshot_owner));
    snapshot_owner->session_owner = session;
    snapshot_owner->expected = *expected;
    snapshot_owner->snapshot = candidate_snapshot(expected);
    snapshot_owner->received_at_ms = received_at_ms;
    snapshot_owner->sequence = session->next_sequence;
    snapshot_owner->initialized = true;
    snapshot_owner->valid = true;
    (void)companion_s3_cota_session_owner_get_session(session, snapshot_owner->session);
}

static void test_exact_reply_requires_later_durable_snapshot(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_decision_owner_t owner;
    companion_s3_cota_u5_snapshot_owner_t snapshot_owner = {0};
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_frame_t request;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    decision_body(body);
    memset(digest, 0x55, sizeof(digest));
    expected = expected_snapshot(body, digest);
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_decision_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_decision_owner_start(&owner, body, digest, fixture.now_ms));
    CHECK(companion_s3_cota_decode(fixture.sent, fixture.sent_length, &request));
    CHECK(request.operation == COMPANION_S3_COTA_OP_DECIDE && request.flags == 0U &&
          request.transaction == 7U && request.payload_length == sizeof(body) &&
          memcmp(request.payload, body, sizeof(body)) == 0);
    CHECK(!companion_s3_cota_u5_decision_owner_response_verified(&owner, body, digest));
    CHECK(reply(&fixture, &session, digest, sizeof(digest), 1U));
    fixture.now_ms = 150U;
    CHECK(companion_s3_cota_u5_decision_owner_poll(&owner, fixture.now_ms));
    CHECK(companion_s3_cota_u5_decision_owner_response_verified(&owner, body, digest));
    CHECK(!companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                           &expected, fixture.now_ms));
    set_fresh_snapshot(&snapshot_owner, &session, &expected, 151U);
    fixture.now_ms = 152U;
    CHECK(companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                          &expected, fixture.now_ms));
    snapshot_owner.sequence = owner.sequence;
    CHECK(!companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                           &expected, fixture.now_ms));
    set_fresh_snapshot(&snapshot_owner, &session, &expected, 150U);
    fixture.now_ms = 150U;
    CHECK(companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                          &expected, fixture.now_ms));
    fixture.now_ms = 152U;
    snapshot_owner.snapshot.durable_decision_sha256[0U] ^= 1U;
    CHECK(!companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                           &expected, fixture.now_ms));
    set_fresh_snapshot(&snapshot_owner, &session, &expected, 149U);
    CHECK(!companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                           &expected, fixture.now_ms));
    set_fresh_snapshot(&snapshot_owner, &session, &expected, 151U);
    CHECK(!companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                           &expected, 2152U));
    expected.candidate_counter++;
    CHECK(!companion_s3_cota_u5_decision_owner_peer_proven(&owner, body, digest, &snapshot_owner,
                                                           &expected, fixture.now_ms));
}

static void test_error_retry_and_bad_digest(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_decision_owner_t owner;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    const uint8_t error[2] = {4U, 0U};
    decision_body(body);
    memset(digest, 0x55, sizeof(digest));
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_decision_owner_init(&owner, &session, 100U));
    CHECK(!companion_s3_cota_u5_decision_owner_start(&owner, NULL, digest, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_decision_owner_start(&owner, body, NULL, fixture.now_ms));
    CHECK(companion_s3_cota_u5_decision_owner_start(&owner, body, digest, fixture.now_ms));
    CHECK(reply(&fixture, &session, error, sizeof(error), 3U));
    CHECK(companion_s3_cota_u5_decision_owner_poll(&owner, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_decision_owner_response_verified(&owner, body, digest));
    fixture.now_ms = 1099U;
    CHECK(!companion_s3_cota_u5_decision_owner_start(&owner, body, digest, fixture.now_ms));
    fixture.now_ms = 1100U;
    CHECK(companion_s3_cota_u5_decision_owner_start(&owner, body, digest, fixture.now_ms));
    digest[0U] ^= 1U;
    CHECK(reply(&fixture, &session, digest, sizeof(digest), 1U));
    CHECK(!companion_s3_cota_u5_decision_owner_poll(&owner, fixture.now_ms));
    CHECK(companion_s3_cota_session_owner_needs_recovery(&session));
    CHECK(!companion_s3_cota_u5_decision_owner_response_verified(&owner, body, digest));
}

static void test_changed_body_and_session_loss_fail_closed(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_decision_owner_t owner;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t changed[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    const uint8_t error[2] = {2U, 0U};
    decision_body(body);
    memcpy(changed, body, sizeof(changed));
    changed[12U] ^= 1U;
    memset(digest, 0x55, sizeof(digest));
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_decision_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_decision_owner_start(&owner, body, digest, fixture.now_ms));
    CHECK(reply(&fixture, &session, error, sizeof(error), 3U));
    CHECK(companion_s3_cota_u5_decision_owner_poll(&owner, fixture.now_ms));
    fixture.now_ms = 1100U;
    CHECK(!companion_s3_cota_u5_decision_owner_start(&owner, changed, digest, fixture.now_ms));
    CHECK(!owner.requested && !owner.pending && !owner.acknowledged);
    CHECK(companion_s3_cota_u5_decision_owner_start(&owner, body, digest, fixture.now_ms));
    companion_s3_cota_session_owner_invalidate(&session);
    CHECK(!companion_s3_cota_u5_decision_owner_poll(&owner, fixture.now_ms));
    CHECK(!owner.requested && !owner.pending && !owner.acknowledged);
}

int main(void) {
    test_exact_reply_requires_later_durable_snapshot();
    test_error_retry_and_bad_digest();
    test_changed_body_and_session_loss_fail_closed();
    if (failures != 0) {
        fprintf(stderr, "S3 U5 DECIDE owner: %d failures\n", failures);
        return 1;
    }
    puts("S3 U5 DECIDE owner: 3 groups PASS");
    return 0;
}
