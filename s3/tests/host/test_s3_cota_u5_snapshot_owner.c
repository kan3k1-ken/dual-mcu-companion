#include "s3_cota_u5_snapshot_owner.h"
#include "cota_successor_binding.h"

#include <stdio.h>
#include <string.h>

static uint32_t fixture_epoch = 3U;

typedef struct {
    uint32_t now_ms;
    uint8_t sent[COMPANION_S3_COTA_FRAME_BYTES];
    size_t sent_length;
    unsigned sends;
} fixture_t;

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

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
    fixture->sends++;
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

static companion_s3_cota_u5_snapshot_expected_t expected_state(void) {
    companion_s3_cota_u5_snapshot_expected_t expected = {
        .transaction = 0x11223344U,
        .trust_epoch = fixture_epoch,
        .rollback_floor = 4U,
        .source_counter = 5U,
        .candidate_counter = 6U,
        .hardware = "STM32U575",
        .source_version = "1.0.0+8",
        .candidate_version = "1.0.1+0",
        .phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE,
    };
    memset(expected.package_sha256, 0x11, 32U);
    memset(expected.trust_sha256, 0x22, 32U);
    memset(expected.source_sha256, 0x33, 32U);
    memset(expected.candidate_sha256, 0x44, 32U);
    memset(expected.decision_sha256, 0x55, 32U);
    return expected;
}

static companion_s3_cota_u5_snapshot_expected_t preflight_expected(void) {
    companion_s3_cota_u5_snapshot_expected_t expected = {
        .trust_epoch = fixture_epoch,
        .hardware = "STM32U575",
        .phase = COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE,
    };
    memset(expected.trust_sha256, 0x22, sizeof(expected.trust_sha256));
    return expected;
}

static companion_s3_cota_snapshot_t
preflight_snapshot(const companion_s3_cota_u5_snapshot_expected_t *expected) {
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
        .boot_slot = 0U,
        .security_counter = 5U,
        .rollback_floor = 4U,
        .trust_epoch = expected->trust_epoch,
        .observed_timestamp_ms = 12345U,
        .hardware = "STM32U575",
        .version = "1.0.0+8",
    };
    memset(snapshot.image_sha256, 0x33, sizeof(snapshot.image_sha256));
    memcpy(snapshot.trust_sha256, expected->trust_sha256, sizeof(snapshot.trust_sha256));
    return snapshot;
}

static companion_s3_cota_snapshot_t
snapshot_for(const companion_s3_cota_u5_snapshot_expected_t *expected) {
    const bool candidate = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                 (candidate ? COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING
                            : COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED),
        .boot_slot = 0U,
        .trial_attempts = candidate ? 1U : 0U,
        .candidate_running = candidate,
        .security_counter = candidate ? expected->candidate_counter : expected->source_counter,
        .rollback_floor = expected->rollback_floor,
        .trust_epoch = expected->trust_epoch,
        .active_transaction = expected->transaction,
        .observed_timestamp_ms = 12345U,
    };
    memcpy(snapshot.image_sha256, candidate ? expected->candidate_sha256 : expected->source_sha256,
           32U);
    memcpy(snapshot.trust_sha256, expected->trust_sha256, 32U);
    memcpy(snapshot.active_package_sha256, expected->package_sha256, 32U);
    memcpy(snapshot.hardware, expected->hardware, strlen(expected->hardware));
    memcpy(snapshot.version, candidate ? expected->candidate_version : expected->source_version,
           strlen(candidate ? expected->candidate_version : expected->source_version));
    if (expected->require_decision) {
        snapshot.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
        memcpy(snapshot.durable_decision_sha256, expected->decision_sha256, 32U);
    }
    return snapshot;
}

