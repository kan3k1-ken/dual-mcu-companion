#include "u5_quadruped_3dof_motion.h"

#include <math.h>
#include <stddef.h>

static bool valid_config(const companion_u5_quadruped_3dof_motion_config_t *config) {
    if (config == NULL || !isfinite(config->origin_x_mm) || !isfinite(config->origin_y_mm) ||
        !isfinite(config->origin_z_mm))
        return false;
    for (uint32_t i = 0U; i < COMPANION_U5_GAIT_LEGS; ++i) {
        if (!isfinite(config->lateral_sign[i]) ||
            (config->lateral_sign[i] != -1.0f && config->lateral_sign[i] != 1.0f))
            return false;
    }
    return true;
}

static bool sample_with_turn(const companion_u5_quadruped_3dof_motion_config_t *config, float phase,
                             int16_t turn_permille, float turn_radius_mm,
                             companion_u5_quadruped_3dof_motion_output_t *output) {
    companion_u5_quadruped_3dof_motion_output_t candidate;
    companion_u5_foot_trajectory_sample_t foot;
    if (output == NULL || !valid_config(config) || !isfinite(phase) || phase < 0.0f ||
        phase > 1.0f || turn_permille < -1000 || turn_permille > 1000 ||
        !isfinite(turn_radius_mm) || turn_radius_mm <= fabsf(config->origin_y_mm) ||
        !companion_u5_foot_trajectory_sample(&config->trajectory, phase, &foot))
        return false;
    for (uint32_t leg = 0U; leg < COMPANION_U5_GAIT_LEGS; ++leg) {
        float y = config->lateral_sign[leg] * fabsf(config->origin_y_mm);
        float scale = 1.0f - ((float)turn_permille * y) / (1000.0f * turn_radius_mm);
        float x_offset;
        if (!isfinite(scale) || scale < 0.5f || scale > 1.5f)
            return false;
        x_offset = foot.x_mm * scale;
        if (!companion_u5_leg_kinematics_3dof_solve(
                &config->legs[leg], config->origin_x_mm + x_offset, y,
                config->origin_z_mm + foot.z_mm, &candidate.legs[leg]))
            return false;
    }
    *output = candidate;
    return true;
}

bool companion_u5_quadruped_3dof_motion_sample(
    const companion_u5_quadruped_3dof_motion_config_t *config, float phase,
    companion_u5_quadruped_3dof_motion_output_t *output) {
    return sample_with_turn(config, phase, 0, 1000000.0f, output);
}

bool companion_u5_quadruped_3dof_motion_sample_differential(
    const companion_u5_quadruped_3dof_motion_config_t *config, float phase, int16_t turn_permille,
    float turn_radius_mm, companion_u5_quadruped_3dof_motion_output_t *output) {
    return sample_with_turn(config, phase, turn_permille, turn_radius_mm, output);
}

bool companion_u5_quadruped_3dof_motion_sample_scheduler(
    const companion_u5_quadruped_3dof_motion_config_t *config,
    const companion_u5_gait_scheduler_t *scheduler,
    companion_u5_quadruped_3dof_motion_output_t *output) {
    companion_u5_quadruped_3dof_motion_output_t candidate;
    companion_u5_foot_trajectory_sample_t foot;
    float phase;
    uint8_t swing_mask;
    if (scheduler == NULL || !scheduler->running ||
        scheduler->phase >= COMPANION_U5_GAIT_PHASE_COUNT)
        return false;
    phase = (float)scheduler->phase / (float)COMPANION_U5_GAIT_PHASE_COUNT;
    if (output == NULL || !valid_config(config))
        return false;
    swing_mask = companion_u5_gait_scheduler_swing_mask(scheduler->phase);
    for (uint32_t leg = 0U; leg < COMPANION_U5_GAIT_LEGS; ++leg) {
        float leg_phase = (swing_mask & (uint8_t)(1U << leg)) != 0U ? phase : 0.5f;
        float y = config->lateral_sign[leg] * fabsf(config->origin_y_mm);
        if (!companion_u5_foot_trajectory_sample(&config->trajectory, leg_phase, &foot) ||
            !companion_u5_leg_kinematics_3dof_solve(
                &config->legs[leg], config->origin_x_mm + foot.x_mm, y,
                config->origin_z_mm + foot.z_mm, &candidate.legs[leg]))
            return false;
    }
    *output = candidate;
    return true;
}

