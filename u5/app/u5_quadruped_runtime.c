#include "u5_quadruped_runtime.h"

#include <stddef.h>

static bool discard_sink(const uint16_t pulses[COMPANION_U5_ACTUATOR_CHANNELS], void *context) {
    (void)pulses;
    (void)context;
    return true;
}

bool companion_u5_quadruped_runtime_init_deferred(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_actuator_config_t *actuator_config,
    const companion_u5_servo_pwm_config_t *pwm_config,
    const companion_u5_pca9685_config_t *pca_config, uint32_t period_ms) {
    if (runtime == NULL)
        return false;
    *runtime = (companion_u5_quadruped_runtime_t){0};
    if (actuator_config == NULL || pwm_config == NULL || pca_config == NULL || period_ms == 0U ||
        !companion_u5_actuator_runtime_init(&runtime->actuator, actuator_config) ||
        !companion_u5_servo_pwm_scheduler_init(&runtime->scheduler) ||
        !companion_u5_pca9685_target_adapter_init_deferred(&runtime->adapter, pca_config) ||
        !companion_u5_pca9685_scheduler_bridge_init(&runtime->bridge, &runtime->scheduler,
                                                    &runtime->adapter) ||
        !companion_u5_actuator_task_init(&runtime->task, &runtime->actuator, pwm_config, period_ms,
                                         discard_sink, NULL)) {
        runtime->fault_latched = true;
        return false;
    }
    companion_u5_actuator_task_attach_pca9685_bridge(&runtime->task, &runtime->bridge);
    companion_u5_servo_load_config_t load_config = companion_u5_servo_load_default_config();
    companion_u5_actuator_task_attach_load_budget(&runtime->task, &load_config);
    *runtime = (companion_u5_quadruped_runtime_t){.actuator = runtime->actuator,
                                                  .scheduler = runtime->scheduler,
                                                  .adapter = runtime->adapter,
                                                  .bridge = runtime->bridge,
                                                  .task = runtime->task,
                                                  .initialized = true};
    return true;
}

bool companion_u5_quadruped_runtime_attach_pca9685_hardware(
    companion_u5_quadruped_runtime_t *runtime, companion_u5_pca9685_write_fn write,
    companion_u5_pca9685_read_fn read, companion_u5_pca9685_delay_us_fn delay_us, void *context) {
    if (runtime == NULL || !runtime->initialized || runtime->fault_latched ||
        !companion_u5_pca9685_target_adapter_attach_hardware(&runtime->adapter, write, read,
                                                             delay_us, context))
        return false;
    runtime->bridge.adapter = &runtime->adapter;
    return true;
}

bool companion_u5_quadruped_runtime_init(companion_u5_quadruped_runtime_t *runtime,
                                         const companion_u5_actuator_config_t *actuator_config,
                                         const companion_u5_servo_pwm_config_t *pwm_config,
                                         const companion_u5_pca9685_config_t *pca_config,
                                         companion_u5_pca9685_write_fn write,
                                         companion_u5_pca9685_read_fn read,
                                         companion_u5_pca9685_delay_us_fn delay_us,
                                         void *io_context, uint32_t period_ms) {
    if (runtime == NULL)
        return false;

    /* Establish a fail-closed object state before touching any dependency. */
    *runtime = (companion_u5_quadruped_runtime_t){0};

    if (actuator_config == NULL || pwm_config == NULL || pca_config == NULL || write == NULL ||
        period_ms == 0U ||
        !companion_u5_actuator_runtime_init(&runtime->actuator, actuator_config) ||
        !companion_u5_servo_pwm_scheduler_init(&runtime->scheduler) ||
        !companion_u5_pca9685_target_adapter_init_ex(&runtime->adapter, pca_config, write, read,
                                                     delay_us, io_context) ||
        !companion_u5_pca9685_scheduler_bridge_init(&runtime->bridge, &runtime->scheduler,
                                                    &runtime->adapter) ||
        !companion_u5_actuator_task_init(&runtime->task, &runtime->actuator, pwm_config, period_ms,
                                         discard_sink, NULL)) {
        runtime->fault_latched = true;
        runtime->service_required = false;
        return false;
    }
    companion_u5_actuator_task_attach_pca9685_bridge(&runtime->task, &runtime->bridge);
    companion_u5_servo_load_config_t load_config = companion_u5_servo_load_default_config();
    companion_u5_actuator_task_attach_load_budget(&runtime->task, &load_config);
    *runtime = (companion_u5_quadruped_runtime_t){.actuator = runtime->actuator,
                                                  .scheduler = runtime->scheduler,
                                                  .adapter = runtime->adapter,
                                                  .bridge = runtime->bridge,
                                                  .task = runtime->task,
                                                  .initialized = true};
    return true;
}

