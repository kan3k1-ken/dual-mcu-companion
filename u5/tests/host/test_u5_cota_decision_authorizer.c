#include "u5_cota_decision_authorizer.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

typedef struct {
    uint8_t records[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT]
                   [COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    companion_u5_cota_admission_storage_t storage;
    companion_u5_cota_decision_authorizer_t owner;
    companion_u5_cota_snapshot_t local;
    companion_u5_cota_snapshot_t peer;
    companion_u5_cota_health_t health;
    companion_u5_cota_decision_evidence_t evidence;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    unsigned programs;
    bool corrupt_program;
    bool evidence_available;
} fixture_t;

static void put32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool storage_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT || record == NULL ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    memcpy(record, fixture->records[slot], size);
    return true;
}

static bool storage_erase(void *context, uint8_t slot) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT) {
        return false;
    }
    memset(fixture->records[slot], 0xff, sizeof(fixture->records[slot]));
    return true;
}

static bool storage_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT || record == NULL ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    memcpy(fixture->records[slot], record, size);
    if (fixture->corrupt_program) {
        fixture->records[slot][292U] ^= 1U; /* V3 decision CRC, after actual programming. */
    }
    ++fixture->programs;
    return true;
}

static bool read_evidence(void *context, uint32_t transaction, uint32_t now_ms,
                          companion_u5_cota_decision_evidence_t *evidence) {
    fixture_t *fixture = context;
    if (fixture == NULL || !fixture->evidence_available || transaction != 7U || now_ms == 0U ||
        evidence == NULL) {
        return false;
    }
    *evidence = fixture->evidence;
    return true;
}

