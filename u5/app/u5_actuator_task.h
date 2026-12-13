#ifndef COMPANION_U5_ACTUATOR_TASK_H
#define COMPANION_U5_ACTUATOR_TASK_H

#include <stdbool.h>
#include <stdint.h>
#include "u5_actuator_runtime.h"
#include "u5_servo_pwm.h"
#include "u5_tof_motion_guard.h"
#include "power_policy.h"
#include "u5_movement_fault_model.h"
#include "u5_servo_pwm_scheduler.h"
#include "u5_pca9685_scheduler_bridge.h"
#include "u5_servo_load_model.h"

typedef bool (*companion_u5_servo_pwm_sink_t)(
    const uint16_t pulses_us[COMPANION_U5_ACTUATOR_CHANNELS], void *context);
typedef void (*companion_u5_actuator_fault_fn)(companion_u5_actuator_fault_t fault, void *context);

typedef struct {
    uint32_t ticks;
    uint32_t skipped_ticks;
    uint32_t sink_failures;
    uint32_t fault_notifications;
    uint32_t last_output_ms;
    uint32_t safe_stop_events;
    uint32_t neutral_outputs;
    companion_u5_actuator_fault_t last_fault;
} companion_u5_actuator_task_metrics_t;

typedef struct {
    companion_u5_actuator_runtime_t *actuator;
    companion_u5_servo_pwm_config_t pwm;
    companion_u5_servo_pwm_sink_t sink;
    void *sink_context;
    companion_u5_servo_pwm_scheduler_t *scheduler;
    companion_u5_pca9685_scheduler_bridge_t *pca9685_bridge;
    companion_u5_tof_motion_guard_t *motion_guard;
    const companion_u5_power_result_t *power;
    const companion_u5_movement_fault_input_t *fault_input;
    companion_u5_actuator_fault_fn fault_callback;
    void *fault_context;
    companion_u5_actuator_task_metrics_t metrics;
    uint32_t period_ms;
    uint32_t last_tick_ms;
    bool initialized;
    bool safety_stop_active;
    bool output_inhibited;
    bool output_inhibit_failed;
    bool load_budget_enabled;
    companion_u5_servo_load_config_t load_budget;
    uint8_t load_cursor;
    int16_t load_output_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    bool load_output_valid;
    companion_u5_actuator_fault_t reported_fault;
} companion_u5_actuator_task_t;

bool companion_u5_actuator_task_init(companion_u5_actuator_task_t *task,
                                     companion_u5_actuator_runtime_t *actuator,
                                     const companion_u5_servo_pwm_config_t *pwm, uint32_t period_ms,
                                     companion_u5_servo_pwm_sink_t sink, void *sink_context);
bool companion_u5_actuator_task_tick(companion_u5_actuator_task_t *task, uint32_t now_ms);
void companion_u5_actuator_task_attach_motion_guard(companion_u5_actuator_task_t *task,
                                                    companion_u5_tof_motion_guard_t *guard);
void companion_u5_actuator_task_attach_power(companion_u5_actuator_task_t *task,
                                             const companion_u5_power_result_t *power);
void companion_u5_actuator_task_attach_fault_input(
    companion_u5_actuator_task_t *task, const companion_u5_movement_fault_input_t *input);
void companion_u5_actuator_task_attach_scheduler(companion_u5_actuator_task_t *task,
                                                 companion_u5_servo_pwm_scheduler_t *scheduler);
void companion_u5_actuator_task_attach_pca9685_bridge(
    companion_u5_actuator_task_t *task, companion_u5_pca9685_scheduler_bridge_t *bridge);
void companion_u5_actuator_task_attach_load_budget(companion_u5_actuator_task_t *task,
                                                   const companion_u5_servo_load_config_t *config);
void companion_u5_actuator_task_attach_fault_callback(companion_u5_actuator_task_t *task,
                                                      companion_u5_actuator_fault_fn callback,
                                                      void *context);
bool companion_u5_actuator_task_get_metrics(const companion_u5_actuator_task_t *task,
                                            companion_u5_actuator_task_metrics_t *metrics);

#endif
