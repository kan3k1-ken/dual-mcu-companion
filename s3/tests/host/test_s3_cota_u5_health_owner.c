#include "s3_cota_u5_health_owner.h"
#include "cota_successor_preparation.h"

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

static companion_s3_cota_u5_health_expected_t expected_state(void) {
    companion_s3_cota_u5_health_expected_t expected = {
        .transaction = 0x11223344U,
        .security_counter = 6U,
        .rollback_floor = 4U,
        .phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE,
    };
    memset(expected.package_sha256, 0x11, sizeof(expected.package_sha256));
    memset(expected.image_sha256, 0x22, sizeof(expected.image_sha256));
    return expected;
}

static companion_s3_cota_snapshot_t
snapshot_state(const companion_s3_cota_u5_health_expected_t *expected) {
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE,
        .security_counter = expected->security_counter,
        .rollback_floor = expected->rollback_floor,
        .trust_epoch = 1U,
        .active_transaction = expected->transaction,
        .observed_timestamp_ms = 1U,
    };
    snapshot.candidate_running = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    if (snapshot.candidate_running) {
        snapshot.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
        snapshot.trial_attempts = 1U;
    } else {
        snapshot.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED;
    }
    memcpy(snapshot.image_sha256, expected->image_sha256, 32U);
    memcpy(snapshot.active_package_sha256, expected->package_sha256, 32U);
    memset(snapshot.trust_sha256, 0x33, 32U);
    memcpy(snapshot.hardware, "U5", 3U);
    memcpy(snapshot.version, "1.0", 4U);
    return snapshot;
}

static void health_payload(uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES],
                           const companion_s3_cota_u5_health_expected_t *expected,
                           uint32_t healthy_mask) {
    memset(payload, 0, COMPANION_S3_COTA_U5_HEALTH_BYTES);
    memcpy(payload, "CHU1", 4U);
    payload[4U] = COMPANION_S3_COTA_U5_HEALTH_SCHEMA;
    put32(payload + 8U, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    put32(payload + 12U, healthy_mask);
    put32(payload + 16U, 750000U); /* U5 uptime is not S3 wall time. */
    put32(payload + 20U, expected->security_counter);
    put32(payload + 24U, expected->rollback_floor);
    memcpy(payload + 28U, expected->package_sha256, 32U);
    memcpy(payload + 60U, expected->image_sha256, 32U);
}

static bool reply(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                  const uint8_t *payload, size_t payload_length, uint8_t flags) {
    companion_s3_cota_frame_t response;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    if (session->authenticated) {
        s3_cota_auth_frame_t frame;
        if (!s3_cota_auth_decode(fixture->sent, fixture->sent_length, session->auth_tx_key,
                                 S3_COTA_AUTH_S3_TO_U5, session->session, &frame)) {
            return false;
        }
        frame.flags = flags;
        frame.payload = payload;
        frame.payload_length = payload_length;
        length = s3_cota_auth_encode(&frame, session->auth_rx_key, S3_COTA_AUTH_U5_TO_S3, wire,
                                     sizeof(wire));
        return length != 0U && companion_s3_cota_session_owner_receive(session, wire, length);
    }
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
facts_snapshot_expected(const companion_s3_cota_u5_health_expected_t *expected) {
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected = {
        .transaction = expected->transaction,
        .trust_epoch = 1U,
        .rollback_floor = expected->rollback_floor,
        .source_counter =
            expected->phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE ? expected->security_counter : 4U,
        .candidate_counter = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED
                                 ? expected->security_counter
                                 : 6U,
        .phase = expected->phase,
        .require_decision = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED,
        .hardware = "STM32U575",
        .source_version = "1.0.0+8",
        .candidate_version = "1.0.1+0",
    };
    memset(snapshot_expected.package_sha256, 0x11, 32U);
    memset(snapshot_expected.trust_sha256, 0x33, 32U);
    memset(snapshot_expected.source_sha256, 0x44, 32U);
    memset(snapshot_expected.candidate_sha256, 0x22, 32U);
    memcpy(snapshot_expected.decision_sha256, expected->decision_sha256, 32U);
    memcpy(snapshot_expected.package_sha256, expected->package_sha256, 32U);
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE) {
        memcpy(snapshot_expected.source_sha256, expected->image_sha256, 32U);
    } else {
        memcpy(snapshot_expected.candidate_sha256, expected->image_sha256, 32U);
    }
    return snapshot_expected;
}

static companion_s3_cota_snapshot_t
facts_snapshot_state(const companion_s3_cota_u5_snapshot_expected_t *expected) {
    const bool candidate = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    const bool confirmed = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED;
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                 (candidate ? COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING
                            : COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) |
                 (confirmed ? COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT : 0U),
        .trial_attempts = candidate ? 1U : 0U,
        .candidate_running = candidate,
        .security_counter =
            candidate || confirmed ? expected->candidate_counter : expected->source_counter,
        .rollback_floor = expected->rollback_floor,
        .trust_epoch = expected->trust_epoch,
        .active_transaction = expected->transaction,
        .observed_timestamp_ms = 1U,
        .hardware = "STM32U575",
    };
    memcpy(snapshot.version, candidate || confirmed ? "1.0.1+0" : "1.0.0+8",
           candidate || confirmed ? sizeof("1.0.1+0") : sizeof("1.0.0+8"));
    memcpy(snapshot.image_sha256,
           candidate || confirmed ? expected->candidate_sha256 : expected->source_sha256, 32U);
    memcpy(snapshot.trust_sha256, expected->trust_sha256, 32U);
    memcpy(snapshot.active_package_sha256, expected->package_sha256, 32U);
    if (confirmed) {
        memcpy(snapshot.durable_decision_sha256, expected->decision_sha256, 32U);
    }
    return snapshot;
}