static bool reply_with_prefix(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                              const companion_s3_cota_snapshot_t *snapshot, uint8_t error,
                              uint16_t version, bool predecessor) {
    companion_s3_cota_frame_t response;
    uint8_t payload[COMPANION_S3_COTA_SNAPSHOT_BYTES +
                    COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES];
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t payload_length = 0U;
    size_t length;
    const size_t prefix = predecessor ? COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES : 0U;
    if (error != 0U) {
        payload[0] = error;
        payload[1] = 0U;
        payload_length = 2U;
    } else if (!companion_s3_cota_snapshot_encode(snapshot, payload + prefix, sizeof(payload) - prefix,
                                                  &payload_length)) {
        return false;
    } else {
        if (predecessor) {
            memcpy(payload, COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER, prefix);
        }
        payload[prefix + 4U] = (uint8_t)version;
        payload[prefix + 5U] = (uint8_t)(version >> 8U);
        payload_length += prefix;
    }
    if (session->authenticated) {
        s3_cota_auth_frame_t frame;
        if (!s3_cota_auth_decode(fixture->sent, fixture->sent_length, session->auth_tx_key,
                                 S3_COTA_AUTH_S3_TO_U5, session->session, &frame)) {
            return false;
        }
        frame.flags = error != 0U ? 3U : 1U;
        frame.payload = payload;
        frame.payload_length = payload_length;
        length = s3_cota_auth_encode(&frame, session->auth_rx_key, S3_COTA_AUTH_U5_TO_S3, wire,
                                     sizeof(wire));
    } else {
        if (!companion_s3_cota_decode(fixture->sent, fixture->sent_length, &response)) {
            return false;
        }
        response.flags = error != 0U ? 3U : 1U;
        response.payload = payload;
        response.payload_length = payload_length;
        length = companion_s3_cota_encode(&response, wire, sizeof(wire));
    }
    return length != 0U && companion_s3_cota_session_owner_receive(session, wire, length);
}

static bool reply_version(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                          const companion_s3_cota_snapshot_t *snapshot, uint8_t error,
                          uint16_t version) {
    return reply_with_prefix(fixture, session, snapshot, error, version, false);
}

static bool reply(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                  const companion_s3_cota_snapshot_t *snapshot, uint8_t error) {
    return reply_version(fixture, session, snapshot, error, COMPANION_S3_COTA_SNAPSHOT_VERSION);
}

static void reject_preflight_snapshot(fixture_t *fixture,
                                      companion_s3_cota_session_owner_t *session,
                                      companion_s3_cota_u5_snapshot_owner_t *owner,
                                      const companion_s3_cota_u5_snapshot_expected_t *expected,
                                      const companion_s3_cota_snapshot_t *snapshot,
                                      uint16_t version) {
    fixture->now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(owner, expected, fixture->now_ms));
    CHECK(reply_version(fixture, session, snapshot, 0U, version));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(owner, expected, fixture->now_ms));
    CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(owner, expected, fixture->now_ms, NULL, NULL));
}

