#include "u5_actuator_task.h"
#include "u5_quadruped_runtime.h"

#include <assert.h>
#include <stdio.h>

typedef struct {
    unsigned enables, disables, frames;
    bool refuse_disable;
    unsigned refuse_disable_at;
} fixture_t;

static bool write_output(void *context, bool enabled) {
    fixture_t *fixture = context;
    if (enabled)
        ++fixture->enables;
    else
        ++fixture->disables;
    return enabled || (!fixture->refuse_disable && fixture->disables != fixture->refuse_disable_at);
}

static bool write_frame(void *context, uint8_t address, const uint8_t *bytes, size_t length) {
    fixture_t *fixture = context;
    (void)address;
    assert(bytes != NULL && length != 0U);
    ++fixture->frames;
    return true;
}

static bool sink(const uint16_t pulses[COMPANION_U5_ACTUATOR_CHANNELS], void *context) {
    (void)pulses;
    (void)context;
    assert(false); /* Bound bridge must own output. */
    return false;
}

static void test_task_cutoff(bool refusal, bool power_loss) {
    fixture_t fixture = {0};
    companion_u5_servo_output_safety_t safety;
    companion_u5_servo_calibration_t calibration;
    assert(companion_u5_servo_output_safety_init(&safety, write_output, &fixture));
    assert(companion_u5_servo_output_safety_mark_configured(&safety));
    assert(companion_u5_servo_calibration_init(&calibration));
    const companion_u5_servo_channel_calibration_t channel = {.direction = 1,
                                                              .min_pulse_us = 500U,
                                                              .neutral_pulse_us = 1500U,
                                                              .max_pulse_us = 2500U,
                                                              .soft_min_deg = -90,
                                                              .soft_max_deg = 90};
    for (unsigned index = 0U; index < COMPANION_U5_SERVO_CALIBRATION_CHANNELS; ++index)
        assert(companion_u5_servo_calibration_set_channel(&calibration, index, &channel));
    assert(companion_u5_servo_output_safety_accept_calibration(&safety, &calibration));
    companion_u5_pca9685_target_adapter_t adapter = {.config = {.i2c_address = 0x40U,
                                                                .oscillator_hz = 25000000U,
                                                                .frame_hz = 50U,
                                                                .min_pulse_us = 500U,
                                                                .max_pulse_us = 2500U},
                                                     .write = write_frame,
                                                     .write_context = &fixture,
                                                     .output_safety = &safety,
                                                     .initialized = true,
                                                     .hardware_attached = true};
    companion_u5_servo_pwm_scheduler_t scheduler;
    companion_u5_pca9685_scheduler_bridge_t bridge;
    assert(companion_u5_servo_pwm_scheduler_init(&scheduler));
    assert(companion_u5_pca9685_scheduler_bridge_init(&bridge, &scheduler, &adapter));
    companion_u5_actuator_config_t config = {
        .max_step_deg = 10, .gait_phase_period_ms = 20U, .command_timeout_ms = 100U};
    for (unsigned index = 0U; index < COMPANION_U5_ACTUATOR_CHANNELS; ++index) {
        config.maximum_deg[index] = 180;
        config.neutral_deg[index] = 90;
    }
    const companion_u5_servo_pwm_config_t pwm = {500U, 2500U, 1500U, 0, 180, {false}};
    companion_u5_actuator_runtime_t runtime;
    companion_u5_actuator_task_t task;
    companion_u5_power_result_t power = {.valid = true,
                                         .state = COMPANION_U5_POWER_NOMINAL,
                                         .high_load_allowed = true,
                                         .rail_voltage_mv = 5000U,
                                         .rail_voltage_valid = true};
    companion_u5_movement_fault_input_t fault = {
        .sensor_valid = true, .link_valid = true, .power_valid = true, .high_load_allowed = true};
    assert(companion_u5_actuator_runtime_init(&runtime, &config));
    assert(companion_u5_actuator_task_init(&task, &runtime, &pwm, 20U, sink, NULL));
    companion_u5_actuator_task_attach_pca9685_bridge(&task, &bridge);
    companion_u5_actuator_task_attach_power(&task, &power);
    companion_u5_actuator_task_attach_fault_input(&task, &fault);
    assert(companion_u5_actuator_task_tick(&task, 1U));
    assert(companion_u5_pca9685_scheduler_bridge_service(&bridge));
    assert(safety.enabled && fixture.enables == 1U && fixture.frames == 1U);
    fixture.refuse_disable = refusal;
    if (power_loss)
        power.valid = power.high_load_allowed = false;
    else
        fault.link_valid = false;
    const bool result = companion_u5_actuator_task_tick(&task, 21U);
    if (result != !refusal) {
        fprintf(stderr,
                "FAIL: cutoff refusal=%d power_loss=%d task_result=%d "
                "inhibit_failed=%d stop_failures=%lu\n",
                refusal, power_loss, result, task.output_inhibit_failed,
                (unsigned long)bridge.neutral_stop_failures);
        assert(result == !refusal);
    }
    assert(task.output_inhibited && task.output_inhibit_failed == refusal);
    assert(task.metrics.sink_failures == (refusal ? 1U : 0U));
    assert(bridge.neutral_stop_failures == (refusal ? 1U : 0U));
    assert(bridge.neutral_stop_events == (refusal ? 0U : 1U));
    assert(runtime.state.emergency_stopped && safety.fault_latched && !safety.enabled);
    assert(adapter.faulted && fixture.disables == 2U && fixture.frames == 1U);
    power.valid = power.high_load_allowed = fault.link_valid = true;
    fixture.refuse_disable = false;
    assert(companion_u5_actuator_task_tick(&task, 41U) == !refusal);
    assert(!companion_u5_servo_output_safety_enable(&safety));
    assert(!companion_u5_pca9685_scheduler_bridge_service(&bridge));
    assert(fixture.enables == 1U && fixture.disables == 2U && fixture.frames == 1U);
}

