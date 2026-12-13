#include "power_policy.h"
#include "u5_servo_hardware_contract.h"

#include <stddef.h>

static companion_u5_power_result_t unknown_result(void) {
    return (companion_u5_power_result_t){
        .valid = false,
        .state = COMPANION_U5_POWER_UNKNOWN,
        .high_load_allowed = false,
        .rail_voltage_mv = 0U,
        .rail_voltage_valid = false,
    };
}

companion_u5_power_result_t companion_u5_power_evaluate(const companion_u5_power_input_t *input) {
    if (input == NULL || !input->sample_valid || !input->rail_voltage_valid ||
        !input->rail_sample_fresh || !input->rail_voltage_calibrated ||
        input->rail_voltage_saturated || input->rail_voltage_drifted ||
        input->rail_voltage_mv == 0U ||
        input->rail_voltage_mv < COMPANION_U5_SERVO_RAIL_MINIMUM_MV ||
        input->battery_per_mille > COMPANION_U5_POWER_BATTERY_SCALE) {
        return unknown_result();
    }
    if (input->thermal_trip) {
        return (companion_u5_power_result_t){
            .valid = true,
            .state = COMPANION_U5_POWER_THERMAL_TRIP,
            .high_load_allowed = false,
            .rail_voltage_mv = input->rail_voltage_mv,
            .rail_voltage_valid = input->rail_voltage_valid,
        };
    }
    if (input->overcurrent_trip) {
        return (companion_u5_power_result_t){
            .valid = true,
            .state = COMPANION_U5_POWER_OVERCURRENT_TRIP,
            .high_load_allowed = false,
            .rail_voltage_mv = input->rail_voltage_mv,
            .rail_voltage_valid = input->rail_voltage_valid,
        };
    }
    if (!input->external_power_present &&
        input->battery_per_mille < COMPANION_U5_POWER_LOW_BATTERY_PER_MILLE) {
        return (companion_u5_power_result_t){
            .valid = true,
            .state = COMPANION_U5_POWER_LOW_BATTERY,
            .high_load_allowed = false,
            .rail_voltage_mv = input->rail_voltage_mv,
            .rail_voltage_valid = input->rail_voltage_valid,
        };
    }
    return (companion_u5_power_result_t){
        .valid = true,
        .state = COMPANION_U5_POWER_NOMINAL,
        .high_load_allowed = true,
        .rail_voltage_mv = input->rail_voltage_mv,
        .rail_voltage_valid = input->rail_voltage_valid,
    };
}
