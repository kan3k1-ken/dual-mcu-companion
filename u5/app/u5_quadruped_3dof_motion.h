#ifndef COMPANION_U5_QUADRUPED_3DOF_MOTION_H
#define COMPANION_U5_QUADRUPED_3DOF_MOTION_H

#include "u5_foot_trajectory.h"
#include "u5_gait_scheduler.h"
#include "u5_leg_kinematics_3dof.h"
#include "u5_actuator_runtime.h"
#include "u5_attitude_compensation.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_u5_foot_trajectory_config_t trajectory;
    companion_u5_leg_kinematics_3dof_config_t legs[COMPANION_U5_GAIT_LEGS];
    float origin_x_mm;
    float origin_y_mm;
    float origin_z_mm;
    float lateral_sign[COMPANION_U5_GAIT_LEGS];
} companion_u5_quadruped_3dof_motion_config_t;

typedef struct {
    companion_u5_leg_angles_3dof_t legs[COMPANION_U5_GAIT_LEGS];
} companion_u5_quadruped_3dof_motion_output_t;

/* Convert one normalized gait phase into all four quadruped 3DOF leg angles. */
bool companion_u5_quadruped_3dof_motion_sample(
    const companion_u5_quadruped_3dof_motion_config_t *config, float phase,
    companion_u5_quadruped_3dof_motion_output_t *output);

/* Sample a radius-based differential turn. turn_permille is -1000..1000. */
bool companion_u5_quadruped_3dof_motion_sample_differential(
    const companion_u5_quadruped_3dof_motion_config_t *config, float phase, int16_t turn_permille,
    float turn_radius_mm, companion_u5_quadruped_3dof_motion_output_t *output);

/* Sample the same motion using the scheduler's current normalized phase. */
bool companion_u5_quadruped_3dof_motion_sample_scheduler(
    const companion_u5_quadruped_3dof_motion_config_t *config,
    const companion_u5_gait_scheduler_t *scheduler,
    companion_u5_quadruped_3dof_motion_output_t *output);
bool companion_u5_quadruped_3dof_motion_sample_scheduler_attitude(
    const companion_u5_quadruped_3dof_motion_config_t *config,
    const companion_u5_gait_scheduler_t *scheduler,
    const companion_u5_attitude_compensation_t *attitude, uint32_t now_ms,
    companion_u5_quadruped_3dof_motion_output_t *output);
/* Apply radius-based differential steering before the attitude transform and IK. */
bool companion_u5_quadruped_3dof_motion_sample_scheduler_differential_attitude(
    const companion_u5_quadruped_3dof_motion_config_t *config,
    const companion_u5_gait_scheduler_t *scheduler, int16_t turn_permille, float turn_radius_mm,
    const companion_u5_attitude_compensation_t *attitude, uint32_t now_ms,
    companion_u5_quadruped_3dof_motion_output_t *output);

bool companion_u5_quadruped_3dof_motion_to_actuator_angles(
    const companion_u5_quadruped_3dof_motion_output_t *output,
    int16_t angles_deg[COMPANION_U5_ACTUATOR_CHANNELS]);

#endif
