#include "u5_physical_fault_model.h"

#include <stddef.h>

bool companion_u5_pwm_fault_simulate(uint32_t oscillator_hz, uint16_t requested_hz,
                                     companion_u5_pwm_fault_result_t *result) {
    uint32_t prescale;
    if (result == NULL || oscillator_hz == 0U || requested_hz == 0U)
        return false;
    prescale =
        (oscillator_hz + (uint32_t)requested_hz * 4096U / 2U) / ((uint32_t)requested_hz * 4096U);
    if (prescale == 0U)
        prescale = 1U;
    --prescale;
    if (prescale > 255U)
        return false;
    result->oscillator_hz = oscillator_hz;
    result->requested_hz = requested_hz;
    result->prescale = (uint16_t)prescale;
    result->actual_hz = oscillator_hz / ((prescale + 1U) * 4096U);
    result->frequency_valid = result->actual_hz >= (uint32_t)requested_hz - 1U &&
                              result->actual_hz <= (uint32_t)requested_hz + 1U;
    return true;
}

bool companion_u5_oe_fault_simulate(bool mcu_reset, bool watchdog_reset, bool brownout,
                                    bool fault_latched, bool oe_high,
                                    companion_u5_oe_fault_result_t *result) {
    if (result == NULL)
        return false;
    result->mcu_reset = mcu_reset;
    result->watchdog_reset = watchdog_reset;
    result->brownout = brownout;
    result->fault_latched = fault_latched;
    result->oe_high = oe_high;
    result->outputs_disabled = mcu_reset || watchdog_reset || brownout || fault_latched || oe_high;
    return true;
}

bool companion_u5_calibration_fault_validate(int16_t zero_error_deg, int8_t direction,
                                             int16_t min_deg, int16_t max_deg,
                                             companion_u5_calibration_fault_result_t *result) {
    if (result == NULL)
        return false;
    *result = (companion_u5_calibration_fault_result_t){zero_error_deg, direction, min_deg, max_deg,
                                                        direction == 1 || direction == -1};
    return result->valid && min_deg < max_deg && zero_error_deg >= -30 && zero_error_deg <= 30;
}

bool companion_u5_mechanical_fault_simulate(int32_t nominal_clearance_um,
                                            int32_t installation_error_um,
                                            companion_u5_mechanical_fault_result_t *result) {
    int64_t clearance;
    if (result == NULL || nominal_clearance_um < 0)
        return false;
    clearance = (int64_t)nominal_clearance_um - (int64_t)installation_error_um;
    if (clearance < INT32_MIN || clearance > INT32_MAX)
        return false;
    result->clearance_um = (int32_t)clearance;
    result->installation_error_um = installation_error_um;
    result->collision = result->clearance_um <= 0;
    return true;
}

bool companion_u5_thermal_fault_step(uint32_t prior_temperature_cdeg, uint32_t trip_cdeg,
                                     uint32_t current_ma, uint32_t thermal_gain_cdeg_per_a_ms,
                                     uint32_t elapsed_ms,
                                     companion_u5_thermal_fault_result_t *result) {
    uint64_t rise;
    if (result == NULL || trip_cdeg == 0U || thermal_gain_cdeg_per_a_ms == 0U)
        return false;
    rise = ((uint64_t)current_ma * thermal_gain_cdeg_per_a_ms * elapsed_ms) / 1000U;
    rise += prior_temperature_cdeg;
    result->temperature_cdeg = rise > UINT32_MAX ? UINT32_MAX : (uint32_t)rise;
    result->trip_cdeg = trip_cdeg;
    result->thermal_trip = result->temperature_cdeg >= trip_cdeg;
    return true;
}

bool companion_u5_i2c_fault_simulate(uint32_t pullup_ohm, uint32_t bus_cap_pf, uint32_t timeout_us,
                                     bool nack_seen, bool stuck_low,
                                     companion_u5_i2c_fault_result_t *result) {
    uint64_t rise;
    if (result == NULL || pullup_ohm == 0U || bus_cap_pf == 0U || timeout_us == 0U)
        return false;
    rise = ((uint64_t)pullup_ohm * bus_cap_pf * 8473U) / 10000000U;
    result->pullup_ohm = pullup_ohm;
    result->bus_cap_pf = bus_cap_pf;
    result->rise_time_ns = rise > UINT32_MAX ? UINT32_MAX : (uint32_t)rise;
    result->timeout_us = timeout_us;
    result->electrical_valid = result->rise_time_ns <= 1000U && !nack_seen;
    result->recovery_required = stuck_low || nack_seen;
    return true;
}

bool companion_u5_watchdog_fault_simulate(uint32_t watchdog_period_ms, uint32_t elapsed_ms,
                                          bool actuator_blocked, bool display_blocked,
                                          companion_u5_watchdog_fault_result_t *result) {
    if (result == NULL || watchdog_period_ms == 0U)
        return false;
    *result =
        (companion_u5_watchdog_fault_result_t){watchdog_period_ms, elapsed_ms, actuator_blocked,
                                               display_blocked, elapsed_ms >= watchdog_period_ms};
    return true;
}
