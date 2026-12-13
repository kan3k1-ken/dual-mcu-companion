#include "u5_cota_health_target.h"

#include <string.h>

static bool fresh(uint32_t now_ms, uint32_t observed_at_ms, uint32_t maximum_age_ms) {
    const uint32_t age = now_ms - observed_at_ms;

    return now_ms != 0U && observed_at_ms != 0U && (int32_t)age >= 0 && age <= maximum_age_ms;
}

static bool required_callbacks(const companion_u5_cota_health_target_config_t *config) {
    return config != NULL && config->read_facts != NULL && config->read_snapshot != NULL &&
           config->maximum_age_ms != 0U &&
           config->maximum_age_ms <= COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS &&
           (config->matched_link_peripheral_bit == 0U ||
            (config->matched_link_peripheral_bit & (config->matched_link_peripheral_bit - 1U)) ==
                0U);
}

bool companion_u5_cota_health_target_init(companion_u5_cota_health_target_t *target,
                                          const companion_u5_cota_health_target_config_t *config) {
    if (target == NULL || !required_callbacks(config)) {
        return false;
    }
    *target = (companion_u5_cota_health_target_t){
        .config = *config,
        .initialized = true,
    };
    return true;
}

bool companion_u5_cota_health_target_observe_baseline(companion_u5_cota_health_target_t *target,
                                                      uint32_t now_ms) {
    companion_u5_cota_health_facts_t facts;

    if (target == NULL || !target->initialized || target->baseline_frozen || now_ms == 0U ||
        !target->config.read_facts(target->config.context, now_ms, &facts) ||
        !fresh(now_ms, facts.observed_at_ms, target->config.maximum_age_ms) ||
        !fresh(now_ms, facts.sensor_sample_at_ms, target->config.maximum_age_ms)) {
        return false;
    }
    if (facts.admission_transaction == 0U) {
        target->peripheral_baseline_mask |= facts.peripheral_available_mask;
        target->pretrial_observed = target->peripheral_baseline_mask != 0U;
        return false;
    }
    if (!target->pretrial_observed) {
        return false;
    }
    target->baseline_transaction = facts.admission_transaction;
    target->last_runtime_deadline_misses = facts.scheduler_deadline_misses;
    target->last_ui_deadline_misses = facts.ui_deadline_misses;
    target->baseline_frozen = true;
    return true;
}

bool companion_u5_cota_health_target_pretrial_baseline(const void *context, uint32_t *mask) {
    const companion_u5_cota_health_target_t *target = context;
    if (target == NULL || !target->initialized || !target->pretrial_observed ||
        target->baseline_frozen || target->peripheral_baseline_mask == 0U || mask == NULL) {
        return false;
    }
    *mask = target->peripheral_baseline_mask;
    return true;
}

bool companion_u5_cota_health_target_restore_baseline(companion_u5_cota_health_target_t *target,
                                                      uint32_t transaction, uint32_t mask) {
    if (target == NULL || !target->initialized || target->pretrial_observed ||
        target->baseline_frozen || transaction == 0U || mask == 0U) {
        return false;
    }
    target->peripheral_baseline_mask = mask;
    target->baseline_transaction = transaction;
    target->pretrial_observed = true;
    target->baseline_frozen = true;
    target->baseline_persisted = true;
    return true;
}

