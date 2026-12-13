#ifndef COMPANION_U5_SERVO_LOAD_MODEL_H
#define COMPANION_U5_SERVO_LOAD_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#include "u5_actuator_runtime.h"

typedef struct {
    uint16_t nominal_voltage_mv;
    uint16_t brownout_voltage_mv;
    uint16_t supply_limit_ma;
    uint16_t moving_current_ma;
    uint16_t startup_current_ma;
    uint16_t stall_current_ma;
    uint16_t source_resistance_mohm;
} companion_u5_servo_load_config_t;

typedef struct {
    uint16_t moving_channels;
    uint32_t estimated_current_ma;
    uint32_t estimated_drop_mv;
    uint32_t estimated_voltage_mv;
    bool supply_limit_exceeded;
    bool brownout_risk;
    bool budget_limited;
} companion_u5_servo_load_result_t;

typedef struct {
    uint16_t battery_voltage_mv;
    uint16_t battery_brownout_mv;
    uint16_t battery_current_limit_ma;
    uint16_t battery_resistance_mohm;
} companion_u5_battery_sim_config_t;

typedef struct {
    uint32_t servo_current_ma;
    uint32_t battery_current_ma;
    uint32_t source_drop_mv;
    uint32_t battery_drop_mv;
    uint32_t rail_voltage_mv;
    bool battery_current_limit_exceeded;
    bool brownout_risk;
} companion_u5_battery_sim_result_t;

companion_u5_servo_load_config_t companion_u5_servo_load_default_config(void);

/* Conservative, parameterized electrical model for host-only stress tests. */
bool companion_u5_servo_load_estimate(const companion_u5_servo_load_config_t *config,
                                      const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                      const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                      companion_u5_servo_load_result_t *result);

bool companion_u5_servo_load_plan(const companion_u5_servo_load_config_t *config,
                                  const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                  const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                  uint8_t start_channel,
                                  int16_t planned_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                  companion_u5_servo_load_result_t *result, uint8_t *next_channel);

/* Simulate one 12-servo frame, including injected stalls and battery droop. */
bool companion_u5_servo_battery_simulate(const companion_u5_servo_load_config_t *servo_config,
                                         const companion_u5_battery_sim_config_t *battery_config,
                                         const int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                         const int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS],
                                         uint16_t stalled_mask,
                                         companion_u5_battery_sim_result_t *result);

bool companion_u5_servo_load_supply_limit_for_voltage(
    const companion_u5_servo_load_config_t *config, uint16_t measured_voltage_mv,
    uint16_t *effective_limit_ma);

#endif