static bool fixture_init(fixture_t *fixture) {
    static const size_t hashes[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    companion_u5_cota_admission_state_t initial = {0};
    if (fixture == NULL) {
        return false;
    }
    memset(fixture, 0, sizeof(*fixture));
    memset(fixture->records, 0xff, sizeof(fixture->records));
    fixture->storage = (companion_u5_cota_admission_storage_t){.context = fixture,
                                                               .read = storage_read,
                                                               .erase = storage_erase,
                                                               .program = storage_program};
    memcpy(fixture->body, "CJD1", 4U);
    put32(fixture->body + 4U, 7U);
    put32(fixture->body + 8U, 9000U);
    put32(fixture->body + 76U, 3U);
    for (size_t index = 0U; index < sizeof(hashes) / sizeof(hashes[0]); ++index) {
        memset(fixture->body + hashes[index], (int)(index + 1U), 32U);
    }
    for (size_t index = 0U; index < 2U; ++index) {
        put32(fixture->body + 240U + index * 4U, 5U);
        put32(fixture->body + 248U + index * 4U, 5U);
        put32(fixture->body + 256U + index * 4U, 6U + (uint32_t)index);
    }
    if (!companion_u5_cota_admission_write_with_baseline(&fixture->storage, fixture->body, 0xffU,
                                                         &initial) ||
        !companion_u5_cota_decision_authorizer_init(&fixture->owner, &fixture->storage,
                                                    read_evidence, fixture)) {
        return false;
    }
    fixture->local.flags =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE | COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    fixture->local.candidate_running = true;
    fixture->local.trial_attempts = 1U;
    fixture->local.security_counter = 6U;
    fixture->local.rollback_floor = 5U;
    fixture->local.trust_epoch = 3U;
    fixture->local.active_transaction = 7U;
    fixture->local.observed_timestamp_ms = 1U;
    memcpy(fixture->local.image_sha256, fixture->body + 176U, 32U);
    memcpy(fixture->local.trust_sha256, fixture->body + 80U, 32U);
    memcpy(fixture->local.active_package_sha256, fixture->body + 12U, 32U);
    memcpy(fixture->local.hardware, "STM32U575", sizeof("STM32U575"));
    memcpy(fixture->local.version, "u5-candidate", sizeof("u5-candidate"));
    fixture->peer = fixture->local;
    fixture->peer.security_counter = 7U;
    memcpy(fixture->peer.image_sha256, fixture->body + 208U, 32U);
    memcpy(fixture->peer.hardware, "ESP32-S3-N16R8", sizeof("ESP32-S3-N16R8"));
    memcpy(fixture->peer.version, "s3-candidate", sizeof("s3-candidate"));
    fixture->health.valid_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK;
    fixture->health.healthy_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK;
    fixture->health.observed_at_ms = 1U;
    fixture->health.security_counter = 6U;
    fixture->health.rollback_floor = 5U;
    memcpy(fixture->health.package_sha256, fixture->body + 12U, 32U);
    memcpy(fixture->health.image_sha256, fixture->body + 176U, 32U);
    fixture->evidence.local_snapshot = &fixture->local;
    fixture->evidence.peer_snapshot = &fixture->peer;
    fixture->evidence.local_health = &fixture->health;
    memset(fixture->evidence.session, 0x71, sizeof(fixture->evidence.session));
    fixture->evidence.peer_response_matched = true;
    fixture->evidence.physical_binding_verified = true;
    fixture->evidence.release_security_verified = true;
    fixture->evidence.stable_power_verified = !COMPANION_COTA_USB_BOARD_ONLY;
    fixture->evidence.motion_safe = !COMPANION_COTA_USB_BOARD_ONLY;
    fixture->evidence.usb_board_write_permitted = true;
    fixture->evidence_available = true;
    return companion_u5_cota_snapshot_validate(&fixture->local) &&
           companion_u5_cota_snapshot_validate(&fixture->peer) &&
           companion_u5_cota_health_validate(&fixture->health);
}

static bool sample(fixture_t *fixture, uint32_t now_ms, uint32_t sequence) {
    fixture->local.observed_timestamp_ms = now_ms;
    fixture->health.observed_at_ms = now_ms;
    if (fixture->evidence.peer_snapshot_sequence != sequence) {
        fixture->evidence.peer_received_at_ms = now_ms;
    }
    fixture->evidence.peer_snapshot_sequence = sequence;
    fixture->evidence.outbound_sequence = sequence;
    return companion_u5_cota_decision_authorizer_sample(&fixture->owner, now_ms);
}

static bool prepare(fixture_t *fixture, uint32_t now_ms) {
    uint8_t readback[U5_COTA_ADMIT_BODY_BYTES];
    memset(readback, 0x5a, sizeof(readback));
    const bool prepared = companion_u5_cota_decision_authorizer_prepare(&fixture->owner, 7U, now_ms,
                                                                        fixture->body, readback);
    if (prepared && memcmp(readback, fixture->body, sizeof(readback)) != 0) {
        return false;
    }
    if (!prepared) {
        for (size_t index = 0U; index < sizeof(readback); ++index) {
            if (readback[index] != 0U) {
                return false;
            }
        }
    }
    return prepared;
}

static int test_durable_ordering(void) {
    static const uint8_t expected_id[32] = {0x10U, 0x3dU, 0xeeU, 0x69U, 0xd0U, 0xe0U, 0xf4U, 0xd7U,
                                            0x21U, 0xeaU, 0x01U, 0x8dU, 0x8dU, 0x23U, 0x1cU, 0x07U,
                                            0xeeU, 0xb7U, 0x01U, 0x9aU, 0x8aU, 0xe8U, 0xb6U, 0xc8U,
                                            0x2dU, 0x7fU, 0xa8U, 0x4dU, 0xe1U, 0xb6U, 0x4fU, 0x3cU};
    fixture_t fixture;
    companion_u5_cota_admission_state_t selected = {0};
    CHECK(fixture_init(&fixture));
    for (uint32_t now_ms = 1U, sequence = 1U; now_ms <= 60001U; now_ms += 1000U, ++sequence) {
        CHECK(sample(&fixture, now_ms, sequence));
    }
    CHECK(fixture.owner.healthy_since_ms == 1U && fixture.owner.last_healthy_ms == 60001U);
    CHECK(memcmp(fixture.owner.decision_sha256, expected_id, sizeof(expected_id)) == 0);
    CHECK(!prepare(&fixture, 60001U));
    CHECK(fixture.owner.decide_requested && fixture.owner.outbound_sequence_at_decide == 61U);
    CHECK(fixture.programs == 1U);
    fixture.peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memcpy(fixture.peer.durable_decision_sha256, expected_id, sizeof(expected_id));
    CHECK(sample(&fixture, 60002U, 61U));
    CHECK(!prepare(&fixture, 60002U) && fixture.programs == 1U);
    CHECK(sample(&fixture, 60003U, 62U));
    CHECK(prepare(&fixture, 60003U) && fixture.programs == 2U);
    CHECK(companion_u5_cota_admission_load(&fixture.storage, &selected) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(selected.decision_present && selected.peripheral_baseline_mask == 0xffU);
    CHECK(prepare(&fixture, 60003U) && fixture.programs == 2U);
    return 0;
}

static int test_missing_or_mismatched_facts(void) {
    fixture_t fixture;
    CHECK(fixture_init(&fixture));
    fixture.records[0U][280U] ^= 1U; /* The durable baseline CRC no longer matches. */
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence_available = false;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence.physical_binding_verified = false;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence.release_security_verified = false;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence.stable_power_verified = false;
    if (COMPANION_COTA_USB_BOARD_ONLY)
        fixture.evidence.usb_board_write_permitted = false;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence.motion_safe = false;
    if (COMPANION_COTA_USB_BOARD_ONLY)
        fixture.evidence.usb_board_write_permitted = false;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence.peer_response_matched = false;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.peer.image_sha256[0] ^= 1U;
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.health.healthy_mask &=
        ~(COMPANION_COTA_USB_BOARD_ONLY ? COMPANION_U5_COTA_HEALTH_UI
                                        : COMPANION_U5_COTA_HEALTH_MOTION);
    CHECK(!sample(&fixture, 1U, 1U) && !fixture.owner.active);
    CHECK(fixture_init(&fixture));
    fixture.evidence.peer_received_at_ms = 1U;
    fixture.evidence.peer_snapshot_sequence = 1U;
    fixture.evidence.outbound_sequence = 1U;
    fixture.local.observed_timestamp_ms = 5000U;
    fixture.health.observed_at_ms = 5000U;
    CHECK(!companion_u5_cota_decision_authorizer_sample(&fixture.owner, 5000U));
    CHECK(!fixture.owner.active && fixture.programs == 1U);
    return 0;
}

static int test_window_reset_and_torn_write(void) {
    fixture_t fixture;
    companion_u5_cota_admission_state_t selected = {0};
    CHECK(fixture_init(&fixture));
    CHECK(sample(&fixture, 1U, 1U));
    CHECK(sample(&fixture, 1001U, 2U));
    CHECK(sample(&fixture, 4002U, 3U));
    CHECK(fixture.owner.healthy_since_ms == 4002U);
    for (uint32_t now_ms = 5002U, sequence = 4U; now_ms <= 64002U; now_ms += 1000U, ++sequence) {
        CHECK(sample(&fixture, now_ms, sequence));
    }
    CHECK(!prepare(&fixture, 64002U));
    fixture.peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memcpy(fixture.peer.durable_decision_sha256, fixture.owner.decision_sha256, 32U);
    CHECK(sample(&fixture, 64003U, 64U));
    fixture.corrupt_program = true;
    CHECK(!prepare(&fixture, 64003U) && fixture.programs == 2U);
    CHECK(companion_u5_cota_admission_load(&fixture.storage, &selected) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(!selected.decision_present && selected.slot == 0U);
    fixture.corrupt_program = false;
    CHECK(sample(&fixture, 64004U, 65U));
    CHECK(prepare(&fixture, 64004U) && fixture.programs == 3U);
    fixture.evidence.motion_safe = false;
    if (COMPANION_COTA_USB_BOARD_ONLY)
        fixture.evidence.usb_board_write_permitted = false;
    CHECK(!sample(&fixture, 64005U, 66U) && !fixture.owner.active);
    CHECK(!prepare(&fixture, 64005U));
    return 0;
}

static int test_sequence_provenance(void) {
    fixture_t fixture;
    CHECK(fixture_init(&fixture));
    CHECK(sample(&fixture, 1U, 1U));
    CHECK(sample(&fixture, 2U, 1U));
    fixture.evidence.peer_received_at_ms = 3U; /* Cached response cannot become fresh. */
    fixture.local.observed_timestamp_ms = 3U;
    fixture.health.observed_at_ms = 3U;
    CHECK(!companion_u5_cota_decision_authorizer_sample(&fixture.owner, 3U));
    CHECK(!fixture.owner.active);

    CHECK(fixture_init(&fixture));
    CHECK(sample(&fixture, 1U, 2U));
    CHECK(!sample(&fixture, 2U, 1U) && !fixture.owner.active);

    CHECK(fixture_init(&fixture));
    CHECK(sample(&fixture, 1U, 2U));
    fixture.local.observed_timestamp_ms = 2U;
    fixture.health.observed_at_ms = 2U;
    fixture.evidence.peer_received_at_ms = 2U;
    fixture.evidence.peer_snapshot_sequence = 1U;
    CHECK(!companion_u5_cota_decision_authorizer_sample(&fixture.owner, 2U));
    CHECK(!fixture.owner.active);

    CHECK(fixture_init(&fixture));
    CHECK(sample(&fixture, 1U, 1U));
    CHECK(sample(&fixture, 2001U, 1U));
    CHECK(!sample(&fixture, 2002U, 1U) && !fixture.owner.active);
    return 0;
}

int main(void) {
    CHECK(test_durable_ordering() == 0);
    CHECK(test_missing_or_mismatched_facts() == 0);
    CHECK(test_window_reset_and_torn_write() == 0);
    CHECK(test_sequence_provenance() == 0);
    puts("U5 COTA decision authorizer: window, provenance and durable ordering PASS");
    return 0;
}