static void test_preflight_source_is_transaction_zero_and_read_only(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = preflight_expected();
    companion_s3_cota_u5_snapshot_expected_t changed;
    companion_s3_cota_snapshot_t source = preflight_snapshot(&expected);
    companion_s3_cota_snapshot_t observed;
    companion_s3_cota_frame_t request;
    uint32_t received = 0U;

    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    changed = expected;
    changed.transaction = 1U;
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &changed, fixture.now_ms));
    changed = expected;
    changed.package_sha256[0] = 1U;
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &changed, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_decode(fixture.sent, fixture.sent_length, &request));
    CHECK(request.operation == COMPANION_S3_COTA_OP_SNAPSHOT && request.transaction == 0U);
    CHECK(request.flags == 0U && request.payload_length == 0U);
    CHECK(reply(&fixture, &session, &source, 0U));
    fixture.now_ms = 150U;
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, &observed,
                                                    &received));
    CHECK(received == 150U && observed.active_transaction == 0U);
    CHECK(memcmp(observed.image_sha256, source.image_sha256, 32U) == 0);
    CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(
        &owner, &expected, fixture.now_ms + COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS + 1U, NULL,
        NULL));

    source.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memset(source.durable_decision_sha256, 0x44, 32U);
    reject_preflight_snapshot(&fixture, &session, &owner, &expected, &source,
                              COMPANION_S3_COTA_SNAPSHOT_VERSION);
    reject_preflight_snapshot(&fixture, &session, &owner, &expected, &source,
                              COMPANION_S3_COTA_SNAPSHOT_VERSION_LEGACY);
    source = preflight_snapshot(&expected);
    source.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE;
    source.active_transaction = 2U;
    memset(source.active_package_sha256, 0x55, 32U);
    reject_preflight_snapshot(&fixture, &session, &owner, &expected, &source,
                              COMPANION_S3_COTA_SNAPSHOT_VERSION);
    source = preflight_snapshot(&expected);
    source.trial_attempts = 1U;
    reject_preflight_snapshot(&fixture, &session, &owner, &expected, &source,
                              COMPANION_S3_COTA_SNAPSHOT_VERSION);
    source = preflight_snapshot(&expected);
    source.trust_sha256[0] ^= 1U;
    reject_preflight_snapshot(&fixture, &session, &owner, &expected, &source,
                              COMPANION_S3_COTA_SNAPSHOT_VERSION);
    source = preflight_snapshot(&expected);
    strcpy(source.hardware, "STM32U576");
    reject_preflight_snapshot(&fixture, &session, &owner, &expected, &source,
                              COMPANION_S3_COTA_SNAPSHOT_VERSION);

    source = preflight_snapshot(&expected);
    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, &source, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    changed = expected;
    changed.trust_epoch++;
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &changed, fixture.now_ms));
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    companion_s3_cota_session_owner_invalidate(&session);
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
}

static void test_source_read_is_exact_and_expires(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&expected);
    companion_s3_cota_frame_t request;
    uint32_t received = 0U;
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_decode(fixture.sent, fixture.sent_length, &request));
    CHECK(request.operation == COMPANION_S3_COTA_OP_SNAPSHOT);
    CHECK(request.flags == 0U && request.payload_length == 0U);
    CHECK(request.transaction == expected.transaction);
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    fixture.now_ms = 150U;
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL,
                                                    &received));
    CHECK(received == 150U);
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
    CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, 2151U, NULL, NULL));
}

static void test_candidate_requires_exact_measured_state(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    expected.require_decision = true;
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&expected);
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    snapshot.security_counter++;
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    snapshot = snapshot_for(&expected);
    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    snapshot.flags &= (uint16_t)~COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memset(snapshot.durable_decision_sha256, 0, 32U);
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
}

static void test_confirmed_snapshot_binds_inactive_transaction_to_decision(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT,
        .boot_slot = 1U,
        .security_counter = 6U,
        .rollback_floor = 6U,
        .trust_epoch = fixture_epoch,
        .observed_timestamp_ms = 100U,
        .hardware = "STM32U575",
        .version = "1.0.1+0",
    };
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_CONFIRMED;
    expected.rollback_floor = expected.candidate_counter;
    expected.require_decision = true;
    memcpy(snapshot.image_sha256, expected.candidate_sha256, 32U);
    memcpy(snapshot.trust_sha256, expected.trust_sha256, 32U);
    memcpy(snapshot.durable_decision_sha256, expected.decision_sha256, 32U);

    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    companion_s3_cota_snapshot_t measured;
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, &measured,
                                                    NULL));
    CHECK(measured.active_transaction == 0U);

    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    snapshot.durable_decision_sha256[0] ^= 1U;
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
}

