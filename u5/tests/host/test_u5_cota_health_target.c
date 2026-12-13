#include "u5_cota_health_target.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    companion_u5_cota_health_facts_t facts;
    companion_u5_cota_snapshot_t snapshot;
} fixture_t;

static bool read_facts(void *context, uint32_t now_ms, companion_u5_cota_health_facts_t *facts) {
    fixture_t *fixture = context;
    (void)now_ms;
    if (fixture == NULL || facts == NULL) {
        return false;
    }
    *facts = fixture->facts;
    return true;
}

static bool read_snapshot(void *context, uint32_t transaction, uint32_t now_ms,
                          companion_u5_cota_snapshot_t *snapshot) {
    fixture_t *fixture = context;
    (void)now_ms;
    if (fixture == NULL || snapshot == NULL ||
        fixture->snapshot.active_transaction != transaction) {
        return false;
    }
    *snapshot = fixture->snapshot;
    return true;
}

static void initialize_fixture(fixture_t *fixture) {
    memset(fixture, 0, sizeof(*fixture));
    fixture->facts = (companion_u5_cota_health_facts_t){
        .observed_at_ms = 100U,
        .sensor_sample_at_ms = 100U,
        .ui_service_at_ms = 100U,
        .watchdog_service_at_ms = 100U,
        .persistence_service_at_ms = 100U,
        .scheduler_ready = 1U,
        .watchdog_started = 1U,
        .watchdog_state = COMPANION_U5_COTA_HEALTH_TARGET_WATCHDOG_RUNNING,
        .link_present = 1U,
        .link_verified = 1U,
        .link_received_at_ms = 100U,
        .link_transport_ready = 1U,
        .power_valid = 1U,
        .power_nominal = 1U,
        .power_high_load_allowed = 1U,
        .power_sample_at_ms = 100U,
        .motion_binding_ready = 1U,
        .motion_output_inhibited = 1U,
        .motion_sensor_valid = 1U,
        .motion_link_valid = 1U,
        .motion_power_valid = 1U,
        .ui_ready = 1U,
        .lcd_init_complete = 1U,
        .lcd_backlight_enabled = 1U,
        .persistence_ready = 1U,
        .peripheral_available_mask = 0x03U,
        .peripheral_healthy_mask = 0x03U,
    };
    fixture->snapshot = (companion_u5_cota_snapshot_t){
        .flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE,
        .boot_slot = 0U,
        .security_counter = 9U,
        .rollback_floor = 7U,
        .trust_epoch = 2U,
        .active_transaction = 42U,
        .observed_timestamp_ms = 100U,
    };
    memset(fixture->snapshot.image_sha256, 0x11, sizeof(fixture->snapshot.image_sha256));
    memset(fixture->snapshot.trust_sha256, 0x22, sizeof(fixture->snapshot.trust_sha256));
    memset(fixture->snapshot.active_package_sha256, 0x33,
           sizeof(fixture->snapshot.active_package_sha256));
    strcpy(fixture->snapshot.hardware, "STM32U575");
    strcpy(fixture->snapshot.version, "u5-test");
}

static companion_u5_cota_health_target_t initialize_target(fixture_t *fixture) {
    companion_u5_cota_health_target_t target;
    const companion_u5_cota_health_target_config_t config = {
        .read_facts = read_facts,
        .read_snapshot = read_snapshot,
        .context = fixture,
        .snapshot_context = fixture,
        .maximum_age_ms = COMPANION_U5_COTA_HEALTH_TARGET_MAX_AGE_MS,
        .matched_link_peripheral_bit = 0x02U,
    };
    assert(companion_u5_cota_health_target_init(&target, &config));
    return target;
}

static void freeze_for_transaction(fixture_t *fixture, companion_u5_cota_health_target_t *target) {
    uint32_t mask = 0U;
    assert(!companion_u5_cota_health_target_pretrial_baseline(target, &mask));
    assert(!companion_u5_cota_health_target_observe_baseline(target, 100U));
    assert(target->pretrial_observed && !target->baseline_frozen);
    assert(companion_u5_cota_health_target_pretrial_baseline(target, &mask));
    assert(mask == fixture->facts.peripheral_available_mask);
    fixture->facts.admission_transaction = 42U;
    assert(companion_u5_cota_health_target_observe_baseline(target, 101U));
    assert(target->baseline_frozen && target->baseline_transaction == 42U);
    assert(!companion_u5_cota_health_target_pretrial_baseline(target, &mask));
}

static void test_health_and_identity(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    target = initialize_target(&fixture);
    freeze_for_transaction(&fixture, &target);
    assert(!companion_u5_cota_health_target_observe_baseline(&target, 102U));
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(health.valid_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK);
    assert(health.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK);
    assert(health.security_counter == fixture.snapshot.security_counter);
    assert(health.rollback_floor == fixture.snapshot.rollback_floor);
    assert(memcmp(health.package_sha256, fixture.snapshot.active_package_sha256,
                  sizeof(health.package_sha256)) == 0);
    assert(memcmp(health.image_sha256, fixture.snapshot.image_sha256,
                  sizeof(health.image_sha256)) == 0);
}

