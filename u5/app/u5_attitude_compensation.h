#ifndef COMPANION_U5_ATTITUDE_COMPENSATION_H
#define COMPANION_U5_ATTITUDE_COMPENSATION_H

#include <stdbool.h>
#include <stdint.h>

#include "u5_actuator_runtime.h"
#include "../bsp/u5_mpu6050_motion_adapter.h"

typedef struct {
    int16_t maximum_tilt_deg100;
    int16_t pitch_gain_permille;
    int16_t roll_gain_permille;
    uint32_t maximum_sample_age_ms;
} companion_u5_attitude_config_t;

typedef struct {
    companion_u5_attitude_config_t config;
    companion_u5_imu_projection_t projection;
    bool initialized;
} companion_u5_attitude_compensation_t;

bool companion_u5_attitude_compensation_init(companion_u5_attitude_compensation_t *compensation,
                                             const companion_u5_attitude_config_t *config);
bool companion_u5_attitude_compensation_update(companion_u5_attitude_compensation_t *compensation,
                                               const companion_u5_imu_projection_t *projection,
                                               uint32_t now_ms);
bool companion_u5_attitude_compensation_transform_point(
    const companion_u5_attitude_compensation_t *compensation, float x_mm, float y_mm, float z_mm,
    uint32_t now_ms, float *transformed_x_mm, float *transformed_y_mm, float *transformed_z_mm);
bool companion_u5_attitude_compensation_apply(
    const companion_u5_attitude_compensation_t *compensation,
    const companion_u5_actuator_state_t *state, uint32_t now_ms,
    int16_t corrected_deg[COMPANION_U5_ACTUATOR_CHANNELS]);

#endif
