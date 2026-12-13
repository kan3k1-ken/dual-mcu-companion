#include "u5_servo_load_model.h"
#include "u5_servo_hardware_contract.h"

#include <stddef.h>

static uint32_t channel_current(const companion_u5_servo_load_config_t *config, int16_t current,
                                int16_t target) {
    int32_t delta = (int32_t)target - current;
    if (delta == 0)
        return 0U;
    return (uint32_t)((delta < 0 ? -delta : delta) >= 8 ? config->startup_current_ma
                                                        : config->moving_current_ma);
}

static uint32_t channel_admission_current(const companion_u5_servo_load_config_t *config,
                                          int16_t current, int16_t target) {
    if (target == current)
        return 0U;
    /* Admission is worst-case by design: a moving servo may encounter a
     * mechanical load immediately after the frame is accepted. */
    return config->stall_current_ma > config->startup_current_ma ? config->stall_current_ma
                                                                 : config->startup_current_ma;
}

companion_u5_servo_load_config_t companion_u5_servo_load_default_config(void) {
    return (companion_u5_servo_load_config_t){
        COMPANION_U5_SERVO_RAIL_NOMINAL_MV,        COMPANION_U5_SERVO_RAIL_MINIMUM_MV,
        COMPANION_U5_SERVO_SUPPLY_ADMISSION_MA,    COMPANION_U5_SERVO_MOVING_CURRENT_MA,
        COMPANION_U5_SERVO_STARTUP_CURRENT_MA,     COMPANION_U5_SERVO_STALL_CURRENT_MA,
        COMPANION_U5_SERVO_SOURCE_RESISTANCE_MOHM,
    };
}

bool companion_u5_servo_load_estimate(const companion_u5_servo_load_config_t *config,
                                      const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                      const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                      companion_u5_servo_load_result_t *result) {
    uint32_t total = 0U;
    uint16_t moving = 0U;
    uint32_t i;
    if (config == NULL || current_deg == NULL || target_deg == NULL || result == NULL ||
        config->nominal_voltage_mv == 0U ||
        config->brownout_voltage_mv >= config->nominal_voltage_mv ||
        config->supply_limit_ma == 0U || config->moving_current_ma == 0U ||
        config->startup_current_ma < config->moving_current_ma ||
        config->stall_current_ma < config->startup_current_ma)
        return false;
    for (i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i) {
        int32_t delta = (int32_t)target_deg[i] - current_deg[i];
        if (delta != 0) {
            moving++;
            /* A large first displacement is modeled as startup/stall-prone. */
            total += channel_current(config, current_deg[i], target_deg[i]);
        }
    }
    result->moving_channels = moving;
    result->estimated_current_ma = total;
    result->estimated_drop_mv = (total * config->source_resistance_mohm) / 1000U;
    result->estimated_voltage_mv = config->nominal_voltage_mv > result->estimated_drop_mv
                                       ? config->nominal_voltage_mv - result->estimated_drop_mv
                                       : 0U;
    result->supply_limit_exceeded = total > config->supply_limit_ma;
    result->brownout_risk = result->estimated_voltage_mv < config->brownout_voltage_mv;
    result->budget_limited = false;
    return true;
}