static void test_baseline_is_not_replaced(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    fixture.facts.peripheral_available_mask = 0x01U;
    target = initialize_target(&fixture);
    assert(!companion_u5_cota_health_target_observe_baseline(&target, 100U));
    fixture.facts.peripheral_available_mask = 0x03U;
    assert(!companion_u5_cota_health_target_observe_baseline(&target, 101U));
    fixture.facts.admission_transaction = 42U;
    assert(companion_u5_cota_health_target_observe_baseline(&target, 102U));
    fixture.facts.peripheral_available_mask = 0x01U;
    fixture.facts.peripheral_healthy_mask = 0x01U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert((health.healthy_mask & COMPANION_U5_COTA_HEALTH_PERIPHERALS) == 0U);
    assert(target.peripheral_baseline_mask == 0x03U);
    fixture.facts.peripheral_available_mask = 0x03U;
    fixture.facts.peripheral_healthy_mask = 0x03U;
    fixture.facts.link_verified = 0U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert((health.healthy_mask & COMPANION_U5_COTA_HEALTH_LINK) == 0U);
}

static void test_reboot_with_existing_admission_cannot_refreeze(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    fixture.facts.admission_transaction = 42U;
    target = initialize_target(&fixture);
    assert(!companion_u5_cota_health_target_observe_baseline(&target, 100U));
    assert(!target.pretrial_observed && !target.baseline_frozen);
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.admission_transaction = 0U;
    assert(!companion_u5_cota_health_target_observe_baseline(&target, 121U));
    fixture.facts.admission_transaction = 43U;
    assert(companion_u5_cota_health_target_observe_baseline(&target, 122U));
    assert(!companion_u5_cota_health_target_read(&target, 42U, 122U, &health));
}

static void test_candidate_requires_persisted_matching_baseline(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    fixture.facts.admission_transaction = 42U;
    fixture.snapshot.flags &= (uint16_t)~COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
    fixture.snapshot.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    fixture.snapshot.candidate_running = true;
    fixture.snapshot.trial_attempts = 1U;
    assert(companion_u5_cota_snapshot_validate(&fixture.snapshot));
    target = initialize_target(&fixture);
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(!companion_u5_cota_health_target_restore_baseline(&target, 0U, 0x03U));
    assert(!companion_u5_cota_health_target_restore_baseline(&target, 42U, 0U));
    assert(companion_u5_cota_health_target_restore_baseline(&target, 42U, 0x03U));
    assert(target.baseline_persisted);
    assert(!companion_u5_cota_health_target_restore_baseline(&target, 42U, 0x01U));
    assert(!companion_u5_cota_health_target_read(&target, 43U, 120U, &health));
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(health.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK);
    fixture.facts.peripheral_healthy_mask = 0x01U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 121U, &health));
    assert((health.healthy_mask & COMPANION_U5_COTA_HEALTH_PERIPHERALS) == 0U);
}

static void test_fresh_faults_and_deadline_recovery(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    target = initialize_target(&fixture);
    freeze_for_transaction(&fixture, &target);
    fixture.facts.scheduler_deadline_misses = 1U;
    fixture.facts.watchdog_started = 0U;
    fixture.facts.link_verified = 0U;
    fixture.facts.power_valid = 0U;
    fixture.facts.motion_active = COMPANION_COTA_USB_BOARD_ONLY ? 0U : 1U;
    fixture.facts.ui_fault = 1U;
    fixture.facts.persistence_fault = 1U;
    fixture.facts.peripheral_healthy_mask = 0x01U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(health.healthy_mask == 0U);
    fixture.facts.scheduler_deadline_misses = 1U;
    fixture.facts.watchdog_started = 1U;
    fixture.facts.link_verified = 1U;
    fixture.facts.power_valid = 1U;
    fixture.facts.motion_active = 0U;
    fixture.facts.ui_fault = 0U;
    fixture.facts.persistence_fault = 0U;
    fixture.facts.peripheral_healthy_mask = 0x03U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 121U, &health));
    assert(health.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK);
}

static void test_unavailable_inputs_fail_closed(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    target = initialize_target(&fixture);
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    freeze_for_transaction(&fixture, &target);
    fixture.facts.observed_at_ms = 1U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 1200U, &health));
    fixture.facts.observed_at_ms = 100U;
    fixture.facts.sensor_sample_at_ms = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.sensor_sample_at_ms = 100U;
    fixture.facts.ui_service_at_ms = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.ui_service_at_ms = 100U;
    fixture.facts.watchdog_service_at_ms = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.watchdog_service_at_ms = 100U;
    fixture.facts.persistence_service_at_ms = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.persistence_service_at_ms = 100U;
    fixture.facts.link_received_at_ms = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.link_received_at_ms = 100U;
    fixture.facts.power_sample_at_ms = 121U;