static bool establish_fact_pair(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                                companion_s3_cota_u5_health_owner_t *health_owner,
                                companion_s3_cota_u5_snapshot_owner_t *snapshot_owner,
                                const companion_s3_cota_u5_health_expected_t *health_expected,
                                const companion_s3_cota_u5_snapshot_expected_t *snapshot_expected,
                                uint32_t healthy_mask) {
    uint8_t health[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    uint8_t snapshot_wire[COMPANION_S3_COTA_SNAPSHOT_BYTES];
    companion_s3_cota_snapshot_t snapshot = facts_snapshot_state(snapshot_expected);
    size_t snapshot_length = 0U;
    if (!establish(fixture, session) ||
        !companion_s3_cota_u5_health_owner_init(health_owner, session, 100U) ||
        !companion_s3_cota_u5_snapshot_owner_init(snapshot_owner, session, 100U) ||
        !companion_s3_cota_u5_health_owner_start(health_owner, health_expected, fixture->now_ms)) {
        return false;
    }
    health_payload(health, health_expected, healthy_mask);
    if (!reply(fixture, session, health, sizeof(health), 1U) ||
        !companion_s3_cota_u5_health_owner_poll(health_owner, health_expected, fixture->now_ms) ||
        !companion_s3_cota_u5_snapshot_owner_start(snapshot_owner, snapshot_expected,
                                                   fixture->now_ms) ||
        !companion_s3_cota_snapshot_encode(&snapshot, snapshot_wire, sizeof(snapshot_wire),
                                           &snapshot_length) ||
        !reply(fixture, session, snapshot_wire, snapshot_length, 1U) ||
        !companion_s3_cota_u5_snapshot_owner_poll(snapshot_owner, snapshot_expected,
                                                  fixture->now_ms)) {
        return false;
    }
    return true;
}

static void check_expected_fact_mask(const companion_s3_cota_u5_health_expected_t *health_expected,
                                     uint32_t healthy_mask, bool expected_power, bool expected_safe,
                                     bool expected_healthy) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t health_owner;
    companion_s3_cota_u5_snapshot_owner_t snapshot_owner;
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    snapshot_expected = facts_snapshot_expected(health_expected);
    CHECK(establish_fact_pair(&fixture, &session, &health_owner, &snapshot_owner, health_expected,
                              &snapshot_expected, healthy_mask));
    CHECK(companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, health_expected,
                                                  fixture.now_ms, &snapshot_expected, &stable_power,
                                                  &u5_safe, &u5_healthy));
    CHECK(stable_power == expected_power);
    CHECK(u5_safe == expected_safe);
    CHECK(u5_healthy == expected_healthy);
    CHECK(companion_s3_cota_u5_health_owner_write_permissions(
        &health_owner, &snapshot_owner, health_expected, fixture.now_ms, &snapshot_expected,
        &stable_power, &u5_safe, &u5_healthy));