static void test_completed_observation_cannot_satisfy_recovery(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t terminal = expected_state();
    terminal.phase = COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED;
    terminal.rollback_floor = terminal.candidate_counter;
    terminal.require_decision = true;
    companion_s3_cota_u5_snapshot_expected_t recovery = terminal;
    recovery.phase = COMPANION_S3_COTA_U5_EXPECT_CONFIRMED;
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&terminal);
    snapshot.rollback_floor = terminal.rollback_floor;
    snapshot.security_counter = terminal.candidate_counter;
    strcpy(snapshot.version, terminal.candidate_version);
    memcpy(snapshot.image_sha256, terminal.candidate_sha256, 32U);

    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
    memset(session.auth_tx_key, 0x61, sizeof(session.auth_tx_key));
    memset(session.auth_rx_key, 0x72, sizeof(session.auth_rx_key));
    session.legacy_session = false;
    session.authenticated = true;

    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
    CHECK(reply(&fixture, &session, NULL, 4U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &terminal, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &terminal, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &terminal, fixture.now_ms, NULL, NULL));
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &recovery, fixture.now_ms, NULL, NULL));

    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
    session.session[0] ^= 1U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
    CHECK(reply_version(&fixture, &session, &snapshot, 0U,
                        COMPANION_S3_COTA_SNAPSHOT_VERSION_LEGACY));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &terminal, fixture.now_ms));
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &terminal, fixture.now_ms, NULL, NULL));

    snapshot.durable_decision_sha256[0] ^= 1U;
    for (unsigned attempt = 1U; attempt < COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS; ++attempt) {
        fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
        CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
        CHECK(reply(&fixture, &session, &snapshot, 0U));
        CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &terminal, fixture.now_ms));
        CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(&owner, &terminal, fixture.now_ms, NULL,
                                                         NULL));
    }
    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &terminal, fixture.now_ms));
}

static void test_unavailable_and_bad_error_remain_fail_closed(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    companion_s3_cota_u5_snapshot_diagnostic_t diagnostic;
    uint8_t peer_error = 0U;
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, NULL, 4U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_take_diagnostic(&owner, &diagnostic, &peer_error));
    CHECK(diagnostic == COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_PEER_ERROR);
    CHECK(peer_error == 4U);
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, NULL, 3U));
    CHECK(!companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_take_diagnostic(&owner, &diagnostic, &peer_error));
    CHECK(diagnostic == COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_RESPONSE_INVALID);
    CHECK(companion_s3_cota_session_owner_needs_recovery(&session));
}

static void test_trial_predecessor_is_separate_from_running_image(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t predecessor = expected_state();
    predecessor.phase = COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;
    predecessor.rollback_floor = predecessor.candidate_counter;
    predecessor.require_decision = true;
    companion_s3_cota_u5_snapshot_expected_t running = predecessor;
    running.phase = COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED;
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&predecessor);
    snapshot.security_counter = predecessor.candidate_counter;
    strcpy(snapshot.version, predecessor.candidate_version);
    memcpy(snapshot.image_sha256, predecessor.candidate_sha256, 32U);

    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &predecessor, fixture.now_ms));
    memset(session.auth_tx_key, 0x61, sizeof(session.auth_tx_key));
    memset(session.auth_rx_key, 0x72, sizeof(session.auth_rx_key));
    session.legacy_session = false;
    session.authenticated = true;
    for (unsigned i = 0U; i <= COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS; ++i) {
        CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &predecessor, fixture.now_ms));
        CHECK(reply(&fixture, &session, NULL, 4U));
        CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &predecessor, fixture.now_ms));
        CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(&owner, &predecessor, fixture.now_ms,
                                                         NULL, NULL));
        fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    }
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &predecessor, fixture.now_ms));
    s3_cota_auth_frame_t frame = {0};
    CHECK(s3_cota_auth_decode(fixture.sent, fixture.sent_length, session.auth_tx_key,
                              S3_COTA_AUTH_S3_TO_U5, session.session, &frame));
    CHECK(frame.payload_length == COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES &&
          memcmp(frame.payload, COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER,
                 COMPANION_COTA_SUCCESSOR_PREDECESSOR_MARKER_BYTES) == 0);
    CHECK(reply_with_prefix(&fixture, &session, &snapshot, 0U,
                            COMPANION_S3_COTA_SNAPSHOT_VERSION, true));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &predecessor, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &predecessor, fixture.now_ms, NULL,
                                                    NULL));
    CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(&owner, &running, fixture.now_ms, NULL, NULL));

    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    companion_s3_cota_u5_snapshot_owner_invalidate(&owner);
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &predecessor, fixture.now_ms));
    CHECK(reply_with_prefix(&fixture, &session, &snapshot, 0U,
                            COMPANION_S3_COTA_SNAPSHOT_VERSION, true));
    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_FRESH_MS + 1U;
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &predecessor, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(&owner, &predecessor, fixture.now_ms, NULL,
                                                     NULL));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &predecessor, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(!companion_s3_cota_u5_snapshot_owner_poll(&owner, &predecessor, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_snapshot_owner_fresh(&owner, &predecessor, fixture.now_ms, NULL,
                                                     NULL));
}

