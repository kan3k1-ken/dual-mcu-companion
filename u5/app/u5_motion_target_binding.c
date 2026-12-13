#include "u5_motion_target_binding.h"

#include <stddef.h>

static bool map_intent_gait(companion_intent_t intent, companion_u5_gait_t *gait) {
    if (gait == NULL) {
        return false;
    }
    switch (intent) {
    case COMPANION_INTENT_MOVE_LINEAR:
        *gait = COMPANION_U5_GAIT_FORWARD;
        return true;
    case COMPANION_INTENT_TURN:
        *gait = COMPANION_U5_GAIT_TURN_LEFT;
        return true;
    case COMPANION_INTENT_STOP:
        *gait = COMPANION_U5_GAIT_STOP;
        return true;
    default:
        return false;
    }
}

bool companion_u5_motion_target_binding_supports_intent(companion_intent_t intent) {
    companion_u5_gait_t gait;
    return map_intent_gait(intent, &gait);
}

bool companion_u5_motion_target_binding_init(
    companion_u5_motion_target_binding_t *binding, companion_u5_quadruped_runtime_t *runtime,
    const companion_u5_quadruped_3dof_motion_config_t *motion_config,
    companion_u5_gait_scheduler_t *scheduler,
    const companion_u5_attitude_compensation_t *attitude) {
    if (binding == NULL || runtime == NULL || motion_config == NULL || scheduler == NULL) {
        return false;
    }
    *binding = (companion_u5_motion_target_binding_t){
        .runtime = runtime,
        .motion_config = motion_config,
        .scheduler = scheduler,
        .attitude = attitude,
        .authorized = false,
        .active = false,
        .stopping = false,
        .initialized = true,
    };
    return true;
}

bool companion_u5_motion_target_binding_set_authorized(
    companion_u5_motion_target_binding_t *binding, bool authorized) {
    if (binding == NULL || !binding->initialized) {
        return false;
    }
    binding->authorized = authorized;
    if (!authorized && !binding->stopping) {
        binding->active = false;
    }
    return true;
}

bool companion_u5_motion_target_binding_start(companion_u5_motion_target_binding_t *binding,
                                              companion_u5_gait_t gait,
                                              const companion_u5_gait_parameters_t *parameters,
                                              uint32_t now_ms) {
    if (binding == NULL || !binding->initialized || !binding->authorized ||
        binding->runtime == NULL || !binding->runtime->initialized || parameters == NULL ||
        (binding->runtime->task.power != NULL &&
         (!binding->runtime->task.power->valid ||
          !binding->runtime->task.power->high_load_allowed)) ||
        (binding->runtime->task.fault_input != NULL &&
         companion_u5_movement_fault_evaluate(binding->runtime->task.fault_input) !=
             COMPANION_U5_MOVEMENT_FAULT_NONE) ||
        !companion_u5_quadruped_runtime_start_gait(binding->runtime, gait, parameters, now_ms)) {
        return false;
    }
    binding->active = gait != COMPANION_U5_GAIT_STOP;
    binding->stopping = false;
    if (binding->sequence == 0U) {
        binding->sequence = 1U;
    }
    return true;
}

bool companion_u5_motion_target_binding_request_stop(companion_u5_motion_target_binding_t *binding,
                                                     uint32_t now_ms) {
    const companion_u5_gait_parameters_t parameters = {
        .phase_period_ms = 250U, .step_height_deg = 20U, .stride_deg = 20U};

    if (binding == NULL || !binding->initialized || binding->runtime == NULL ||
        !binding->runtime->initialized ||
        !companion_u5_quadruped_runtime_start_gait(binding->runtime, COMPANION_U5_GAIT_STOP,
                                                   &parameters, now_ms)) {
        return false;
    }
    binding->active = true;
    binding->stopping = true;
    return true;
}

