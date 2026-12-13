#include "u5_actuator_task.h"

#include <stddef.h>

bool companion_u5_actuator_task_init(companion_u5_actuator_task_t *task,
                                     companion_u5_actuator_runtime_t *actuator,
                                     const companion_u5_servo_pwm_config_t *pwm, uint32_t period_ms,
                                     companion_u5_servo_pwm_sink_t sink, void *sink_context) {
    if (task == NULL || actuator == NULL || pwm == NULL || sink == NULL || period_ms == 0U)
        return false;
    task->actuator = actuator;
    task->pwm = *pwm;
    task->sink = sink;
    task->sink_context = sink_context;
    task->scheduler = NULL;
    task->pca9685_bridge = NULL;
    task->motion_guard = NULL;
    task->power = NULL;
    task->fault_input = NULL;
    task->fault_callback = NULL;
    task->fault_context = NULL;
    task->metrics = (companion_u5_actuator_task_metrics_t){0};
    task->period_ms = period_ms;
    task->last_tick_ms = 0U;
    task->safety_stop_active = false;
    task->output_inhibited = false;
    task->output_inhibit_failed = false;
    task->reported_fault = COMPANION_U5_ACTUATOR_FAULT_NONE;
    task->load_budget_enabled = false;
    task->load_budget = (companion_u5_servo_load_config_t){0};
    task->load_cursor = 0U;
    task->load_output_valid = false;
    task->initialized = true;
    return true;
}

bool companion_u5_actuator_task_tick(companion_u5_actuator_task_t *task, uint32_t now_ms) {
    companion_u5_actuator_state_t state;
    uint16_t pulses[COMPANION_U5_ACTUATOR_CHANNELS];
    int16_t planned_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    companion_u5_servo_load_config_t frame_load_budget;
    bool planned_load_frame = false;
    bool safety_stop_requested = false;
    if (task == NULL || !task->initialized || task->actuator == NULL)
        return false;
    if (task->last_tick_ms != 0U && (uint32_t)(now_ms - task->last_tick_ms) < task->period_ms) {
        task->metrics.skipped_ticks++;
        return false;
    }
    task->last_tick_ms = now_ms;
    if (task->fault_input != NULL && companion_u5_movement_fault_evaluate(task->fault_input) !=
                                         COMPANION_U5_MOVEMENT_FAULT_NONE) {
        safety_stop_requested = true;
        companion_u5_actuator_emergency_stop(task->actuator);
    }
    if (task->power != NULL && (!task->power->valid || !task->power->high_load_allowed)) {
        safety_stop_requested = true;
        companion_u5_actuator_emergency_stop(task->actuator);
    }
    if (task->power != NULL && task->power->rail_voltage_mv != 0U &&
        !task->power->rail_voltage_valid) {
        safety_stop_requested = true;
        companion_u5_actuator_emergency_stop(task->actuator);
    }
    if (task->motion_guard != NULL &&
        (companion_u5_tof_motion_guard_speed_permille(task->motion_guard) == 0U)) {
        safety_stop_requested = true;
        companion_u5_actuator_emergency_stop(task->actuator);
    }
    if (safety_stop_requested && !task->safety_stop_active && task->pca9685_bridge != NULL) {
        task->output_inhibited = true;
        if (!companion_u5_pca9685_scheduler_bridge_stop_neutral(task->pca9685_bridge)) {
            task->output_inhibit_failed = true;
            task->metrics.sink_failures++;
        }
    }
    if (safety_stop_requested && !task->safety_stop_active)
        task->metrics.safe_stop_events++;
    task->safety_stop_active = safety_stop_requested;
    (void)companion_u5_actuator_step(task->actuator, now_ms);
    if (!companion_u5_actuator_read(task->actuator, &state))
        return false;
    task->metrics.ticks++;
    if (state.fault != COMPANION_U5_ACTUATOR_FAULT_NONE && state.fault != task->reported_fault &&
        task->fault_callback != NULL) {
        task->fault_callback(state.fault, task->fault_context);
        task->metrics.fault_notifications++;
    }
    task->reported_fault = state.fault;
    task->metrics.last_fault = state.fault;
    if (!companion_u5_servo_pwm_angles_to_pulses(&task->pwm, state.current_deg, pulses)) {
        return false;
    }
    if (task->load_budget_enabled && !task->output_inhibited) {
        companion_u5_servo_load_result_t load_result;
        uint8_t next_cursor;
        frame_load_budget = task->load_budget;
        if (task->power != NULL && task->power->rail_voltage_valid &&
            !companion_u5_servo_load_supply_limit_for_voltage(&frame_load_budget,
                                                              task->power->rail_voltage_mv,
                                                              &frame_load_budget.supply_limit_ma))
            return false;
        if (!task->load_output_valid) {
            for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i)
                task->load_output_deg[i] = state.current_deg[i];
            task->load_output_valid = true;
        }
        /* Admit only this tick's already-interpolated step.  The planner must
         * never bypass the actuator runtime's max-step limit. */
        if (!companion_u5_servo_load_plan(&frame_load_budget, task->load_output_deg,
                                          state.current_deg, task->load_cursor, planned_deg,
                                          &load_result, &next_cursor))
            return false;
        task->load_cursor = next_cursor;
        planned_load_frame = true;
        if (!companion_u5_servo_pwm_angles_to_pulses(&task->pwm, planned_deg, pulses))
            return false;
    }
    if (state.gait == COMPANION_U5_GAIT_STOP || state.emergency_stopped)
        task->metrics.neutral_outputs++;
    if (task->output_inhibited) {
        task->metrics.last_output_ms = now_ms;
        return !task->output_inhibit_failed;
    }
    if ((task->scheduler != NULL &&
         !companion_u5_servo_pwm_scheduler_submit_pulses(task->scheduler, pulses, now_ms)) ||
        (task->scheduler == NULL && !task->sink(pulses, task->sink_context))) {
        task->metrics.sink_failures++;
        return false;
    }
    if (planned_load_frame) {
        for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i)
            task->load_output_deg[i] = planned_deg[i];
    }
    task->metrics.last_output_ms = now_ms;
    return true;
}