static void test_identity_mismatch_revokes_old_fact_then_recovers(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&expected);
    companion_s3_cota_u5_snapshot_diagnostic_t diagnostic;
    companion_s3_cota_snapshot_t diagnostic_snapshot;
    uint16_t diagnostic_version = 0U;
    uint8_t peer_error = 0U;
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_snapshot_owner_take_diagnostic(&owner, &diagnostic, &peer_error));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));

    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    snapshot.active_transaction++;
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_take_diagnostic_ex(
        &owner, &diagnostic, &peer_error, &diagnostic_snapshot, &diagnostic_version));
    CHECK(diagnostic == COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_SOURCE_MISMATCH);
    CHECK(diagnostic_version == COMPANION_S3_COTA_SNAPSHOT_VERSION);
    CHECK(diagnostic_snapshot.active_transaction == snapshot.active_transaction);
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));

    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    snapshot = snapshot_for(&expected);
    snapshot.trust_sha256[0] ^= 1U;
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_snapshot_owner_take_diagnostic(&owner, &diagnostic, &peer_error));
    CHECK(diagnostic == COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_SOURCE_MISMATCH);
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));

    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    snapshot = snapshot_for(&expected);
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_snapshot_owner_take_diagnostic(&owner, &diagnostic, &peer_error));
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
}

static void test_session_loss_discards_prior_fact(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&expected);
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    companion_s3_cota_session_owner_invalidate(&session);
    CHECK(
        !companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    CHECK(!companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
}

static void test_busy_session_defers_without_recovery(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_snapshot_owner_t owner;
    companion_s3_cota_u5_snapshot_expected_t expected = expected_state();
    companion_s3_cota_snapshot_t snapshot = snapshot_for(&expected);
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, &snapshot, 0U));
    CHECK(companion_s3_cota_u5_snapshot_owner_poll(&owner, &expected, fixture.now_ms));
    fixture.now_ms += COMPANION_S3_COTA_U5_SNAPSHOT_PERIOD_MS;
    CHECK(companion_s3_cota_session_owner_request(&session, COMPANION_S3_COTA_OP_SNAPSHOT,
                                                  expected.transaction, NULL, 0U, 100U));
    CHECK(!companion_s3_cota_u5_snapshot_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(!owner.pending && owner.requested && owner.valid);
    CHECK(companion_s3_cota_u5_snapshot_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    CHECK(!companion_s3_cota_session_owner_needs_recovery(&session));
}

int main(void) {
    const uint32_t epochs[] = {3U, 0U};
    for (unsigned index = 0U; index < 2U; ++index) {
        fixture_epoch = epochs[index];
        test_preflight_source_is_transaction_zero_and_read_only();
        test_source_read_is_exact_and_expires();
        test_candidate_requires_exact_measured_state();
        test_confirmed_snapshot_binds_inactive_transaction_to_decision();
        test_completed_observation_cannot_satisfy_recovery();
        test_unavailable_and_bad_error_remain_fail_closed();
        test_identity_mismatch_revokes_old_fact_then_recovers();
        test_session_loss_discards_prior_fact();
        test_busy_session_defers_without_recovery();
    }
    fixture_epoch = 3U;
    test_trial_predecessor_is_separate_from_running_image();
    if (failures != 0) {
        fprintf(stderr, "S3 U5 SNAPSHOT owner: %d failures\n", failures);
        return 1;
    }
    puts("S3 U5 SNAPSHOT owner: PASS");
    return 0;
}