#if COMPANION_COTA_USB_BOARD_ONLY
    CHECK(stable_power == expected_healthy);
    CHECK(u5_safe == expected_healthy);
#else
    CHECK(stable_power == expected_power);
    CHECK(u5_safe == expected_safe);
#endif
    CHECK(u5_healthy == expected_healthy);
}

static void check_fact_mask(uint32_t healthy_mask, bool expected_power, bool expected_safe,
                            bool expected_healthy) {
    const companion_s3_cota_u5_health_expected_t expected = expected_state();
    check_expected_fact_mask(&expected, healthy_mask, expected_power, expected_safe,
                             expected_healthy);
}

static void test_phase_bound_power_and_motion_facts(void) {
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
    expected.security_counter = expected.rollback_floor;
    memset(expected.image_sha256, 0x44, sizeof(expected.image_sha256));
    check_expected_fact_mask(&expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK,
                             COMPANION_COTA_USB_BOARD_ONLY == 0, COMPANION_COTA_USB_BOARD_ONLY == 0,
                             true);

    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t health_owner;
    companion_s3_cota_u5_snapshot_owner_t snapshot_owner;
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    expected = expected_state();
    snapshot_expected = facts_snapshot_expected(&expected);
    CHECK(establish_fact_pair(&fixture, &session, &health_owner, &snapshot_owner, &expected,
                              &snapshot_expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK));
    CHECK(companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &expected,
                                                  fixture.now_ms, &snapshot_expected, &stable_power,
                                                  &u5_safe, &u5_healthy));
    CHECK(stable_power == (COMPANION_COTA_USB_BOARD_ONLY == 0));
    CHECK(u5_safe == (COMPANION_COTA_USB_BOARD_ONLY == 0));
    CHECK(u5_healthy);

    expected = expected_state();
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_CONFIRMED;
    expected.rollback_floor = expected.security_counter;
    memset(expected.decision_sha256, 0x66, sizeof(expected.decision_sha256));
    snapshot_expected = facts_snapshot_expected(&expected);
    fixture = (fixture_t){.now_ms = 100U};
    CHECK(establish_fact_pair(&fixture, &session, &health_owner, &snapshot_owner, &expected,
                              &snapshot_expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK));
    CHECK(companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &expected,
                                                  fixture.now_ms, &snapshot_expected, &stable_power,
                                                  &u5_safe, &u5_healthy));
    CHECK(stable_power == (COMPANION_COTA_USB_BOARD_ONLY == 0));
    CHECK(u5_safe == (COMPANION_COTA_USB_BOARD_ONLY == 0));
    CHECK(u5_healthy);

#if COMPANION_COTA_USB_BOARD_ONLY
    for (uint32_t bit = 1U; bit <= UINT32_C(0x80); bit <<= 1U) {
        if ((COMPANION_S3_COTA_U5_HEALTH_FACT_MASK & bit) != 0U) {
            check_fact_mask(COMPANION_S3_COTA_U5_HEALTH_FACT_MASK & ~bit, false, false, false);
        }
    }
#else
    check_fact_mask(COMPANION_S3_COTA_U5_HEALTH_FACT_MASK & ~COMPANION_S3_COTA_U5_HEALTH_POWER_MASK,
                    false, false, false);
    check_fact_mask(COMPANION_S3_COTA_U5_HEALTH_FACT_MASK &
                        ~COMPANION_S3_COTA_U5_HEALTH_MOTION_MASK,
                    true, false, false);
    check_fact_mask(COMPANION_S3_COTA_U5_HEALTH_FACT_MASK & ~COMPANION_S3_COTA_U5_HEALTH_LINK_MASK,
                    true, true, false);
#endif
}

