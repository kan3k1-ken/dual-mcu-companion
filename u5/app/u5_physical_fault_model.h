#ifndef COMPANION_U5_PHYSICAL_FAULT_MODEL_H
#define COMPANION_U5_PHYSICAL_FAULT_MODEL_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t oscillator_hz;
    uint16_t requested_hz;
    uint16_t prescale;
    uint32_t actual_hz;
    bool frequency_valid;
} companion_u5_pwm_fault_result_t;

typedef struct {
    bool mcu_reset;
    bool watchdog_reset;
    bool brownout;
    bool fault_latched;
    bool oe_high;
    bool outputs_disabled;
} companion_u5_oe_fault_result_t;

typedef struct {
    int16_t zero_error_deg;
    int8_t direction;
    int16_t min_deg;
    int16_t max_deg;
    bool valid;
} companion_u5_calibration_fault_result_t;

typedef struct {
    int32_t clearance_um;
    int32_t installation_error_um;
    bool collision;
} companion_u5_mechanical_fault_result_t;

typedef struct {
    uint32_t temperature_cdeg;
    uint32_t trip_cdeg;
    bool thermal_trip;
} companion_u5_thermal_fault_result_t;

typedef struct {
    uint32_t pullup_ohm;
    uint32_t bus_cap_pf;
    uint32_t rise_time_ns;
    uint32_t timeout_us;
    bool electrical_valid;
    bool recovery_required;
} companion_u5_i2c_fault_result_t;

typedef struct {
    uint32_t watchdog_period_ms;
    uint32_t elapsed_ms;
    bool actuator_blocked;
    bool display_blocked;
    bool watchdog_expired;
} companion_u5_watchdog_fault_result_t;

bool companion_u5_pwm_fault_simulate(uint32_t oscillator_hz, uint16_t requested_hz,
                                     companion_u5_pwm_fault_result_t *result);
bool companion_u5_oe_fault_simulate(bool mcu_reset, bool watchdog_reset, bool brownout,
                                    bool fault_latched, bool oe_high,
                                    companion_u5_oe_fault_result_t *result);
bool companion_u5_calibration_fault_validate(int16_t zero_error_deg, int8_t direction,
                                             int16_t min_deg, int16_t max_deg,
                                             companion_u5_calibration_fault_result_t *result);
bool companion_u5_mechanical_fault_simulate(int32_t nominal_clearance_um,
                                            int32_t installation_error_um,
                                            companion_u5_mechanical_fault_result_t *result);
bool companion_u5_thermal_fault_step(uint32_t prior_temperature_cdeg, uint32_t trip_cdeg,
                                     uint32_t current_ma, uint32_t thermal_gain_cdeg_per_a_ms,
                                     uint32_t elapsed_ms,
                                     companion_u5_thermal_fault_result_t *result);
bool companion_u5_i2c_fault_simulate(uint32_t pullup_ohm, uint32_t bus_cap_pf, uint32_t timeout_us,
                                     bool nack_seen, bool stuck_low,
                                     companion_u5_i2c_fault_result_t *result);
bool companion_u5_watchdog_fault_simulate(uint32_t watchdog_period_ms, uint32_t elapsed_ms,
                                          bool actuator_blocked, bool display_blocked,
                                          companion_u5_watchdog_fault_result_t *result);

#endif