bool companion_u5_quadruped_3dof_motion_sample_scheduler_attitude(
    const companion_u5_quadruped_3dof_motion_config_t *config,
    const companion_u5_gait_scheduler_t *scheduler,
    const companion_u5_attitude_compensation_t *attitude, uint32_t now_ms,
    companion_u5_quadruped_3dof_motion_output_t *output) {
    return companion_u5_quadruped_3dof_motion_sample_scheduler_differential_attitude(
        config, scheduler, 0, 1000000.0f, attitude, now_ms, output);
}

bool companion_u5_quadruped_3dof_motion_sample_scheduler_differential_attitude(
    const companion_u5_quadruped_3dof_motion_config_t *config,
    const companion_u5_gait_scheduler_t *scheduler, int16_t turn_permille, float turn_radius_mm,
    const companion_u5_attitude_compensation_t *attitude, uint32_t now_ms,
    companion_u5_quadruped_3dof_motion_output_t *output) {
    companion_u5_quadruped_3dof_motion_output_t candidate;
    companion_u5_foot_trajectory_sample_t foot;
    float phase;
    uint8_t swing_mask;
    if (output == NULL || attitude == NULL || scheduler == NULL || !scheduler->running ||
        scheduler->phase >= COMPANION_U5_GAIT_PHASE_COUNT || !valid_config(config) ||
        turn_permille < -1000 || turn_permille > 1000 || !isfinite(turn_radius_mm) ||
        turn_radius_mm <= fabsf(config->origin_y_mm))
        return false;
    phase = (float)scheduler->phase / (float)COMPANION_U5_GAIT_PHASE_COUNT;
    swing_mask = companion_u5_gait_scheduler_swing_mask(scheduler->phase);
    for (uint32_t leg = 0U; leg < COMPANION_U5_GAIT_LEGS; ++leg) {
        float x;
        float y;
        float z;
        float leg_phase = (swing_mask & (uint8_t)(1U << leg)) != 0U ? phase : 0.5f;
        float nominal_y = config->lateral_sign[leg] * fabsf(config->origin_y_mm);
        float scale = 1.0f - ((float)turn_permille * nominal_y) / (1000.0f * turn_radius_mm);
        float nominal_x;
        if (!companion_u5_foot_trajectory_sample(&config->trajectory, leg_phase, &foot) ||
            !isfinite(scale) || scale < 0.5f || scale > 1.5f)
            return false;
        nominal_x = config->origin_x_mm + foot.x_mm * scale;
        if (!companion_u5_attitude_compensation_transform_point(attitude, nominal_x, nominal_y,
                                                                config->origin_z_mm + foot.z_mm,
                                                                now_ms, &x, &y, &z) ||
            !companion_u5_leg_kinematics_3dof_solve(&config->legs[leg], x, y, z,
                                                    &candidate.legs[leg]))
            return false;
    }
    *output = candidate;
    return true;
}

bool companion_u5_quadruped_3dof_motion_to_actuator_angles(
    const companion_u5_quadruped_3dof_motion_output_t *output,
    int16_t angles_deg[COMPANION_U5_ACTUATOR_CHANNELS]) {
    int16_t candidate[COMPANION_U5_ACTUATOR_CHANNELS];
    if (output == NULL || angles_deg == NULL)
        return false;
    for (uint32_t leg = 0U; leg < COMPANION_U5_GAIT_LEGS; ++leg) {
        const float values[3] = {output->legs[leg].coxa_deg, output->legs[leg].femur_deg,
                                 output->legs[leg].tibia_deg};
        for (uint32_t joint = 0U; joint < 3U; ++joint) {
            if (!isfinite(values[joint]) || values[joint] < -32768.0f || values[joint] > 32767.0f)
                return false;
            candidate[leg * 3U + joint] = (int16_t)lroundf(values[joint]);
        }
    }
    for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i)
        angles_deg[i] = candidate[i];
    return true;
}