static bool read_health(void *context, uint32_t transaction, uint32_t now_ms,
                        uint32_t matched_received_at_ms, companion_u5_cota_health_t *health) {
    companion_u5_cota_health_target_t *target = context;
    companion_u5_cota_health_facts_t facts;
    companion_u5_cota_snapshot_t snapshot;
    uint32_t healthy_mask = 0U;
    const uint32_t maximum_age_ms = target == NULL ? 0U : target->config.maximum_age_ms;

    if (health != NULL) {
        memset(health, 0, sizeof(*health));
    }
    if (target == NULL || !target->initialized || !target->baseline_frozen || health == NULL ||
        transaction == 0U || transaction != target->baseline_transaction || now_ms == 0U ||
        !target->config.read_facts(target->config.context, now_ms, &facts) ||
        !fresh(now_ms, facts.observed_at_ms, maximum_age_ms) ||
        facts.admission_transaction != transaction ||
        !fresh(now_ms, facts.sensor_sample_at_ms, maximum_age_ms) ||
        !fresh(now_ms, facts.ui_service_at_ms, maximum_age_ms) ||
        !fresh(now_ms, facts.watchdog_service_at_ms, maximum_age_ms) ||
        !fresh(now_ms, facts.persistence_service_at_ms, maximum_age_ms) ||
        !fresh(now_ms,
               matched_received_at_ms == 0U ? facts.link_received_at_ms : matched_received_at_ms,
               maximum_age_ms) ||
        (matched_received_at_ms != 0U && facts.link_transport_ready == 0U) ||
        (!COMPANION_COTA_USB_BOARD_ONLY &&
         !fresh(now_ms, facts.power_sample_at_ms, maximum_age_ms)) ||
        (COMPANION_COTA_USB_BOARD_ONLY &&
         (facts.motion_binding_ready == 0U || facts.motion_authorized != 0U ||
          facts.motion_active != 0U || facts.motion_output_inhibited == 0U)) ||
        facts.scheduler_deadline_misses < target->last_runtime_deadline_misses ||
        facts.ui_deadline_misses < target->last_ui_deadline_misses ||
        !target->config.read_snapshot(target->config.snapshot_context, transaction, now_ms,
                                      &snapshot) ||
        !companion_u5_cota_snapshot_validate(&snapshot) ||
        (snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE) == 0U ||
        (((snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) != 0U) &&
         !target->baseline_persisted) ||
        snapshot.active_transaction != transaction || snapshot.observed_timestamp_ms > UINT32_MAX ||
        !fresh(now_ms, (uint32_t)snapshot.observed_timestamp_ms, maximum_age_ms)) {
        return false;
    }

    if (matched_received_at_ms != 0U) {
        facts.link_present = 1U;
        facts.link_verified = 1U;
        facts.link_received_at_ms = matched_received_at_ms;
        facts.peripheral_healthy_mask |=
            target->config.matched_link_peripheral_bit & facts.peripheral_available_mask;
    }

    if (facts.scheduler_ready != 0U &&
        facts.scheduler_deadline_misses == target->last_runtime_deadline_misses &&
        facts.ui_deadline_misses == target->last_ui_deadline_misses && facts.runtime_fault == 0U) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_SCHEDULER;
    }
    if (facts.watchdog_started != 0U &&
        facts.watchdog_state == COMPANION_U5_COTA_HEALTH_TARGET_WATCHDOG_RUNNING &&
        facts.watchdog_failure_state != COMPANION_U5_COTA_HEALTH_TARGET_WATCHDOG_FAILED &&
        facts.watchdog_starvations == 0U) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_WATCHDOG;
    }
    if (facts.link_present != 0U && facts.link_verified != 0U &&
        fresh(now_ms, facts.link_received_at_ms, maximum_age_ms)) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_LINK;
    }
    if (facts.power_valid != 0U && facts.power_nominal != 0U &&
        facts.power_high_load_allowed != 0U &&
        fresh(now_ms, facts.power_sample_at_ms, maximum_age_ms)) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_POWER;
    }
    if (facts.motion_binding_ready != 0U && facts.motion_active == 0U &&
        facts.movement_fault == 0U && facts.motion_sensor_valid != 0U &&
        facts.motion_link_valid != 0U && facts.motion_power_valid != 0U) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_MOTION;
    }
    if (facts.ui_ready != 0U && facts.ui_fault == 0U && facts.lcd_init_complete != 0U &&
        facts.lcd_backlight_enabled != 0U && facts.lcd_dma_errors == 0U &&
        facts.lcd_spi_error == 0U) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_UI;
    }
    if (facts.persistence_ready != 0U && facts.persistence_fault == 0U) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_PERSISTENCE;
    }
    /* Compare against the frozen mask instead of replacing it with a later
     * availability report. A failed source clears this bit but never changes
     * the startup expectation. */
    if ((facts.peripheral_available_mask & target->peripheral_baseline_mask) ==
            target->peripheral_baseline_mask &&
        (facts.peripheral_healthy_mask & target->peripheral_baseline_mask) ==
            target->peripheral_baseline_mask) {
        healthy_mask |= COMPANION_U5_COTA_HEALTH_PERIPHERALS;
    }

    memset(health, 0, sizeof(*health));
    health->valid_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK;
    health->healthy_mask = healthy_mask & COMPANION_U5_COTA_HEALTH_FACT_MASK;
    health->observed_at_ms = now_ms;
    health->security_counter = snapshot.security_counter;
    health->rollback_floor = snapshot.rollback_floor;
    memcpy(health->package_sha256, snapshot.active_package_sha256, sizeof(health->package_sha256));
    memcpy(health->image_sha256, snapshot.image_sha256, sizeof(health->image_sha256));
    if (!companion_u5_cota_health_validate(health)) {
        memset(health, 0, sizeof(*health));
        return false;
    }
    target->last_runtime_deadline_misses = facts.scheduler_deadline_misses;
    target->last_ui_deadline_misses = facts.ui_deadline_misses;
    return true;
}

bool companion_u5_cota_health_target_read(void *context, uint32_t transaction, uint32_t now_ms,
                                          companion_u5_cota_health_t *health) {
    return read_health(context, transaction, now_ms, 0U, health);
}

bool companion_u5_cota_health_target_read_with_matched_snapshot(
    void *context, uint32_t transaction, uint32_t now_ms, uint32_t received_at_ms,
    companion_u5_cota_health_t *health) {
    if (received_at_ms == 0U) {
        return false;
    }
    return read_health(context, transaction, now_ms, received_at_ms, health);
}
