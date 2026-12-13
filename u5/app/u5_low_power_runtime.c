#include "u5_low_power_runtime.h"

#include <stddef.h>
static bool valid_reason(companion_u5_wake_reason_t reason) {
    return reason >= COMPANION_U5_WAKE_TIMER && reason <= COMPANION_U5_WAKE_USER;
}
static bool transition(companion_u5_low_power_runtime_t *runtime,
                       companion_u5_power_runtime_state_t expected,
                       companion_u5_power_runtime_state_t next, uint32_t now_ms) {
    if (runtime == NULL || !runtime->initialized || runtime->state != expected)
        return false;
    runtime->state = next;
    runtime->state_since_ms = now_ms;
    return true;
}
void companion_u5_low_power_runtime_init(companion_u5_low_power_runtime_t *runtime,
                                         uint32_t now_ms) {
    if (runtime != NULL)
        *runtime = (companion_u5_low_power_runtime_t){.state = COMPANION_U5_POWER_RUNTIME_ACTIVE,
                                                      .state_since_ms = now_ms,
                                                      .initialized = true};
}
bool companion_u5_low_power_runtime_enter_monitor(companion_u5_low_power_runtime_t *runtime,
                                                  uint32_t now_ms) {
    return transition(runtime, COMPANION_U5_POWER_RUNTIME_ACTIVE,
                      COMPANION_U5_POWER_RUNTIME_MONITOR, now_ms);
}
bool companion_u5_low_power_runtime_begin_sample(companion_u5_low_power_runtime_t *runtime,
                                                 uint32_t now_ms) {
    return transition(runtime, COMPANION_U5_POWER_RUNTIME_MONITOR,
                      COMPANION_U5_POWER_RUNTIME_LOW_POWER_SAMPLE, now_ms);
}

bool companion_u5_low_power_standby_eligible(
    const companion_u5_low_power_runtime_t *runtime,
    const companion_u5_low_power_standby_conditions_t *conditions) {
    if (runtime == NULL || conditions == NULL || !runtime->initialized ||
        runtime->state != COMPANION_U5_POWER_RUNTIME_MONITOR || runtime->fault_latched ||
        !conditions->application_quiescent || !conditions->actuator_outputs_safe ||
        !conditions->persistence_quiescent || conditions->required_wake_sources == 0U ||
        (conditions->required_wake_sources &
         COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_TIMER)) == 0U ||
        (conditions->required_wake_sources & (uint8_t)~COMPANION_U5_WAKE_SOURCE_ALL_MASK) != 0U ||
        (conditions->required_wake_sources & COMPANION_U5_WAKE_SOURCE_EXTERNAL_MASK) == 0U ||
        (conditions->ready_wake_sources & (uint8_t)~COMPANION_U5_WAKE_SOURCE_ALL_MASK) != 0U ||
        (conditions->required_wake_sources & conditions->ready_wake_sources) !=
            conditions->required_wake_sources) {
        return false;
    }
    return true;
}

bool companion_u5_low_power_runtime_enter_standby(
    companion_u5_low_power_runtime_t *runtime,
    const companion_u5_low_power_standby_conditions_t *conditions, uint32_t now_ms) {
    if (!companion_u5_low_power_standby_eligible(runtime, conditions) ||
        !transition(runtime, COMPANION_U5_POWER_RUNTIME_MONITOR, COMPANION_U5_POWER_RUNTIME_STANDBY,
                    now_ms)) {
        return false;
    }
    runtime->standby_wake_sources = conditions->required_wake_sources;
    return true;
}

bool companion_u5_low_power_runtime_wake(companion_u5_low_power_runtime_t *runtime,
                                         companion_u5_wake_reason_t reason, uint32_t now_ms) {
    const bool from_standby =
        runtime != NULL && runtime->state == COMPANION_U5_POWER_RUNTIME_STANDBY;
    const uint8_t reason_mask = valid_reason(reason) ? COMPANION_U5_WAKE_SOURCE_MASK(reason) : 0U;
    if (!valid_reason(reason) || runtime == NULL || !runtime->initialized ||
        (from_standby && (runtime->standby_wake_sources & reason_mask) == 0U) ||
        (!from_standby && runtime->state != COMPANION_U5_POWER_RUNTIME_LOW_POWER_SAMPLE)) {
        return false;
    }
    runtime->state = COMPANION_U5_POWER_RUNTIME_WAKE;
    runtime->state_since_ms = now_ms;
    runtime->standby_wake_sources = 0U;
    runtime->last_wake_reason = reason;
    if (runtime->wake_count < UINT32_MAX) {
        runtime->wake_count++;
    }
    return true;
}
bool companion_u5_low_power_runtime_classify(companion_u5_low_power_runtime_t *runtime, bool alert,
                                             uint32_t now_ms) {
    return transition(
        runtime, COMPANION_U5_POWER_RUNTIME_WAKE,
        alert ? COMPANION_U5_POWER_RUNTIME_ALERT : COMPANION_U5_POWER_RUNTIME_CLASSIFY, now_ms);
}
bool companion_u5_low_power_runtime_recover(companion_u5_low_power_runtime_t *runtime,
                                            bool successful, uint32_t now_ms) {
    if (runtime == NULL || !runtime->initialized ||
        (runtime->state != COMPANION_U5_POWER_RUNTIME_CLASSIFY &&
         runtime->state != COMPANION_U5_POWER_RUNTIME_ALERT))
        return false;
    runtime->fault_latched = !successful;
    runtime->state =
        successful ? COMPANION_U5_POWER_RUNTIME_ACTIVE : COMPANION_U5_POWER_RUNTIME_RECOVER;
    runtime->state_since_ms = now_ms;
    return true;
}

bool companion_u5_low_power_runtime_retry_recovery(companion_u5_low_power_runtime_t *runtime,
                                                   uint32_t now_ms) {
    if (runtime == NULL || !runtime->initialized ||
        runtime->state != COMPANION_U5_POWER_RUNTIME_RECOVER || !runtime->fault_latched)
        return false;
    runtime->state = COMPANION_U5_POWER_RUNTIME_MONITOR;
    runtime->state_since_ms = now_ms;
    return true;
}
