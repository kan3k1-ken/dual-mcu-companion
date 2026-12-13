#ifndef COMPANION_U5_ACTUATOR_RUNTIME_H
#define COMPANION_U5_ACTUATOR_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>
#include "u5_movement_fault_model.h"
#define COMPANION_U5_ACTUATOR_CHANNELS 12U
#define COMPANION_U5_GAIT_PHASES 4U
typedef enum {
    COMPANION_U5_GAIT_STOP = 0,
    COMPANION_U5_GAIT_FORWARD,
    COMPANION_U5_GAIT_BACKWARD,
    COMPANION_U5_GAIT_TURN_LEFT,
    COMPANION_U5_GAIT_TURN_RIGHT
} companion_u5_gait_t;
typedef enum {
    COMPANION_U5_ACTUATOR_FAULT_NONE = 0,
    COMPANION_U5_ACTUATOR_FAULT_INVALID_COMMAND,
    COMPANION_U5_ACTUATOR_FAULT_TIMEOUT,
    COMPANION_U5_ACTUATOR_FAULT_EMERGENCY_STOP
} companion_u5_actuator_fault_t;
typedef struct {
    int16_t minimum_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    int16_t maximum_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    int16_t neutral_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    int16_t max_step_deg;
    uint32_t gait_phase_period_ms;
    uint32_t command_timeout_ms;
} companion_u5_actuator_config_t;
typedef struct {
    uint32_t sequence;
    uint32_t issued_at_ms;
    uint32_t timeout_ms;
    int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS];
} companion_u5_actuator_command_t;
typedef struct {
    uint16_t phase_period_ms;
    uint8_t step_height_deg;
    uint8_t stride_deg;
} companion_u5_gait_parameters_t;
typedef struct {
    int16_t current_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    int16_t target_deg[COMPANION_U5_ACTUATOR_CHANNELS];
    companion_u5_gait_t gait;
    companion_u5_actuator_fault_t fault;
    uint32_t accepted_sequence;
    uint32_t phase_started_at_ms;
    uint8_t phase;
    companion_u5_gait_parameters_t gait_parameters;
    bool emergency_stopped;
} companion_u5_actuator_state_t;
typedef struct {
    companion_u5_actuator_config_t config;
    companion_u5_actuator_state_t state;
    uint32_t last_command_at_ms;
    uint32_t last_step_at_ms;
    bool has_command;
    bool initialized;
} companion_u5_actuator_runtime_t;
bool companion_u5_actuator_runtime_init(companion_u5_actuator_runtime_t *,
                                        const companion_u5_actuator_config_t *);
bool companion_u5_actuator_submit(companion_u5_actuator_runtime_t *,
                                  const companion_u5_actuator_command_t *);
bool companion_u5_actuator_start_gait(companion_u5_actuator_runtime_t *, companion_u5_gait_t,
                                      uint32_t);
bool companion_u5_actuator_start_gait_with_parameters(companion_u5_actuator_runtime_t *,
                                                      companion_u5_gait_t,
                                                      const companion_u5_gait_parameters_t *,
                                                      uint32_t);
void companion_u5_actuator_emergency_stop(companion_u5_actuator_runtime_t *);
/* Clear a latched emergency stop only after an authorized, healthy recovery check. */
bool companion_u5_actuator_recover(companion_u5_actuator_runtime_t *,
                                   const companion_u5_movement_fault_input_t *, bool authorized);
bool companion_u5_actuator_step(companion_u5_actuator_runtime_t *, uint32_t);
bool companion_u5_actuator_read(const companion_u5_actuator_runtime_t *,
                                companion_u5_actuator_state_t *);
#endif