bool companion_u5_servo_load_plan(const companion_u5_servo_load_config_t *config,
                                  const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                  const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                  uint8_t start_channel,
                                  int16_t planned_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                  companion_u5_servo_load_result_t *result, uint8_t *next_channel) {
    uint32_t total = 0U;
    uint16_t selected = 0U;
    uint16_t requested = 0U;
    uint32_t offset;
    if (config == NULL || current_deg == NULL || target_deg == NULL || planned_deg == NULL ||
        result == NULL || next_channel == NULL || start_channel >= COMPANION_U5_ACTUATOR_CHANNELS ||
        config->nominal_voltage_mv == 0U ||
        config->brownout_voltage_mv >= config->nominal_voltage_mv ||
        config->supply_limit_ma == 0U || config->moving_current_ma == 0U ||
        config->startup_current_ma < config->moving_current_ma ||
        config->stall_current_ma < config->startup_current_ma)
        return false;
    for (offset = 0U; offset < COMPANION_U5_ACTUATOR_CHANNELS; ++offset) {
        uint8_t channel = (uint8_t)((start_channel + offset) % COMPANION_U5_ACTUATOR_CHANNELS);
        uint32_t demand =
            channel_admission_current(config, current_deg[channel], target_deg[channel]);
        planned_deg[channel] = current_deg[channel];
        if (demand != 0U)
            requested++;
        if (demand == 0U || total + demand <= config->supply_limit_ma) {
            planned_deg[channel] = target_deg[channel];
            total += demand;
            if (demand != 0U)
                selected++;
        }
    }
    *next_channel = (uint8_t)((start_channel + 1U) % COMPANION_U5_ACTUATOR_CHANNELS);
    if (!companion_u5_servo_load_estimate(config, current_deg, planned_deg, result))
        return false;
    result->moving_channels = requested;
    result->budget_limited = selected < requested;
    return true;
}

bool companion_u5_servo_battery_simulate(const companion_u5_servo_load_config_t *servo_config,
                                         const companion_u5_battery_sim_config_t *battery_config,
                                         const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                         const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                         uint16_t stalled_mask,
                                         companion_u5_battery_sim_result_t *result) {
    uint32_t servo_current = 0U;
    uint32_t source_drop;
    uint32_t battery_drop;
    if (servo_config == NULL || battery_config == NULL || current_deg == NULL ||
        target_deg == NULL || result == NULL || battery_config->battery_voltage_mv == 0U ||
        battery_config->battery_brownout_mv >= battery_config->battery_voltage_mv ||
        battery_config->battery_current_limit_ma == 0U ||
        battery_config->battery_resistance_mohm == 0U)
        return false;
    for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i) {
        if (current_deg[i] != target_deg[i]) {
            if ((stalled_mask & (uint16_t)(1U << i)) != 0U)
                servo_current += servo_config->stall_current_ma;
            else
                servo_current += channel_current(servo_config, current_deg[i], target_deg[i]);
        }
    }
    source_drop = (servo_current * servo_config->source_resistance_mohm) / 1000U;
    battery_drop = (servo_current * battery_config->battery_resistance_mohm) / 1000U;
    result->servo_current_ma = servo_current;
    result->battery_current_ma = servo_current;
    result->source_drop_mv = source_drop;
    result->battery_drop_mv = battery_drop;
    result->rail_voltage_mv = battery_config->battery_voltage_mv > source_drop + battery_drop
                                  ? battery_config->battery_voltage_mv - source_drop - battery_drop
                                  : 0U;
    result->battery_current_limit_exceeded =
        servo_current > battery_config->battery_current_limit_ma;
    result->brownout_risk = result->rail_voltage_mv < battery_config->battery_brownout_mv;
    return true;
}

bool companion_u5_servo_load_supply_limit_for_voltage(
    const companion_u5_servo_load_config_t *config, uint16_t measured_voltage_mv,
    uint16_t *effective_limit_ma) {
    uint32_t limit;
    if (config == NULL || effective_limit_ma == NULL || config->nominal_voltage_mv == 0U ||
        config->brownout_voltage_mv >= config->nominal_voltage_mv ||
        config->supply_limit_ma == 0U || measured_voltage_mv < config->brownout_voltage_mv)
        return false;
    if (measured_voltage_mv >= config->nominal_voltage_mv) {
        *effective_limit_ma = config->supply_limit_ma;
        return true;
    }
    limit = ((uint32_t)config->supply_limit_ma * measured_voltage_mv) / config->nominal_voltage_mv;
    if (limit < config->moving_current_ma)
        limit = config->moving_current_ma;
    *effective_limit_ma = (uint16_t)limit;
    return true;
}
