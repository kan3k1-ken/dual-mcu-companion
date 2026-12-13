#ifndef COMPANION_U5_POWER_POLICY_H
#define COMPANION_U5_POWER_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_POWER_BATTERY_SCALE (1000U)
#define COMPANION_U5_POWER_LOW_BATTERY_PER_MILLE (200U)

typedef enum {
    COMPANION_U5_POWER_UNKNOWN = 0,
    COMPANION_U5_POWER_NOMINAL,
    COMPANION_U5_POWER_LOW_BATTERY,
    COMPANION_U5_POWER_THERMAL_TRIP,
    COMPANION_U5_POWER_OVERCURRENT_TRIP,
    COMPANION_U5_POWER_COUNT
} companion_u5_power_state_t;

typedef struct {
    bool sample_valid;
    bool external_power_present;
    uint16_t battery_per_mille;
    bool thermal_trip;
    bool overcurrent_trip;
    uint16_t rail_voltage_mv;
    uint16_t rail_current_ma;
    bool rail_voltage_valid;
    bool rail_sample_fresh;
    bool rail_voltage_calibrated;
    bool rail_voltage_saturated;
    bool rail_voltage_drifted;
    uint32_t rail_sampled_at_ms;
    uint32_t rail_maximum_sample_age_ms;
} companion_u5_power_input_t;

typedef struct {
    bool valid;
    companion_u5_power_state_t state;
    bool high_load_allowed;
    uint16_t rail_voltage_mv;
    bool rail_voltage_valid;
} companion_u5_power_result_t;

/*
 * Owner: U5 power-policy task. Evaluates a supplied sampled power snapshot
 * before high-load service admission. It has no ADC, GPIO, RTOS, or I/O side
 * effects; board adapters own measurement and trip detection.
 */
companion_u5_power_result_t companion_u5_power_evaluate(const companion_u5_power_input_t *input);

#endif
