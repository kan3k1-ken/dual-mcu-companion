#include "joint_ota_coordinator.h"
#include "joint_ota_journal.h"
#include "s3_cota_decision_binding.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    companion_joint_ota_record_t last;
    unsigned saves;
    bool fail;
} fixture_t;

static void put32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static bool save_record(void *context, const companion_joint_ota_record_t *record) {
    fixture_t *fixture = context;
    if (fixture->fail) {
        return false;
    }
    fixture->last = *record;
    fixture->saves++;
    return true;
}

static void make_body(uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]) {
    static const size_t hash_offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    memset(body, 0, COMPANION_S3_COTA_DECISION_BODY_BYTES);
    memcpy(body, "CJD1", 4U);
    put32(body + 4U, 17U);
    put32(body + 8U, 9000U);
    put32(body + 76U, 2U);
    for (size_t index = 0U; index < sizeof(hash_offsets) / sizeof(hash_offsets[0]); ++index) {
        memset(body + hash_offsets[index], (int)(index + 1U), 32U);
    }
    put32(body + 240U, 1U);
    put32(body + 244U, 2U);
    put32(body + 248U, 1U);
    put32(body + 252U, 2U);
    put32(body + 256U, 3U);
    put32(body + 260U, 4U);
    assert(companion_s3_cota_decision_body_validate(body));
}

static void make_ready(companion_joint_ota_t *owner,
                       companion_s3_cota_decision_snapshot_t *decision,
                       companion_s3_cota_decision_facts_t *facts,
                       const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]) {
    memset(owner, 0, sizeof(*owner));
    memset(decision, 0, sizeof(*decision));
    memset(facts, 0, sizeof(*facts));
    owner->initialized = true;
    owner->record.stage = COMPANION_JOINT_OTA_CONFIRM;
    owner->record.transaction_id = 17U;
    memcpy(owner->record.manifest_sha256, body + 44U, 32U);
    owner->health_active = true;
    owner->healthy_since_ms = 1000U;
    owner->last_health_ms = 61000U;
    decision->present = true;
    memcpy(decision->body, body, sizeof(decision->body));
    facts->now_ms = 61000U;
    facts->local_observed_at_ms = 61000U;
    facts->peer_observed_at_ms = 61000U;
    facts->s3_security_counter = 4U;
    facts->u5_security_counter = 3U;
    memcpy(facts->s3_image_sha256, body + 208U, 32U);
    memcpy(facts->u5_image_sha256, body + 176U, 32U);
    facts->admission_revalidated = true;
    facts->session_established = true;
    facts->physical_binding_verified = true;
    facts->security_facts_verified = true;
    facts->s3_candidate_running = true;
    facts->u5_candidate_running = true;
    facts->new_pair_verified = true;
    facts->s3_healthy = true;
    facts->u5_healthy = true;
    facts->link_healthy = true;
    facts->stable_power = true;
    facts->u5_safe = true;
}

