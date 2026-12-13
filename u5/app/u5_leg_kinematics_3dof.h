#ifndef COMPANION_U5_LEG_KINEMATICS_3DOF_H
#define COMPANION_U5_LEG_KINEMATICS_3DOF_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float coxa_mm;
    float femur_mm;
    float tibia_mm;
    float coxa_zero_deg;
    float femur_zero_deg;
    float tibia_zero_deg;
    int8_t coxa_direction;
    int8_t femur_direction;
    int8_t tibia_direction;
    float coxa_min_deg;
    float coxa_max_deg;
    float femur_min_deg;
    float femur_max_deg;
    float tibia_min_deg;
    float tibia_max_deg;
} companion_u5_leg_kinematics_3dof_config_t;

typedef struct {
    float coxa_deg;
    float femur_deg;
    float tibia_deg;
} companion_u5_leg_angles_3dof_t;

/* Solve quadruped coxa/femur/tibia IK for a foot position in millimetres.
 * x is forward, y is lateral and z is vertical in the leg frame. */
bool companion_u5_leg_kinematics_3dof_solve(const companion_u5_leg_kinematics_3dof_config_t *config,
                                            float x_mm, float y_mm, float z_mm,
                                            companion_u5_leg_angles_3dof_t *angles);

#endif
