#ifndef COMPANION_U5_MOTION_TARGET_BINDING_H
#define COMPANION_U5_MOTION_TARGET_BINDING_H

#include "u5_quadruped_runtime.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_u5_quadruped_runtime_t *runtime;
    const companion_u5_quadruped_3dof_motion_config_t *motion_config;
    companion_u5_gait_scheduler_t *scheduler;
    const companion_u5_attitude_compensation_t *attitude;
    uint32_t sequence;
    bool authorized;
    bool active;
    bool stopping;
    bool initialized;
} companion_u5_motion_target_binding_t;

bool companion_u5_motion_target_binding_init(
    companion_u5_motion_target_binding_t *binding, companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler, const companion_u5_attitude_compensation_t *attitude);

bool companion_u5_motion_target_binding_set_authorized(
    companion_u5_motion_target_binding_t *binding, bool authorized);

bool companion_u5_motion_target_binding_start(companion_u5_motion_target_binding_t *binding,
                                              companion_u5_gait_t gait,
                                              const companion_u5_gait_parameters_t *parameters,
                                              uint32_t now_ms);

bool companion_u5_motion_target_binding_start_intent(companion_u5_motion_target_binding_t *binding,
                                                     const companion_uart_frame_t *intent,
                                                     uint32_t now_ms);
bool companion_u5_motion_target_binding_supports_intent(companion_intent_t intent);
bool companion_u5_motion_target_binding_request_stop(companion_u5_motion_target_binding_t *binding,
                                                     uint32_t now_ms);
bool companion_u5_motion_target_binding_start_movement(
    companion_u5_motion_target_binding_t *binding, const companion_uart_movement_frame_t *movement,
    uint32_t now_ms);

bool companion_u5_motion_target_binding_cycle(companion_u5_motion_target_binding_t *binding,
                                              int16_t turn_permille, float turn_radius_mm,
                                              uint32_t now_ms);

void companion_u5_motion_target_binding_stop(companion_u5_motion_target_binding_t *binding);

#endif