#if COMPANION_COTA_USB_BOARD_ONLY == 0
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
#else
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
#endif
    fixture.facts.power_sample_at_ms = 100U;
    fixture.facts.scheduler_deadline_misses = 1U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.scheduler_deadline_misses = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 121U, &health));
    fixture.facts.scheduler_deadline_misses = 1U;
    fixture.facts.admission_transaction = 43U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.admission_transaction = 42U;
    fixture.snapshot.active_transaction = 43U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.snapshot.active_transaction = 42U;
    fixture.snapshot.observed_timestamp_ms = 121U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.snapshot.observed_timestamp_ms = 100U;
    fixture.snapshot.flags &= (uint16_t)~COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
    fixture.snapshot.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    fixture.snapshot.candidate_running = true;
    fixture.snapshot.trial_attempts = 1U;
    assert(companion_u5_cota_snapshot_validate(&fixture.snapshot));
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
}

static void test_matched_reverse_snapshot_link_is_bounded(void) {
    fixture_t fixture;
    companion_u5_cota_health_target_t target;
    companion_u5_cota_health_t health;

    initialize_fixture(&fixture);
    target = initialize_target(&fixture);
    freeze_for_transaction(&fixture, &target);
    fixture.facts.link_present = 0U;
    fixture.facts.link_verified = 0U;
    fixture.facts.link_received_at_ms = 0U;
    fixture.facts.peripheral_healthy_mask = 0x01U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(!companion_u5_cota_health_target_read_with_matched_snapshot(&target, 42U, 120U, 0U,
                                                                       &health));
    assert(!companion_u5_cota_health_target_read_with_matched_snapshot(&target, 42U, 120U, 121U,
                                                                       &health));
    assert(companion_u5_cota_health_target_read_with_matched_snapshot(&target, 42U, 120U, 110U,
                                                                      &health));
    assert(health.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK);
    fixture.facts.link_transport_ready = 0U;
    assert(!companion_u5_cota_health_target_read_with_matched_snapshot(&target, 42U, 120U, 110U,
                                                                       &health));
    fixture.facts.link_transport_ready = 1U;
    fixture.facts.peripheral_healthy_mask = 0U;
    assert(companion_u5_cota_health_target_read_with_matched_snapshot(&target, 42U, 120U, 110U,
                                                                      &health));
    assert((health.healthy_mask & COMPANION_U5_COTA_HEALTH_PERIPHERALS) == 0U);
    fixture.facts.peripheral_healthy_mask = 0x01U;
    fixture.facts.power_valid = 0U;
    assert(companion_u5_cota_health_target_read_with_matched_snapshot(&target, 42U, 120U, 110U,
                                                                      &health));
    assert((health.healthy_mask & COMPANION_U5_COTA_HEALTH_POWER) == 0U);
}

static void test_compiled_policy_and_usb_inhibition(void) {
    fixture_t fixture;
    companion_u5_cota_health_t health, decoded;
    uint8_t wire[COMPANION_U5_COTA_HEALTH_BYTES];
    initialize_fixture(&fixture);
    companion_u5_cota_health_target_t target = initialize_target(&fixture);
    freeze_for_transaction(&fixture, &target);
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(companion_u5_cota_health_encode(&health, wire, sizeof(wire)));
    assert(wire[4U] == COMPANION_U5_COTA_HEALTH_SCHEMA);
    assert(companion_u5_cota_health_decode(wire, sizeof(wire), &decoded));
    wire[4U] = (uint8_t)(3U - COMPANION_U5_COTA_HEALTH_SCHEMA);
    assert(!companion_u5_cota_health_decode(wire, sizeof(wire), &decoded));
    wire[4U] = COMPANION_U5_COTA_HEALTH_SCHEMA;
    wire[8U] ^= 0x18U;
    assert(!companion_u5_cota_health_decode(wire, sizeof(wire), &decoded));
#if COMPANION_COTA_USB_BOARD_ONLY == 1
    fixture.facts.power_valid = 0U;
    fixture.facts.power_nominal = 0U;
    fixture.facts.power_high_load_allowed = 0U;
    fixture.facts.power_sample_at_ms = 0U;
    fixture.facts.motion_power_valid = 0U;
    fixture.facts.movement_fault = 1U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert(health.healthy_mask == 0xe7U && health.valid_mask == 0xe7U);
    health.healthy_mask |= COMPANION_U5_COTA_HEALTH_POWER;
    assert(!companion_u5_cota_health_validate(&health));
    fixture.facts.motion_authorized = 1U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.motion_authorized = 0U;
    fixture.facts.motion_active = 1U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.motion_active = 0U;
    fixture.facts.motion_output_inhibited = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    fixture.facts.motion_output_inhibited = 1U;
    fixture.facts.motion_binding_ready = 0U;
    assert(!companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
#else
    fixture.facts.power_valid = 0U;
    assert(companion_u5_cota_health_target_read(&target, 42U, 120U, &health));
    assert((health.healthy_mask & COMPANION_U5_COTA_HEALTH_POWER) == 0U);
#endif
}

int main(void) {
    test_compiled_policy_and_usb_inhibition();
    test_health_and_identity();
    test_baseline_is_not_replaced();
    test_reboot_with_existing_admission_cannot_refreeze();
    test_candidate_requires_persisted_matching_baseline();
    test_fresh_faults_and_deadline_recovery();
    test_unavailable_inputs_fail_closed();
    test_matched_reverse_snapshot_link_is_bounded();
    return 0;
}