bool companion_u5_quadruped_runtime_start_gait(companion_u5_quadruped_runtime_t *runtime,
                                               companion_u5_gait_t gait,
                                               const companion_u5_gait_parameters_t *parameters,
                                               uint32_t now_ms) {
    if (runtime == NULL || !runtime->initialized || runtime->fault_latched || parameters == NULL)
        return false;
    return companion_u5_actuator_start_gait_with_parameters(&runtime->actuator, gait, parameters,
                                                            now_ms);
}

bool companion_u5_quadruped_runtime_cycle(companion_u5_quadruped_runtime_t *runtime,
                                          uint32_t now_ms) {
    if (runtime == NULL || !runtime->initialized || runtime->fault_latched)
        return false;
    if (runtime->motion_anomaly != NULL && runtime->motion_anomaly->neutral_requested) {
        runtime->fault_latched = true;
        runtime->service_required = false;
        if (!companion_u5_pca9685_scheduler_bridge_abort(&runtime->bridge)) {
            runtime->cycle_failures++;
            return false;
        }
        return true;
    }
    runtime->cycles++;
    if (runtime->task.last_tick_ms != 0U &&
        (uint32_t)(now_ms - runtime->task.last_tick_ms) < runtime->task.period_ms) {
        /* A scheduler wake-up before the 20 ms deadline is a benign skip. */
        (void)companion_u5_actuator_task_tick(&runtime->task, now_ms);
        return true;
    }
    if (!companion_u5_actuator_task_tick(&runtime->task, now_ms)) {
        runtime->cycle_failures++;
        runtime->fault_latched = true;
        runtime->service_required = false;
        companion_u5_pca9685_scheduler_bridge_abort(&runtime->bridge);
        return false;
    }
    if (runtime->task.output_inhibited) {
        runtime->fault_latched = true;
        runtime->service_required = false;
        if (!companion_u5_pca9685_scheduler_bridge_abort(&runtime->bridge)) {
            runtime->cycle_failures++;
            return false;
        }
        return true;
    }
    runtime->service_required = true;
    return true;
}

bool companion_u5_quadruped_runtime_submit_quadruped_3dof_motion(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_output_t *motion, uint32_t sequence,
    uint32_t issued_at_ms) {
    companion_u5_actuator_command_t command = {0};
    if (runtime == NULL || motion == NULL || !runtime->initialized || runtime->fault_latched ||
        sequence == 0U ||
        !companion_u5_quadruped_3dof_motion_to_actuator_angles(motion, command.target_deg))
        return false;
    /* Do not accept a new motion target while an attached safety input already
     * says the next output must be neutral. The normal task cycle still owns
     * the actual latch and neutral-frame publication. */
    if ((runtime->task.fault_input != NULL &&
         companion_u5_movement_fault_evaluate(runtime->task.fault_input) !=
             COMPANION_U5_MOVEMENT_FAULT_NONE) ||
        (runtime->task.power != NULL &&
         (!runtime->task.power->valid || !runtime->task.power->high_load_allowed)) ||
        !runtime->adapter.hardware_attached ||
        (runtime->task.motion_guard != NULL &&
         companion_u5_tof_motion_guard_speed_permille(runtime->task.motion_guard) == 0U))
        return false;
    if (runtime->motion_anomaly != NULL && runtime->motion_anomaly->neutral_requested)
        return false;
    command.sequence = sequence;
    command.issued_at_ms = issued_at_ms;
    command.timeout_ms = runtime->actuator.config.command_timeout_ms;
    return companion_u5_actuator_submit(&runtime->actuator, &command);
}

bool companion_u5_quadruped_runtime_cycle_quadruped_3dof(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, uint32_t sequence, uint32_t now_ms) {
    return companion_u5_quadruped_runtime_cycle_quadruped_3dof_attitude(
        runtime, motion_config, scheduler, NULL, sequence, now_ms);
}

