#include "u5_low_power_runtime.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

static companion_u5_low_power_runtime_t monitor_runtime(void) {
    companion_u5_low_power_runtime_t runtime;
    companion_u5_low_power_runtime_init(&runtime, 1U);
    assert(companion_u5_low_power_runtime_enter_monitor(&runtime, 2U));
    return runtime;
}

static companion_u5_low_power_standby_conditions_t ready_conditions(void) {
    const uint8_t requested = COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_TIMER) |
                              COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_SENSOR);
    return (companion_u5_low_power_standby_conditions_t){
        .application_quiescent = true,
        .actuator_outputs_safe = true,
        .persistence_quiescent = true,
        .required_wake_sources = requested,
        .ready_wake_sources = requested,
    };
}

static void test_ready_boundary_enters_standby_and_accepts_configured_wake(void) {
    companion_u5_low_power_runtime_t runtime = monitor_runtime();
    companion_u5_low_power_standby_conditions_t conditions = ready_conditions();

    assert(companion_u5_low_power_standby_eligible(&runtime, &conditions));
    assert(companion_u5_low_power_runtime_enter_standby(&runtime, &conditions, 3U));
    assert(runtime.state == COMPANION_U5_POWER_RUNTIME_STANDBY);
    assert(runtime.standby_wake_sources == conditions.required_wake_sources);
    assert(companion_u5_low_power_runtime_wake(&runtime, COMPANION_U5_WAKE_SENSOR, 4U));
    assert(runtime.state == COMPANION_U5_POWER_RUNTIME_WAKE);
    assert(runtime.standby_wake_sources == 0U);
    assert(runtime.wake_count == 1U);
}

static void test_each_quiescence_fact_is_required(void) {
    companion_u5_low_power_runtime_t runtime = monitor_runtime();
    companion_u5_low_power_standby_conditions_t conditions = ready_conditions();

    conditions.application_quiescent = false;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    conditions = ready_conditions();
    conditions.actuator_outputs_safe = false;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    conditions = ready_conditions();
    conditions.persistence_quiescent = false;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    assert(runtime.state == COMPANION_U5_POWER_RUNTIME_MONITOR);
}

static void test_standby_requires_a_ready_external_wake_source(void) {
    companion_u5_low_power_runtime_t runtime = monitor_runtime();
    companion_u5_low_power_standby_conditions_t conditions = ready_conditions();

    conditions.required_wake_sources = COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_TIMER);
    conditions.ready_wake_sources = conditions.required_wake_sources;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));

    conditions = ready_conditions();
    conditions.required_wake_sources =
        COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_SENSOR);
    conditions.ready_wake_sources = conditions.required_wake_sources;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));

    conditions = ready_conditions();
    conditions.required_wake_sources |= COMPANION_U5_WAKE_SOURCE_MASK(COMPANION_U5_WAKE_USER);
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));

    conditions = ready_conditions();
    conditions.required_wake_sources |= (uint8_t)(1U << 7U);
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    conditions = ready_conditions();
    conditions.ready_wake_sources |= (uint8_t)(1U << 7U);
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
}

static void test_fault_wrong_state_and_uninitialized_runtime_reject(void) {
    companion_u5_low_power_runtime_t runtime = monitor_runtime();
    companion_u5_low_power_standby_conditions_t conditions = ready_conditions();

    runtime.fault_latched = true;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    runtime.fault_latched = false;
    runtime.state = COMPANION_U5_POWER_RUNTIME_ACTIVE;
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    runtime = (companion_u5_low_power_runtime_t){0};
    assert(!companion_u5_low_power_standby_eligible(&runtime, &conditions));
    assert(!companion_u5_low_power_standby_eligible(NULL, &conditions));
    assert(!companion_u5_low_power_standby_eligible(&runtime, NULL));
}

static void test_standby_rejects_unrequested_wake_without_mutation(void) {
    companion_u5_low_power_runtime_t runtime = monitor_runtime();
    companion_u5_low_power_standby_conditions_t conditions = ready_conditions();

    assert(companion_u5_low_power_runtime_enter_standby(&runtime, &conditions, 3U));
    assert(!companion_u5_low_power_runtime_wake(&runtime, COMPANION_U5_WAKE_USER, 4U));
    assert(!companion_u5_low_power_runtime_wake(&runtime, (companion_u5_wake_reason_t)99, 4U));
    assert(runtime.state == COMPANION_U5_POWER_RUNTIME_STANDBY);
    assert(runtime.wake_count == 0U);
    assert(runtime.last_wake_reason == COMPANION_U5_WAKE_TIMER);
}

static void test_wake_count_saturates_and_sample_compatibility_remains(void) {
    companion_u5_low_power_runtime_t runtime = monitor_runtime();

    assert(companion_u5_low_power_runtime_begin_sample(&runtime, 3U));
    runtime.wake_count = UINT32_MAX;
    assert(companion_u5_low_power_runtime_wake(&runtime, COMPANION_U5_WAKE_TIMER, 4U));
    assert(runtime.wake_count == UINT32_MAX);
}

int main(void) {
    test_ready_boundary_enters_standby_and_accepts_configured_wake();
    test_each_quiescence_fact_is_required();
    test_standby_requires_a_ready_external_wake_source();
    test_fault_wrong_state_and_uninitialized_runtime_reject();
    test_standby_rejects_unrequested_wake_without_mutation();
    test_wake_count_saturates_and_sample_compatibility_remains();
    return 0;
}
