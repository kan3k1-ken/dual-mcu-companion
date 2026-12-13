#ifndef COMPANION_U5_FOOT_TRAJECTORY_H
#define COMPANION_U5_FOOT_TRAJECTORY_H

#include <stdbool.h>

typedef struct {
    float stride_mm;
    float lift_mm;
    float cadence_hz;
} companion_u5_foot_trajectory_config_t;

typedef struct {
    float x_mm;
    float z_mm;
    float vx_mm_s;
    float vz_mm_s;
} companion_u5_foot_trajectory_sample_t;

bool companion_u5_foot_trajectory_sample(const companion_u5_foot_trajectory_config_t *config,
                                         float phase,
                                         companion_u5_foot_trajectory_sample_t *sample);

bool companion_u5_foot_trajectory_advance(const companion_u5_foot_trajectory_config_t *config,
                                          float dt_s, float *phase,
                                          companion_u5_foot_trajectory_sample_t *sample);

#endif