bool companion_u5_quadruped_runtime_cycle_quadruped_3dof_attitude(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, const companion_u5_attitude_compensation_t *attitude,
    uint32_t sequence, uint32_t now_ms) {
    return companion_u5_quadruped_runtime_cycle_quadruped_3dof_differential_attitude(
        runtime, motion_config, scheduler, 0, 1000000.0f, attitude, sequence, now_ms);
}

bool companion_u5_quadruped_runtime_cycle_quadruped_3dof_differential_attitude(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, int16_t turn_permille, float turn_radius_mm,
    const companion_u5_attitude_compensation_t *attitude, uint32_t sequence, uint32_t now_ms) {
    companion_u5_quadruped_3dof_motion_output_t motion;
    if (runtime == NULL || motion_config == NULL || scheduler == NULL || sequence == 0U ||
        !companion_u5_gait_scheduler_tick(scheduler, now_ms) ||
        (attitude != NULL
             ? !companion_u5_quadruped_3dof_motion_sample_scheduler_differential_attitude(
                   motion_config, scheduler, turn_permille, turn_radius_mm, attitude, now_ms,
                   &motion)
             : !companion_u5_quadruped_3dof_motion_sample_scheduler(motion_config, scheduler,
                                                                    &motion)) ||
        !companion_u5_quadruped_runtime_submit_quadruped_3dof_motion(runtime, &motion, sequence,
                                                                     now_ms))
        return false;
    return companion_u5_quadruped_runtime_cycle(runtime, now_ms);
}

bool companion_u5_quadruped_runtime_service(companion_u5_quadruped_runtime_t *runtime) {
    bool result;
    if (runtime == NULL || !runtime->initialized || !runtime->service_required ||
        runtime->fault_latched)
        return false;
    runtime->service_calls++;
    result = companion_u5_pca9685_scheduler_bridge_service(&runtime->bridge);
    if (!result) {
        runtime->service_failures++;
        runtime->fault_latched = true;
        companion_u5_pca9685_scheduler_bridge_abort(&runtime->bridge);
        runtime->service_required = false;
        return false;
    }
    runtime->service_required = false;
    return true;
}

void companion_u5_quadruped_runtime_attach_load_budget(
    companion_u5_quadruped_runtime_t *runtime, const companion_u5_servo_load_config_t *config) {
    if (runtime != NULL && runtime->initialized)
        companion_u5_actuator_task_attach_load_budget(&runtime->task, config);
}

void companion_u5_quadruped_runtime_attach_fault_input(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_movement_fault_input_t *fault_input) {
    if (runtime != NULL && runtime->initialized)
        companion_u5_actuator_task_attach_fault_input(&runtime->task, fault_input);
}

void companion_u5_quadruped_runtime_attach_power(companion_u5_quadruped_runtime_t *runtime,
                                                 const companion_u5_power_result_t *power) {
    if (runtime != NULL && runtime->initialized)
        companion_u5_actuator_task_attach_power(&runtime->task, power);
}

bool companion_u5_quadruped_runtime_get_task_metrics(
    const companion_u5_quadruped_runtime_t *runtime,
    companion_u5_actuator_task_metrics_t *metrics) {
    if (runtime == NULL || !runtime->initialized)
        return false;
    return companion_u5_actuator_task_get_metrics(&runtime->task, metrics);
}

bool companion_u5_quadruped_runtime_bind_output_safety(
    companion_u5_quadruped_runtime_t *runtime, companion_u5_servo_output_safety_t *output_safety) {
    if (runtime == NULL || !runtime->initialized || runtime->fault_latched)
        return false;
    if (!companion_u5_pca9685_target_adapter_bind_output_safety(&runtime->adapter, output_safety)) {
        runtime->fault_latched = true;
        runtime->service_required = false;
        companion_u5_pca9685_scheduler_bridge_abort(&runtime->bridge);
        return false;
    }
    return true;
}

void companion_u5_quadruped_runtime_attach_motion_anomaly(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_motion_anomaly_t *motion_anomaly) {
    if (runtime != NULL && runtime->initialized)
        runtime->motion_anomaly = motion_anomaly;
}
