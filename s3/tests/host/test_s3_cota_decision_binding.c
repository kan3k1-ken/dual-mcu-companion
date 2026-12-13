#include "s3_cota_decision_binding.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void write32(uint8_t *bytes, uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static bool save_record(void *context, const companion_joint_ota_record_t *record) {
    unsigned *saved = context;
    if (saved == NULL || record == NULL) {
        return false;
    }
    ++*saved;
    return true;
}

static void fixture(companion_joint_ota_t *owner, uint8_t body[264],
                    companion_s3_cota_decision_snapshot_t *current,
                    companion_s3_cota_decision_facts_t *facts) {
    memset(owner, 0, sizeof(*owner));
    memset(body, 0, 264U);
    memset(current, 0, sizeof(*current));
    memset(facts, 0, sizeof(*facts));
    memcpy(body, "CJD1", 4U);
    write32(body + 4U, 17U);
    write32(body + 8U, 9000U);
    write32(body + 76U, 2U);
    for (unsigned index = 0U; index < 7U; ++index) {
        static const unsigned offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
        memset(body + offsets[index], (int)(index + 1U), 32U);
    }
    write32(body + 240U, 1U);
    write32(body + 244U, 2U);
    write32(body + 248U, 1U);
    write32(body + 252U, 2U);
    write32(body + 256U, 3U);
    write32(body + 260U, 4U);
    assert(companion_s3_cota_decision_body_validate(body));
    owner->initialized = true;
    owner->record.stage = COMPANION_JOINT_OTA_CONFIRM;
    owner->record.transaction_id = 17U;
    memcpy(owner->record.manifest_sha256, body + 44U, 32U);
    owner->health_active = true;
    owner->healthy_since_ms = 1000U;
    owner->last_health_ms = 61000U;
    facts->now_ms = 61000U;
    facts->local_observed_at_ms = 60999U;
    facts->peer_observed_at_ms = 60999U;
    facts->u5_security_counter = 3U;
    facts->s3_security_counter = 4U;
    memcpy(facts->u5_image_sha256, body + 176U, 32U);
    memcpy(facts->s3_image_sha256, body + 208U, 32U);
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

int main(void) {
    companion_joint_ota_t owner;
    companion_s3_cota_decision_snapshot_t current;
    companion_s3_cota_decision_facts_t facts;
    uint8_t body[264], altered[264];
    fixture(&owner, body, &current, &facts);
    assert(companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));

    unsigned saved = 0U;
    companion_joint_ota_event_t event;
    owner.record.stage = COMPANION_JOINT_OTA_HEALTH;
    owner.record.sequence = 0U;
    owner.health_active = false;
    owner.save = save_record;
    owner.context = &saved;
    for (unsigned sample = 0U; sample <= 60U; ++sample) {
        facts.now_ms = 1000U + sample * 1000U;
        facts.local_observed_at_ms = facts.now_ms;
        facts.peer_observed_at_ms = facts.now_ms;
        assert(companion_s3_cota_health_sample_event(&owner, body, &facts, &event));
        assert(event.new_pair_verified && companion_joint_ota_step(&owner, &event));
    }
    assert(owner.record.stage == COMPANION_JOINT_OTA_CONFIRM && saved == 1U);

    fixture(&owner, body, &current, &facts);
    owner.record.stage = COMPANION_JOINT_OTA_HEALTH;
    owner.health_active = false;
    facts.now_ms = 1000U;
    facts.local_observed_at_ms = 1000U;
    facts.peer_observed_at_ms = 1000U;
    assert(companion_s3_cota_health_sample_event(&owner, body, &facts, &event));
    assert(companion_joint_ota_step(&owner, &event) && owner.health_active);
    facts.now_ms = 2000U;
    facts.local_observed_at_ms = 2000U;
    facts.peer_observed_at_ms = 2000U;
    facts.u5_safe = false;
    assert(companion_s3_cota_health_sample_event(&owner, body, &facts, &event));
    assert(!event.new_pair_verified && companion_joint_ota_step(&owner, &event));
    assert(!owner.health_active);
    facts.u5_safe = true;
    facts.now_ms = 3000U;
    facts.local_observed_at_ms = 3000U;
    facts.peer_observed_at_ms = 3000U;
    assert(companion_s3_cota_health_sample_event(&owner, body, &facts, &event));
    assert(companion_joint_ota_step(&owner, &event));
    assert(owner.healthy_since_ms == 3000U);
    facts.now_ms = 6001U;
    facts.local_observed_at_ms = 6001U;
    facts.peer_observed_at_ms = 6001U;
    assert(companion_s3_cota_health_sample_event(&owner, body, &facts, &event));
    assert(companion_joint_ota_step(&owner, &event));
    assert(owner.healthy_since_ms == 6001U);
    assert(companion_s3_cota_health_sample_event(&owner, NULL, &facts, &event));
    assert(!event.new_pair_verified && companion_joint_ota_step(&owner, &event));
    assert(!owner.health_active);

    fixture(&owner, body, &current, &facts);

    memcpy(altered, body, sizeof(altered));
    altered[12U] ^= 1U;
    assert(!companion_s3_cota_decision_authorized(&owner, body, altered, &current, &facts));
    current.present = true;
    memcpy(current.body, altered, sizeof(altered));
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    memcpy(current.body, body, sizeof(body));
    assert(companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    current.present = false;

    bool *const required[] = {
        &facts.admission_revalidated,
        &facts.session_established,
        &facts.physical_binding_verified,
        &facts.security_facts_verified,
        &facts.s3_candidate_running,
        &facts.u5_candidate_running,
        &facts.new_pair_verified,
        &facts.s3_healthy,
        &facts.u5_healthy,
        &facts.link_healthy,
        &facts.stable_power,
        &facts.u5_safe,
    };
    for (unsigned index = 0U; index < sizeof(required) / sizeof(required[0]); ++index) {
        *required[index] = false;
        assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
        *required[index] = true;
    }
    facts.peer_observed_at_ms = 58000U;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    facts.peer_observed_at_ms = 60999U;
    facts.local_observed_at_ms = 58000U;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    facts.local_observed_at_ms = 60999U;
    facts.u5_image_sha256[0] ^= 1U;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    facts.u5_image_sha256[0] ^= 1U;
    facts.s3_security_counter++;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    facts.s3_security_counter--;
    owner.record.manifest_sha256[0] ^= 1U;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    owner.record.manifest_sha256[0] ^= 1U;
    owner.health_active = false;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    owner.health_active = true;
    owner.record.stage = COMPANION_JOINT_OTA_HEALTH;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    owner.record.stage = COMPANION_JOINT_OTA_CONFIRM;
    facts.now_ms = 60999U;
    assert(!companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));

    fixture(&owner, body, &current, &facts);
    owner.healthy_since_ms = UINT32_MAX - 59999U;
    owner.last_health_ms = 1000U;
    facts.now_ms = 1000U;
    facts.local_observed_at_ms = 999U;
    facts.peer_observed_at_ms = 999U;
    assert(companion_s3_cota_decision_authorized(&owner, body, body, &current, &facts));
    puts("S3 CJD1 decision authorization tests passed");
    return 0;
}