static void test_scope_mismatch_and_excluded_claims(void) {
    for (unsigned variant = 0U; variant < 4U; ++variant) {
        fixture_t fixture = {.now_ms = 100U};
        companion_s3_cota_session_owner_t session;
        companion_s3_cota_u5_health_owner_t owner;
        companion_s3_cota_u5_health_expected_t expected = expected_state();
        uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
        CHECK(establish(&fixture, &session));
        CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
        CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
        health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
        if (variant == 0U) {
            payload[4U] = COMPANION_COTA_USB_BOARD_ONLY ? 1U : 2U;
            put32(payload + 8U, COMPANION_COTA_USB_BOARD_ONLY ? UINT32_C(0xff) : UINT32_C(0xe7));
            put32(payload + 12U, COMPANION_COTA_USB_BOARD_ONLY ? UINT32_C(0xff) : UINT32_C(0xe7));
        } else if (variant == 1U) {
            put32(payload + 8U, COMPANION_COTA_USB_BOARD_ONLY ? UINT32_C(0xff) : UINT32_C(0xe7));
        } else {
            put32(payload + 12U,
                  COMPANION_S3_COTA_U5_HEALTH_FACT_MASK |
                      (COMPANION_COTA_USB_BOARD_ONLY
                           ? (variant == 2U ? COMPANION_S3_COTA_U5_HEALTH_POWER_MASK
                                            : COMPANION_S3_COTA_U5_HEALTH_MOTION_MASK)
                           : UINT32_C(0x100)));
        }
        CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
        CHECK(!companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
        CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL,
                                                       NULL));
        CHECK(companion_s3_cota_session_owner_needs_recovery(&session));
    }
}

static void test_write_permissions_require_current_pair(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t health_owner;
    companion_s3_cota_u5_snapshot_owner_t snapshot_owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected = facts_snapshot_expected(&expected);
    bool power = true, safe = true, healthy = true;
    CHECK(establish_fact_pair(&fixture, &session, &health_owner, &snapshot_owner, &expected,
                              &snapshot_expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK));
    CHECK(companion_s3_cota_u5_health_owner_write_permissions(
        &health_owner, &snapshot_owner, &expected, fixture.now_ms, &snapshot_expected, &power,
        &safe, &healthy));
    CHECK(power && safe && healthy);
    snapshot_owner.snapshot.image_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_u5_health_owner_write_permissions(
        &health_owner, &snapshot_owner, &expected, fixture.now_ms, &snapshot_expected, &power,
        &safe, &healthy));
    CHECK(!power && !safe && !healthy);
    snapshot_owner.snapshot.image_sha256[0] ^= 1U;
    power = safe = healthy = true;
    CHECK(!companion_s3_cota_u5_health_owner_write_permissions(&health_owner, &snapshot_owner,
                                                               &expected, 2201U, &snapshot_expected,
                                                               &power, &safe, &healthy));
    CHECK(!power && !safe && !healthy);
    power = safe = healthy = true;
    companion_s3_cota_session_owner_invalidate(&session);
    CHECK(!companion_s3_cota_u5_health_owner_write_permissions(
        &health_owner, &snapshot_owner, &expected, fixture.now_ms, &snapshot_expected, &power,
        &safe, &healthy));
    CHECK(!power && !safe && !healthy);
}

static void test_fact_refusal_clears_outputs(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session, other_session;
    companion_s3_cota_u5_health_owner_t health_owner;
    companion_s3_cota_u5_snapshot_owner_t snapshot_owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    companion_s3_cota_u5_health_expected_t wrong_expected = expected;
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected = facts_snapshot_expected(&expected);
    bool stable_power = true;
    bool u5_safe = true;
    bool u5_healthy = true;
    CHECK(establish_fact_pair(&fixture, &session, &health_owner, &snapshot_owner, &expected,
                              &snapshot_expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK));

    wrong_expected.transaction++;
    CHECK(!companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &wrong_expected,
                                                   fixture.now_ms, &snapshot_expected,
                                                   &stable_power, &u5_safe, &u5_healthy));
    CHECK(!stable_power && !u5_safe && !u5_healthy);

    stable_power = true;
    u5_safe = true;
    u5_healthy = true;
    companion_s3_cota_u5_snapshot_expected_t wrong_snapshot = snapshot_expected;
    wrong_snapshot.candidate_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &expected,
                                                   fixture.now_ms, &wrong_snapshot, &stable_power,
                                                   &u5_safe, &u5_healthy));
    CHECK(!stable_power && !u5_safe && !u5_healthy);

    stable_power = true;
    u5_safe = true;
    u5_healthy = true;
    snapshot_owner.snapshot.image_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &expected,
                                                   fixture.now_ms, &snapshot_expected,
                                                   &stable_power, &u5_safe, &u5_healthy));
    CHECK(!stable_power && !u5_safe && !u5_healthy);

    snapshot_owner.snapshot.image_sha256[0] ^= 1U;
    snapshot_owner.session_owner = &other_session;
    stable_power = true;
    u5_safe = true;
    u5_healthy = true;
    CHECK(!companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &expected,
                                                   fixture.now_ms, &snapshot_expected,
                                                   &stable_power, &u5_safe, &u5_healthy));
    CHECK(!stable_power && !u5_safe && !u5_healthy);

    snapshot_owner.session_owner = &session;
    stable_power = true;
    u5_safe = true;
    u5_healthy = true;
    CHECK(!companion_s3_cota_u5_health_owner_facts(&health_owner, &snapshot_owner, &expected, 2201U,
                                                   &snapshot_expected, &stable_power, &u5_safe,
                                                   &u5_healthy));
    CHECK(!stable_power && !u5_safe && !u5_healthy);
}

