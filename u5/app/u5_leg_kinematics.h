#ifndef COMPANION_U5_LEG_KINEMATICS_H
#define COMPANION_U5_LEG_KINEMATICS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float upper_leg_mm;
    float lower_leg_mm;
    float hip_zero_deg;
    float knee_zero_deg;
    int8_t hip_direction;
    int8_t knee_direction;
    float hip_min_deg;
    float hip_max_deg;
    float knee_min_deg;
    float knee_max_deg;
} companion_u5_leg_kinematics_config_t;

typedef struct {
    float hip_deg;
    float knee_deg;
} companion_u5_leg_angles_t;

bool companion_u5_leg_kinematics_solve(const companion_u5_leg_kinematics_config_t *config,
                                       float x_mm, float z_mm, companion_u5_leg_angles_t *angles);

#endif
