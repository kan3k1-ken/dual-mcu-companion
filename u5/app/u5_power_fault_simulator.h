#ifndef COMPANION_U5_POWER_FAULT_SIMULATOR_H
#define COMPANION_U5_POWER_FAULT_SIMULATOR_H

#include "power_policy.h"
#include "u5_servo_load_model.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_POWER_FAULT_NONE = 0U,
    COMPANION_U5_POWER_FAULT_INVALID_SAMPLE = 1U << 0,
    COMPANION_U5_POWER_FAULT_STALE_SAMPLE = 1U << 1,
    COMPANION_U5_POWER_FAULT_THERMAL_TRIP = 1U << 2,
    COMPANION_U5_POWER_FAULT_OVERCURRENT_TRIP = 1U << 3,
    COMPANION_U5_POWER_FAULT_EXTERNAL_POWER = 1U << 4,
    COMPANION_U5_POWER_FAULT_ADC_UNCALIBRATED = 1U << 5,
    COMPANION_U5_POWER_FAULT_ADC_SATURATED = 1U << 6,
    COMPANION_U5_POWER_FAULT_ADC_DRIFTED = 1U << 7
} companion_u5_power_fault_flags_t;

typedef struct {
    companion_u5_servo_load_config_t servo_config;
    companion_u5_battery_sim_config_t battery_config;
    uint16_t battery_per_mille;
    uint32_t frame_count;
    companion_u5_battery_sim_result_t last_electrical;
    bool initialized;
} companion_u5_power_fault_simulator_t;

bool companion_u5_power_fault_simulator_init(
    companion_u5_power_fault_simulator_t *simulator,
    const companion_u5_servo_load_config_t *servo_config,
    const companion_u5_battery_sim_config_t *battery_config, uint16_t battery_per_mille);

/* Produce one complete power sample for a twelve-servo control frame. */
bool companion_u5_power_fault_simulator_step(
    companion_u5_power_fault_simulator_t *simulator,
    const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
    const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS], uint16_t stalled_mask,
    uint32_t fault_flags, companion_u5_power_input_t *sample);

#endif