bool companion_u5_motion_target_binding_cycle(companion_u5_motion_target_binding_t *binding,
                                              int16_t turn_permille, float turn_radius_mm,
                                              uint32_t now_ms) {
    if (binding == NULL || !binding->initialized || !binding->active || binding->runtime == NULL ||
        !binding->runtime->initialized) {
        return false;
    }
    if (binding->stopping) {
        companion_u5_actuator_state_t state;
        if (!companion_u5_quadruped_runtime_cycle(binding->runtime, now_ms) ||
            !companion_u5_actuator_read(&binding->runtime->actuator, &state)) {
            binding->active = false;
            binding->stopping = false;
            return false;
        }
        if (binding->runtime->fault_latched || binding->runtime->task.output_inhibited) {
            binding->active = false;
            binding->stopping = false;
        } else {
            bool at_target = true;
            for (uint32_t index = 0U; index < COMPANION_U5_ACTUATOR_CHANNELS; ++index) {
                if (state.current_deg[index] != state.target_deg[index]) {
                    at_target = false;
                    break;
                }
            }
            if (at_target) {
                binding->active = false;
                binding->stopping = false;
            }
        }
        return true;
    }
    if (!binding->authorized || binding->motion_config == NULL || binding->scheduler == NULL) {
        return false;
    }
    if (binding->sequence == UINT32_MAX) {
        binding->sequence = 1U;
    } else {
        ++binding->sequence;
    }
    if (!companion_u5_quadruped_runtime_cycle_quadruped_3dof_differential_attitude(
            binding->runtime, binding->motion_config, binding->scheduler, turn_permille,
            turn_radius_mm, binding->attitude, binding->sequence, now_ms)) {
        binding->active = false;
        return false;
    }
    return true;
}

bool companion_u5_motion_target_binding_start_intent(companion_u5_motion_target_binding_t *binding,
                                                     const companion_uart_frame_t *intent,
                                                     uint32_t now_ms) {
    companion_u5_gait_t gait;
    const companion_u5_gait_parameters_t parameters = {
        .phase_period_ms = 250U, .step_height_deg = 20U, .stride_deg = 20U};

    if (binding == NULL || intent == NULL || !map_intent_gait(intent->intent, &gait)) {
        return false;
    }
    if (gait == COMPANION_U5_GAIT_STOP) {
        return companion_u5_motion_target_binding_request_stop(binding, now_ms);
    }
    return companion_u5_motion_target_binding_start(binding, gait, &parameters, now_ms);
}

bool companion_u5_motion_target_binding_start_movement(
    companion_u5_motion_target_binding_t *binding, const companion_uart_movement_frame_t *movement,
    uint32_t now_ms) {
    companion_u5_gait_t gait;
    companion_u5_gait_parameters_t parameters;
    if (binding == NULL || movement == NULL) {
        return false;
    }
    switch (movement->direction) {
    case COMPANION_UART_MOVEMENT_STOP:
        gait = COMPANION_U5_GAIT_STOP;
        break;
    case COMPANION_UART_MOVEMENT_FORWARD:
        gait = COMPANION_U5_GAIT_FORWARD;
        break;
    case COMPANION_UART_MOVEMENT_BACKWARD:
        gait = COMPANION_U5_GAIT_BACKWARD;
        break;
    case COMPANION_UART_MOVEMENT_TURN_LEFT:
        gait = COMPANION_U5_GAIT_TURN_LEFT;
        break;
    case COMPANION_UART_MOVEMENT_TURN_RIGHT:
        gait = COMPANION_U5_GAIT_TURN_RIGHT;
        break;
    default:
        return false;
    }
    if (movement->phase_period_ms == 0U || movement->phase_period_ms > 2000U ||
        movement->step_height_deg > 90U || movement->stride_deg > 90U) {
        return false;
    }
    parameters = (companion_u5_gait_parameters_t){movement->phase_period_ms,
                                                  movement->step_height_deg, movement->stride_deg};
    if (gait == COMPANION_U5_GAIT_STOP) {
        return companion_u5_motion_target_binding_request_stop(binding, now_ms);
    }
    return companion_u5_motion_target_binding_start(binding, gait, &parameters, now_ms);
}

void companion_u5_motion_target_binding_stop(companion_u5_motion_target_binding_t *binding) {
    if (binding != NULL) {
        binding->active = false;
        binding->stopping = false;
        binding->authorized = false;
    }
}