static void test_runtime_cutoff(bool refusal, bool anomaly_stop) {
    fixture_t fixture = {0};
    companion_u5_servo_output_safety_t safety;
    assert(companion_u5_servo_output_safety_init(&safety, write_output, &fixture));
    companion_u5_quadruped_runtime_t runtime = {0};
    companion_u5_actuator_config_t config = {
        .max_step_deg = 10, .gait_phase_period_ms = 20U, .command_timeout_ms = 100U};
    for (unsigned index = 0U; index < COMPANION_U5_ACTUATOR_CHANNELS; ++index) {
        config.maximum_deg[index] = 180;
        config.neutral_deg[index] = 90;
    }
    const companion_u5_servo_pwm_config_t pwm = {500U, 2500U, 1500U, 0, 180, {false}};
    const companion_u5_pca9685_config_t pca = {0x40U, 25000000U, 50U, 500U, 2500U};
    assert(companion_u5_quadruped_runtime_init(&runtime, &config, &pwm, &pca, write_frame, NULL,
                                               NULL, &fixture, 20U));
    assert(companion_u5_quadruped_runtime_bind_output_safety(&runtime, &safety));
    const unsigned frames = fixture.frames;
    companion_u5_motion_anomaly_t anomaly = {.neutral_requested = true};
    companion_u5_power_result_t power = {0};
    if (anomaly_stop)
        companion_u5_quadruped_runtime_attach_motion_anomaly(&runtime, &anomaly);
    else
        companion_u5_quadruped_runtime_attach_power(&runtime, &power);
    /* Initial disable is call 1. For the task's inhibited cleanup, call 2
     * succeeds and the duplicate caller cleanup call 3 refuses. */
    fixture.refuse_disable_at = refusal ? (anomaly_stop ? 2U : 3U) : 0U;
    const bool result = companion_u5_quadruped_runtime_cycle(&runtime, 1U);
    if (result != !refusal) {
        fprintf(stderr, "FAIL: actual runtime anomaly_stop=%d refusal=%d cycle_result=%d\n",
                anomaly_stop, refusal, result);
        assert(result == !refusal);
    }
    assert(runtime.fault_latched && !runtime.service_required && runtime.adapter.faulted);
    assert(runtime.cycle_failures == (refusal ? 1U : 0U));
    assert(safety.fault_latched && !safety.enabled && fixture.frames == frames);
    assert(!companion_u5_quadruped_runtime_cycle(&runtime, 21U));
    assert(!companion_u5_quadruped_runtime_service(&runtime));
    assert(!companion_u5_servo_output_safety_enable(&safety));
}

int main(void) {
    for (unsigned refusal = 0U; refusal < 2U; ++refusal)
        for (unsigned power_loss = 0U; power_loss < 2U; ++power_loss)
            test_task_cutoff(refusal != 0U, power_loss != 0U);
    for (unsigned refusal = 0U; refusal < 2U; ++refusal)
        for (unsigned anomaly_stop = 0U; anomaly_stop < 2U; ++anomaly_stop)
            test_runtime_cutoff(refusal != 0U, anomaly_stop != 0U);
    puts("PASS: actual power/link loss -> OE callback -> bridge result -> actuator fault metrics; "
         "8 task/runtime scenarios, cutoff failure retained and recovery cannot reenable output");
    return 0;
}
