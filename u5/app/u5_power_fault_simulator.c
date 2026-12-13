#include "u5_power_fault_simulator.h"

#include <stddef.h>

static void clear_sample(companion_u5_power_input_t *sample) {
    if (sample != NULL)
        *sample = (companion_u5_power_input_t){0};
}

bool companion_u5_power_fault_simulator_init(
    companion_u5_power_fault_simulator_t *simulator,
    const companion_u5_servo_load_config_t *servo_config,
    const companion_u5_battery_sim_config_t *battery_config, uint16_t battery_per_mille) {
    if (simulator == NULL || servo_config == NULL || battery_config == NULL ||
        battery_per_mille > COMPANION_U5_POWER_BATTERY_SCALE ||
        servo_config->nominal_voltage_mv == 0U ||
        servo_config->brownout_voltage_mv >= servo_config->nominal_voltage_mv ||
        battery_config->battery_voltage_mv == 0U ||
        battery_config->battery_brownout_mv >= battery_config->battery_voltage_mv ||
        battery_config->battery_current_limit_ma == 0U ||
        battery_config->battery_resistance_mohm == 0U) {
        return false;
    }
    *simulator = (companion_u5_power_fault_simulator_t){.servo_config = *servo_config,
                                                        .battery_config = *battery_config,
                                                        .battery_per_mille = battery_per_mille,
                                                        .frame_count = 0U,
                                                        .last_electrical = {0},
                                                        .initialized = true};
    return true;
}

bool companion_u5_power_fault_simulator_step(
    companion_u5_power_fault_simulator_t *simulator,
    const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
    const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS], uint16_t stalled_mask,
    uint32_t fault_flags, companion_u5_power_input_t *sample) {
    companion_u5_battery_sim_result_t electrical;
    if (sample == NULL) {
        return false;
    }
    clear_sample(sample);
    if (simulator == NULL || !simulator->initialized || current_deg == NULL || target_deg == NULL) {
        return false;
    }
    simulator->frame_count++;
    if ((fault_flags &
         (COMPANION_U5_POWER_FAULT_INVALID_SAMPLE | COMPANION_U5_POWER_FAULT_STALE_SAMPLE)) != 0U) {
        return false;
    }
    if (!companion_u5_servo_battery_simulate(&simulator->servo_config, &simulator->battery_config,
                                             current_deg, target_deg, stalled_mask, &electrical)) {
        return false;
    }
    simulator->last_electrical = electrical;
    *sample = (companion_u5_power_input_t){
        .sample_valid = true,
        .external_power_present = (fault_flags & COMPANION_U5_POWER_FAULT_EXTERNAL_POWER) != 0U,
        .battery_per_mille = simulator->battery_per_mille,
        .thermal_trip = (fault_flags & COMPANION_U5_POWER_FAULT_THERMAL_TRIP) != 0U,
        .overcurrent_trip = electrical.battery_current_limit_exceeded ||
                            (fault_flags & COMPANION_U5_POWER_FAULT_OVERCURRENT_TRIP) != 0U,
        .rail_voltage_mv = electrical.rail_voltage_mv > UINT16_MAX
                               ? UINT16_MAX
                               : (uint16_t)electrical.rail_voltage_mv,
        .rail_voltage_valid = true,
        .rail_sample_fresh = true,
        .rail_voltage_calibrated = (fault_flags & COMPANION_U5_POWER_FAULT_ADC_UNCALIBRATED) == 0U,
        .rail_voltage_saturated = (fault_flags & COMPANION_U5_POWER_FAULT_ADC_SATURATED) != 0U,
        .rail_voltage_drifted = (fault_flags & COMPANION_U5_POWER_FAULT_ADC_DRIFTED) != 0U,
        .rail_sampled_at_ms = simulator->frame_count,
        .rail_maximum_sample_age_ms = 1U};
    return true;
}