static void test_exact_health_and_expiry(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    companion_s3_cota_u5_health_t health;
    companion_s3_cota_frame_t request;
    uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    uint32_t received_at_ms = 0U;
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_decode(fixture.sent, fixture.sent_length, &request));
    CHECK(request.operation == COMPANION_S3_COTA_OP_HEALTH && request.flags == 0U &&
          request.transaction == expected.transaction && request.payload_length == 0U);
    health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    fixture.now_ms = 150U;
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, &health,
                                                  &received_at_ms));
    CHECK(health.healthy_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK && received_at_ms == 150U);
    companion_s3_cota_snapshot_t snapshot = snapshot_state(&expected);
    CHECK(companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
    snapshot.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED;
    CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
    fixture.now_ms = 1000U;
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL,
                                                  &received_at_ms));
    CHECK(received_at_ms == 150U); /* A replay cannot renew peer freshness. */
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, 2151U, NULL, NULL));
    expected.transaction++;
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, 151U, NULL, NULL));
}

static void test_source_phase_identity_and_floor(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    companion_s3_cota_u5_health_t health;
    uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
    expected.security_counter = expected.rollback_floor;
    memset(expected.image_sha256, 0x44, 32U);
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    fixture.now_ms = 150U;
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(
        companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, &health, NULL));
    companion_s3_cota_snapshot_t snapshot = snapshot_state(&expected);
    CHECK(companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));

    snapshot.active_transaction++;
    CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
    snapshot = snapshot_state(&expected);
    snapshot.image_sha256[0U] ^= 1U;
    CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
    snapshot = snapshot_state(&expected);
    snapshot.flags &= (uint16_t)~COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED;
    CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));

    expected.phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health,
                                                        &(companion_s3_cota_snapshot_t){0}));
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    CHECK(!companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
}

static void test_confirmed_inactive_snapshot_requires_exact_decision(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    companion_s3_cota_u5_health_t health;
    companion_s3_cota_snapshot_t snapshot = {
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT,
        .boot_slot = 1U,
        .security_counter = 6U,
        .rollback_floor = 6U,
        .trust_epoch = 3U,
        .observed_timestamp_ms = 100U,
        .hardware = "STM32U575",
        .version = "1.0.1+0",
    };
    uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    expected.phase = COMPANION_S3_COTA_U5_EXPECT_CONFIRMED;
    expected.security_counter = 6U;
    expected.rollback_floor = 6U;
    memset(expected.decision_sha256, 0x66, 32U);
    memcpy(snapshot.image_sha256, expected.image_sha256, 32U);
    memset(snapshot.trust_sha256, 0x77, 32U);
    memcpy(snapshot.durable_decision_sha256, expected.decision_sha256, 32U);

    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(
        companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, &health, NULL));
    CHECK(companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
    snapshot.durable_decision_sha256[0] ^= 1U;
    CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
}

static void test_unhealthy_and_mismatched_identity(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    companion_s3_cota_u5_health_t health;
    uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    health_payload(payload, &expected,
                   COMPANION_S3_COTA_U5_HEALTH_FACT_MASK & ~COMPANION_S3_COTA_U5_HEALTH_LINK_MASK);
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(
        companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, &health, NULL));
    CHECK((health.healthy_mask & COMPANION_S3_COTA_U5_HEALTH_LINK_MASK) == 0U);
    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    payload[60U] ^= 1U;
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
}