void companion_u5_actuator_task_attach_scheduler(companion_u5_actuator_task_t *task,
                                                 companion_u5_servo_pwm_scheduler_t *scheduler) {
    if (task != NULL && task->initialized)
        task->scheduler = scheduler;
}

void companion_u5_actuator_task_attach_pca9685_bridge(
    companion_u5_actuator_task_t *task, companion_u5_pca9685_scheduler_bridge_t *bridge) {
    if (task != NULL && task->initialized) {
        task->pca9685_bridge = bridge;
        if (bridge != NULL)
            task->scheduler = bridge->scheduler;
    }
}

void companion_u5_actuator_task_attach_load_budget(companion_u5_actuator_task_t *task,
                                                   const companion_u5_servo_load_config_t *config) {
    if (task == NULL || !task->initialized)
        return;
    if (config == NULL) {
        task->load_budget_enabled = false;
        return;
    }
    task->load_budget = *config;
    task->load_cursor = 0U;
    task->load_output_valid = false;
    task->load_budget_enabled = true;
}

void companion_u5_actuator_task_attach_power(companion_u5_actuator_task_t *task,
                                             const companion_u5_power_result_t *power) {
    if (task != NULL && task->initialized)
        task->power = power;
}

void companion_u5_actuator_task_attach_fault_input(
    companion_u5_actuator_task_t *task, const companion_u5_movement_fault_input_t *input) {
    if (task != NULL && task->initialized)
        task->fault_input = input;
}

void companion_u5_actuator_task_attach_fault_callback(companion_u5_actuator_task_t *task,
                                                      companion_u5_actuator_fault_fn callback,
                                                      void *context) {
    if (task != NULL && task->initialized) {
        task->fault_callback = callback;
        task->fault_context = context;
    }
}

bool companion_u5_actuator_task_get_metrics(const companion_u5_actuator_task_t *task,
                                            companion_u5_actuator_task_metrics_t *metrics) {
    if (task == NULL || metrics == NULL || !task->initialized)
        return false;
    *metrics = task->metrics;
    return true;
}

void companion_u5_actuator_task_attach_motion_guard(companion_u5_actuator_task_t *task,
                                                    companion_u5_tof_motion_guard_t *guard) {
    if (task != NULL && task->initialized)
        task->motion_guard = guard;
}