static void test_local_mark_requires_exact_durable_decision_and_later_peer_proof(void) {
    companion_joint_ota_t owner;
    companion_s3_cota_decision_snapshot_t decision;
    companion_s3_cota_decision_facts_t facts;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(body);
    make_ready(&owner, &decision, &facts, body);

    assert(companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    assert(
        !companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, false));
    decision.present = false;
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    decision.present = true;
    decision.body[176U] ^= 1U;
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    decision.body[176U] ^= 1U;
    facts.physical_binding_verified = false;
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    facts.physical_binding_verified = true;
    facts.now_ms += COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS + 1U;
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    facts.now_ms = 61000U;
    owner.record.sequence = UINT32_MAX;
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    owner.record.sequence = 0U;
    owner.record.stage = COMPANION_JOINT_OTA_CONFIRM_RECOVERY;
    assert(companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    owner.health_active = false;
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
}

static void sample_at(companion_joint_ota_t *owner,
                      const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                      companion_s3_cota_decision_facts_t *facts, uint32_t now_ms) {
    companion_joint_ota_event_t event;
    facts->now_ms = now_ms;
    facts->local_observed_at_ms = now_ms;
    facts->peer_observed_at_ms = now_ms;
    assert(companion_s3_cota_health_sample_event(owner, body, facts, &event));
    assert(companion_joint_ota_step(owner, &event));
}

static void test_confirm_health_refresh_and_full_window_after_gap(void) {
    companion_joint_ota_t owner;
    companion_s3_cota_decision_snapshot_t decision;
    companion_s3_cota_decision_facts_t facts;
    fixture_t fixture = {0};
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(body);
    make_ready(&owner, &decision, &facts, body);
    owner.save = save_record;
    owner.context = &fixture;

    sample_at(&owner, body, &facts, 62000U);
    assert(owner.record.stage == COMPANION_JOINT_OTA_CONFIRM && owner.last_health_ms == 62000U);
    assert(companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    assert(fixture.saves == 0U);

    sample_at(&owner, body, &facts, 65001U);
    assert(owner.healthy_since_ms == 65001U);
    assert(!companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    facts.u5_safe = false;
    sample_at(&owner, body, &facts, 66000U);
    assert(!owner.health_active && fixture.saves == 0U);
    facts.u5_safe = true;
    sample_at(&owner, body, &facts, 67000U);
    assert(owner.health_active && owner.healthy_since_ms == 67000U);

    companion_joint_ota_event_t ack = {
        .transaction_id = owner.record.transaction_id,
        .sequence = owner.record.sequence + 1U,
        .now_ms = 68000U,
        .kind = COMPANION_JOINT_OTA_CONFIRM_ACK,
        .new_pair_verified = true,
        .s3_confirmed = true,
        .u5_confirmed = true,
        .exact_decision = true,
        .s3_floor_reconciled = true,
        .u5_floor_reconciled = true,
        .s3_healthy = true,
        .u5_healthy = true,
        .link_healthy = true,
        .stable_power = true,
        .u5_safe = true,
    };
    assert(!companion_joint_ota_step(&owner, &ack));
    assert(fixture.saves == 0U);

    for (uint32_t now_ms = 68000U; now_ms <= 127000U; now_ms += 1000U) {
        sample_at(&owner, body, &facts, now_ms);
    }
    assert(owner.healthy_since_ms == 67000U);
    assert(companion_s3_cota_local_confirmation_authorized(&owner, body, &decision, &facts, true));
    ack.now_ms = facts.now_ms;
    ack.sequence = owner.record.sequence + 1U;
    assert(companion_joint_ota_step(&owner, &ack));
    assert(owner.record.stage == COMPANION_JOINT_OTA_COMPLETED && fixture.saves == 1U);
}

static void test_interrupted_confirm_is_durable_and_restricted(void) {
    companion_joint_ota_t restored = {0};
    companion_joint_ota_record_t before = {
        .transaction_id = 17U,
        .sequence = 8U,
        .stage = COMPANION_JOINT_OTA_CONFIRM,
        .s3_boots = 1U,
        .u5_boots = 1U,
    };
    companion_joint_ota_record_t decoded;
    companion_joint_ota_event_t event = {0};
    fixture_t fixture = {0};
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t wire[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    uint32_t generation = 0U;
    make_body(body);
    memcpy(before.manifest_sha256, body + 44U, 32U);

    bool restored_ok = companion_joint_ota_restore(&restored, &before, save_record, &fixture);
    assert(restored_ok);
    assert(fixture.saves == 1U);
    assert(fixture.last.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY);
    assert(restored.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY);
    assert(!restored.health_active && companion_joint_ota_restricted(&restored));
    assert(companion_joint_ota_journal_encode(&restored.record, 7U, wire, sizeof(wire)));
    assert(companion_joint_ota_journal_decode(wire, sizeof(wire), &decoded, &generation));
    assert(decoded.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY && generation == 7U);

    event.kind = COMPANION_JOINT_OTA_CONFIRM_ACK;
    event.transaction_id = restored.record.transaction_id;
    event.sequence = restored.record.sequence + 1U;
    event.new_pair_verified = true;
    event.s3_confirmed = true;
    event.u5_confirmed = true;
    event.exact_decision = true;
    event.s3_floor_reconciled = true;
    event.u5_floor_reconciled = true;
    event.s3_healthy = true;
    event.u5_healthy = true;
    event.link_healthy = true;
    event.stable_power = true;
    event.u5_safe = true;
    assert(!companion_joint_ota_step(&restored, &event));
    assert(fixture.saves == 1U);

    companion_joint_ota_t restarted = {0};
    fixture.saves = 0U;
    restored_ok = companion_joint_ota_restore(&restarted, &restored.record, save_record, &fixture);
    assert(restored_ok);
    assert(restarted.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY);
    assert(companion_joint_ota_restricted(&restarted) && fixture.saves == 0U);

    restarted = (companion_joint_ota_t){0};
    fixture.fail = true;
    restored_ok = companion_joint_ota_restore(&restarted, &before, save_record, &fixture);
    assert(!restored_ok);
    assert(restarted.faulted && restarted.record.stage == COMPANION_JOINT_OTA_MAINTENANCE);
    assert(companion_joint_ota_restricted(&restarted) && fixture.saves == 0U);
}

static void test_recovery_requires_confirmed_pair_and_fresh_full_health_window(void) {
    companion_joint_ota_t owner = {0};
    companion_joint_ota_record_t before = {
        .transaction_id = 17U,
        .sequence = 20U,
        .stage = COMPANION_JOINT_OTA_CONFIRM,
        .s3_boots = 1U,
        .u5_boots = 1U,
    };
    companion_joint_ota_event_t event = {0};
    fixture_t fixture = {0};
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(body);
    memcpy(before.manifest_sha256, body + 44U, 32U);
    assert(companion_joint_ota_restore(&owner, &before, save_record, &fixture));
    assert(owner.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY);

    event = (companion_joint_ota_event_t){
        .transaction_id = owner.record.transaction_id,
        .sequence = owner.record.sequence + 1U,
        .now_ms = 1000U,
        .kind = COMPANION_JOINT_OTA_S3_CONFIRMED,
        .s3_confirmed = true,
        .exact_decision = true,
    };
    assert(!companion_joint_ota_step(&owner, &event));

    for (uint32_t now = 1000U; now <= 61000U; now += 1000U) {
        event = (companion_joint_ota_event_t){
            .transaction_id = owner.record.transaction_id,
            .sequence = owner.record.sequence + 1U,
            .now_ms = now,
            .kind = COMPANION_JOINT_OTA_HEALTH_SAMPLE,
            .new_pair_verified = true,
            .s3_healthy = true,
            .u5_healthy = true,
            .link_healthy = true,
            .stable_power = true,
            .u5_safe = true,
            .s3_confirmed = true,
            .u5_confirmed = true,
            .exact_decision = true,
            .s3_floor_reconciled = true,
            .u5_floor_reconciled = true,
        };
        assert(companion_joint_ota_step(&owner, &event));
    }
    assert(owner.health_active && owner.healthy_since_ms == 1000U);

    event.kind = COMPANION_JOINT_OTA_FINALIZE_ACK;
    event.sequence = owner.record.sequence + 1U;
    event.now_ms = 61001U;
    event.s3_floor_reconciled = false;
    assert(!companion_joint_ota_step(&owner, &event));
    event.sequence = owner.record.sequence + 1U;
    event.s3_floor_reconciled = true;
    assert(companion_joint_ota_step(&owner, &event));
    assert(owner.record.stage == COMPANION_JOINT_OTA_COMPLETED);
}

static void test_recovery_retries_candidate_confirmation_then_restarts_finalization_window(void) {
    companion_joint_ota_t owner = {0};
    companion_joint_ota_record_t before = {
        .transaction_id = 17U,
        .sequence = 30U,
        .stage = COMPANION_JOINT_OTA_CONFIRM,
        .s3_boots = 1U,
        .u5_boots = 1U,
    };
    companion_joint_ota_event_t event = {0};
    fixture_t fixture = {0};
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    make_body(body);
    memcpy(before.manifest_sha256, body + 44U, 32U);
    assert(companion_joint_ota_restore(&owner, &before, save_record, &fixture));

    for (uint32_t now = 1000U; now <= 61000U; now += 1000U) {
        event = (companion_joint_ota_event_t){
            .transaction_id = owner.record.transaction_id,
            .sequence = owner.record.sequence + 1U,
            .now_ms = now,
            .kind = COMPANION_JOINT_OTA_HEALTH_SAMPLE,
            .new_pair_verified = true,
            .s3_candidate_verified = true,
            .u5_candidate_verified = true,
            .s3_healthy = true,
            .u5_healthy = true,
            .link_healthy = true,
            .stable_power = true,
            .u5_safe = true,
        };
        assert(companion_joint_ota_step(&owner, &event));
    }
    assert(owner.health_active && owner.healthy_since_ms == 1000U);

    event = (companion_joint_ota_event_t){
        .transaction_id = owner.record.transaction_id,
        .sequence = owner.record.sequence + 1U,
        .now_ms = 61001U,
        .kind = COMPANION_JOINT_OTA_S3_CONFIRMED,
        .s3_confirmed = true,
        .exact_decision = true,
    };
    assert(companion_joint_ota_step(&owner, &event));
    assert(owner.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY);
    assert(!owner.health_active && fixture.saves == 2U);

    event.kind = COMPANION_JOINT_OTA_FINALIZE_ACK;
    event.sequence = owner.record.sequence + 1U;
    event.now_ms++;
    event.s3_floor_reconciled = true;
    event.u5_floor_reconciled = true;
    event.u5_confirmed = true;
    assert(!companion_joint_ota_step(&owner, &event));
}

int main(void) {
    test_local_mark_requires_exact_durable_decision_and_later_peer_proof();
    test_confirm_health_refresh_and_full_window_after_gap();
    test_interrupted_confirm_is_durable_and_restricted();
    test_recovery_requires_confirmed_pair_and_fresh_full_health_window();
    test_recovery_retries_candidate_confirmation_then_restarts_finalization_window();
    puts("PASS: S3 COTA local confirmation and interrupted-CONFIRM recovery");
    return 0;
}
