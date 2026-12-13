#ifndef COMPANION_U5_QUADRUPED_RUNTIME_H
#define COMPANION_U5_QUADRUPED_RUNTIME_H

#include "u5_actuator_task.h"
#include "u5_servo_load_model.h"
#include "u5_quadruped_3dof_motion.h"
#include "u5_motion_anomaly.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_u5_actuator_runtime_t actuator;
    companion_u5_servo_pwm_scheduler_t scheduler;
    companion_u5_pca9685_target_adapter_t adapter;
    companion_u5_pca9685_scheduler_bridge_t bridge;
    companion_u5_actuator_task_t task;
    const companion_u5_motion_anomaly_t *motion_anomaly;
    uint32_t cycles;
    uint32_t cycle_failures;
    uint32_t service_calls;
    uint32_t service_failures;
    bool initialized;
    bool service_required;
    bool fault_latched;
} companion_u5_quadruped_runtime_t;

bool companion_u5_quadruped_runtime_init(companion_u5_quadruped_runtime_t *runtime,
                                         const companion_u5_actuator_config_t *actuator_config,
                                         const companion_u5_servo_pwm_config_t *pwm_config,
                                         const companion_u5_pca9685_config_t *pca_config,
                                         companion_u5_pca9685_write_fn write,
                                         companion_u5_pca9685_read_fn read,
                                         companion_u5_pca9685_delay_us_fn delay_us,
                                         void *io_context, uint32_t period_ms);

bool companion_u5_quadruped_runtime_init_deferred(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_actuator_config_t *actuator_config,
    const companion_u5_servo_pwm_config_t *pwm_config,
    const companion_u5_pca9685_config_t *pca_config, uint32_t period_ms);
bool companion_u5_quadruped_runtime_attach_pca9685_hardware(
    companion_u5_quadruped_runtime_t *runtime, companion_u5_pca9685_write_fn write,
    companion_u5_pca9685_read_fn read, companion_u5_pca9685_delay_us_fn delay_us, void *context);

bool companion_u5_quadruped_runtime_start_gait(companion_u5_quadruped_runtime_t *runtime,
                                               companion_u5_gait_t gait,
                                               const companion_u5_gait_parameters_t *parameters,
                                               uint32_t now_ms);

bool companion_u5_quadruped_runtime_cycle(companion_u5_quadruped_runtime_t *runtime,
                                          uint32_t now_ms);
bool companion_u5_quadruped_runtime_submit_quadruped_3dof_motion(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_output_t *motion, uint32_t sequence,
    uint32_t issued_at_ms);
bool companion_u5_quadruped_runtime_cycle_quadruped_3dof(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, uint32_t sequence, uint32_t now_ms);
bool companion_u5_quadruped_runtime_cycle_quadruped_3dof_attitude(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, const companion_u5_attitude_compensation_t *attitude,
    uint32_t sequence, uint32_t now_ms);
bool companion_u5_quadruped_runtime_cycle_quadruped_3dof_differential_attitude(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, int16_t turn_permille, float turn_radius_mm,
    const companion_u5_attitude_compensation_t *attitude, uint32_t sequence, uint32_t now_ms);
bool companion_u5_quadruped_runtime_service(companion_u5_quadruped_runtime_t *runtime);
void companion_u5_quadruped_runtime_attach_load_budget(
    companion_u5_quadruped_runtime_t *runtime, const companion_u5_servo_load_config_t *config);
void companion_u5_quadruped_runtime_attach_fault_input(
    companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_movement_fault_input_t *fault_input);
void companion_u5_quadruped_runtime_attach_power(companion_u5_quadruped_runtime_t *runtime,
                                                 const companion_u5_power_result_t *power);
bool companion_u5_quadruped_runtime_get_task_metrics(
    const companion_u5_quadruped_runtime_t *runtime, companion_u5_actuator_task_metrics_t *metrics);
bool companion_u5_quadruped_runtime_bind_output_safety(
    companion_u5_quadruped_runtime_t *runtime, companion_u5_servo_output_safety_t *output_safety);
void companion_u5_quadruped_runtime_attach_motion_anomaly(
    companion_u5_quadruped_runtime_t *runtime, const companion_u5_motion_anomaly_t *motion_anomaly);

#endif