static void test_error_malformed_and_session_loss(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    const uint8_t error[2] = {4U, 0U};
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    CHECK(reply(&fixture, &session, error, sizeof(error), 3U));
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    fixture.now_ms += 1000U;
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    payload[5U] = 1U;
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    CHECK(!companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    CHECK(companion_s3_cota_session_owner_needs_recovery(&session));
}

static void test_session_invalidation_clears_fresh_health(void) {
    fixture_t fixture = {.now_ms = 100U};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_health_owner_t owner;
    companion_s3_cota_u5_health_expected_t expected = expected_state();
    uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
    CHECK(establish(&fixture, &session));
    CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
    CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
    health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
    CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
    CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, fixture.now_ms));
    CHECK(companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
    companion_s3_cota_session_owner_invalidate(&session);
    CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, fixture.now_ms, NULL, NULL));
}

static void test_successor_health(void) {
    for (unsigned fault = 0U; fault < 3U; ++fault) {
        fixture_t fixture = {.now_ms = 100U};
        companion_s3_cota_session_owner_t session;
        companion_s3_cota_u5_health_owner_t owner;
        companion_s3_cota_u5_health_expected_t expected = expected_state();
        memset(expected.preparation_sha256, 0x31, 32U);
        CHECK(establish(&fixture, &session));
        CHECK(companion_s3_cota_u5_health_owner_init(&owner, &session, 100U));
        CHECK(!companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
        memset(session.auth_tx_key, 0x61, sizeof(session.auth_tx_key));
        memset(session.auth_rx_key, 0x72, sizeof(session.auth_rx_key));
        session.legacy_session = false;
        session.authenticated = true;
        CHECK(companion_s3_cota_u5_health_owner_start(&owner, &expected, fixture.now_ms));
        s3_cota_auth_frame_t request = {0};
        CHECK(s3_cota_auth_decode(fixture.sent, fixture.sent_length, session.auth_tx_key,
                                  S3_COTA_AUTH_S3_TO_U5, session.session, &request));
        CHECK(request.payload_length == COMPANION_COTA_SUCCESSOR_PREPARE_WIRE_BYTES &&
              memcmp(request.payload, COMPANION_COTA_SUCCESSOR_HEALTH, 4U) == 0 &&
              memcmp(request.payload + 4U, expected.preparation_sha256, 32U) == 0);
        uint8_t payload[COMPANION_S3_COTA_U5_HEALTH_BYTES];
        health_payload(payload, &expected, COMPANION_S3_COTA_U5_HEALTH_FACT_MASK);
        if (fault == 1U)
            payload[60U] ^= 1U;
        CHECK(reply(&fixture, &session, payload, sizeof(payload), 1U));
        const uint32_t arrival = fixture.now_ms + (fault == 2U ? 2001U : 1U);
        CHECK(companion_s3_cota_u5_health_owner_poll(&owner, &expected, arrival));
        companion_s3_cota_u5_health_t health = {0};
        CHECK(companion_s3_cota_u5_health_owner_fresh(&owner, &expected, arrival, &health, NULL) ==
              (fault == 0U));
        const companion_s3_cota_snapshot_t snapshot = snapshot_state(&expected);
        CHECK(!companion_s3_cota_u5_health_matches_snapshot(&expected, &health, &snapshot));
        CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, 2101U, NULL, NULL));
        expected.preparation_sha256[0] ^= 1U;
        CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, arrival, NULL, NULL));
        expected.preparation_sha256[0] ^= 1U;
        companion_s3_cota_session_owner_invalidate(&session);
        CHECK(!companion_s3_cota_u5_health_owner_fresh(&owner, &expected, arrival, NULL, NULL));
    }
}

int main(void) {
    test_successor_health();
    test_scope_mismatch_and_excluded_claims();
    test_write_permissions_require_current_pair();
    test_phase_bound_power_and_motion_facts();
    test_fact_refusal_clears_outputs();
    test_exact_health_and_expiry();
    test_source_phase_identity_and_floor();
    test_confirmed_inactive_snapshot_requires_exact_decision();
    test_unhealthy_and_mismatched_identity();
    test_error_malformed_and_session_loss();
    test_session_invalidation_clears_fresh_health();
    if (failures != 0) {
        fprintf(stderr, "S3 U5 HEALTH owner: %d failures\n", failures);
        return 1;
    }
    puts("S3 U5 HEALTH owner: 10 groups PASS");
    return 0;
}
