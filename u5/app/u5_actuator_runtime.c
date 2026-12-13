#include "u5_actuator_runtime.h"
#include <stddef.h>
#include <string.h>
static const int8_t gait_offsets[4][COMPANION_U5_ACTUATOR_CHANNELS] = {
    {18, -18, -18, -18, 0, 18, 18, -18, -18, -18, 0, 18},
    {-18, 18, 18, 18, 0, -18, -18, 18, 18, 18, 0, -18},
    {18, -18, 18, 18, 0, -18, -18, 18, -18, -18, 0, 18},
    {-18, 18, -18, -18, 0, 18, 18, -18, 18, 18, 0, -18}};
static bool valid_gait(companion_u5_gait_t g) {
    return g >= COMPANION_U5_GAIT_STOP && g <= COMPANION_U5_GAIT_TURN_RIGHT;
}
static bool valid_parameters(const companion_u5_gait_parameters_t *p) {
    return p != NULL && p->phase_period_ms > 0U && p->step_height_deg <= 70U &&
           p->stride_deg <= 70U;
}
static bool valid_config(const companion_u5_actuator_config_t *c) {
    uint32_t i;
    if (c == NULL || c->max_step_deg <= 0 || c->gait_phase_period_ms == 0U ||
        c->command_timeout_ms == 0U)
        return false;
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++)
        if (c->minimum_deg[i] > c->maximum_deg[i] || c->neutral_deg[i] < c->minimum_deg[i] ||
            c->neutral_deg[i] > c->maximum_deg[i])
            return false;
    return true;
}
static bool newer(uint32_t a, uint32_t b) { return a != 0U && (b == 0U || (int32_t)(a - b) > 0); }
static int16_t clamp(const companion_u5_actuator_config_t *c, uint32_t i, int16_t a) {
    if (a < c->minimum_deg[i])
        return c->minimum_deg[i];
    if (a > c->maximum_deg[i])
        return c->maximum_deg[i];
    return a;
}
static void neutral(companion_u5_actuator_runtime_t *r) {
    uint32_t i;
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++)
        r->state.target_deg[i] = r->config.neutral_deg[i];
}
static void gait_targets(companion_u5_actuator_runtime_t *r) {
    uint32_t i;
    int16_t dir = r->state.gait == COMPANION_U5_GAIT_BACKWARD ? -1 : 1;
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++) {
        int16_t o = gait_offsets[r->state.phase][i];
        int16_t scale = (i % 2U == 0U) ? r->state.gait_parameters.stride_deg
                                       : r->state.gait_parameters.step_height_deg;
        o = (int16_t)((o * scale) / 18);
        if (r->state.gait == COMPANION_U5_GAIT_TURN_LEFT && i >= 4U)
            o = (int16_t)-o;
        else if (r->state.gait == COMPANION_U5_GAIT_TURN_RIGHT && i < 4U)
            o = (int16_t)-o;
        r->state.target_deg[i] =
            clamp(&r->config, i, (int16_t)(r->config.neutral_deg[i] + dir * o));
    }
}
static void slew(companion_u5_actuator_runtime_t *r) {
    uint32_t i;
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++) {
        int16_t cur = r->state.current_deg[i];
        int16_t d = (int16_t)(r->state.target_deg[i] - cur);
        if (d > r->config.max_step_deg)
            d = r->config.max_step_deg;
        else if (d < (int16_t)-r->config.max_step_deg)
            d = (int16_t)-r->config.max_step_deg;
        r->state.current_deg[i] = (int16_t)(cur + d);
    }
}
bool companion_u5_actuator_runtime_init(companion_u5_actuator_runtime_t *r,
                                        const companion_u5_actuator_config_t *c) {
    uint32_t i;
    if (r == NULL || !valid_config(c))
        return false;
    (void)memset(r, 0, sizeof(*r));
    r->config = *c;
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++)
        r->state.current_deg[i] = r->state.target_deg[i] = c->neutral_deg[i];
    r->initialized = true;
    return true;
}
bool companion_u5_actuator_submit(companion_u5_actuator_runtime_t *r,
                                  const companion_u5_actuator_command_t *cmd) {
    uint32_t i;
    if (r == NULL || cmd == NULL || !r->initialized || r->state.emergency_stopped ||
        !newer(cmd->sequence, r->state.accepted_sequence) || cmd->timeout_ms == 0U ||
        cmd->timeout_ms > r->config.command_timeout_ms) {
        if (r != NULL)
            r->state.fault = COMPANION_U5_ACTUATOR_FAULT_INVALID_COMMAND;
        return false;
    }
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++)
        if (cmd->target_deg[i] < r->config.minimum_deg[i] ||
            cmd->target_deg[i] > r->config.maximum_deg[i]) {
            r->state.fault = COMPANION_U5_ACTUATOR_FAULT_INVALID_COMMAND;
            return false;
        }
    for (i = 0; i < COMPANION_U5_ACTUATOR_CHANNELS; i++)
        r->state.target_deg[i] = cmd->target_deg[i];
    r->state.accepted_sequence = cmd->sequence;
    r->last_command_at_ms = cmd->issued_at_ms;
    r->has_command = true;
    r->state.fault = COMPANION_U5_ACTUATOR_FAULT_NONE;
    return true;
}
bool companion_u5_actuator_start_gait(companion_u5_actuator_runtime_t *r, companion_u5_gait_t g,
                                      uint32_t now) {
    if (r == NULL) {
        return false;
    }
    companion_u5_gait_parameters_t parameters = {(uint16_t)r->config.gait_phase_period_ms, 18U,
                                                 18U};
    return companion_u5_actuator_start_gait_with_parameters(r, g, &parameters, now);
}
bool companion_u5_actuator_start_gait_with_parameters(
    companion_u5_actuator_runtime_t *r, companion_u5_gait_t g,
    const companion_u5_gait_parameters_t *parameters, uint32_t now) {
    if (r == NULL || !r->initialized || !valid_gait(g) || r->state.emergency_stopped)
        return false;
    if (!valid_parameters(parameters))
        return false;
    r->state.gait = g;
    r->state.gait_parameters = *parameters;
    r->state.phase = 0U;
    r->state.phase_started_at_ms = now;
    r->last_command_at_ms = now;
    r->has_command = true;
    r->state.fault = COMPANION_U5_ACTUATOR_FAULT_NONE;
    if (g == COMPANION_U5_GAIT_STOP)
        neutral(r);
    else
        gait_targets(r);
    return true;
}
void companion_u5_actuator_emergency_stop(companion_u5_actuator_runtime_t *r) {
    if (r == NULL || !r->initialized)
        return;
    r->state.emergency_stopped = true;
    r->state.gait = COMPANION_U5_GAIT_STOP;
    r->state.fault = COMPANION_U5_ACTUATOR_FAULT_EMERGENCY_STOP;
    neutral(r);
}
bool companion_u5_actuator_recover(companion_u5_actuator_runtime_t *r,
                                   const companion_u5_movement_fault_input_t *input,
                                   bool authorized) {
    uint32_t i;
    if (r == NULL || !r->initialized || !r->state.emergency_stopped || !authorized ||
        input == NULL ||
        companion_u5_movement_fault_evaluate(input) != COMPANION_U5_MOVEMENT_FAULT_NONE) {
        if (r != NULL && r->initialized)
            r->state.fault = COMPANION_U5_ACTUATOR_FAULT_EMERGENCY_STOP;
        return false;
    }
    r->state.emergency_stopped = false;
    r->state.gait = COMPANION_U5_GAIT_STOP;
    r->state.fault = COMPANION_U5_ACTUATOR_FAULT_NONE;
    r->state.phase = 0U;
    r->state.phase_started_at_ms = 0U;
    r->last_command_at_ms = 0U;
    r->has_command = false;
    neutral(r);
    for (i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i)
        r->state.current_deg[i] = clamp(&r->config, i, r->state.current_deg[i]);
    return true;
}
bool companion_u5_actuator_step(companion_u5_actuator_runtime_t *r, uint32_t now) {
    if (r == NULL || !r->initialized)
        return false;
    if (r->state.emergency_stopped) {
        neutral(r);
        slew(r);
        return false;
    }
    if (r->has_command && (uint32_t)(now - r->last_command_at_ms) > r->config.command_timeout_ms) {
        r->state.gait = COMPANION_U5_GAIT_STOP;
        r->state.fault = COMPANION_U5_ACTUATOR_FAULT_TIMEOUT;
        neutral(r);
    } else if (r->state.gait != COMPANION_U5_GAIT_STOP &&
               (uint32_t)(now - r->state.phase_started_at_ms) >=
                   r->state.gait_parameters.phase_period_ms) {
        r->state.phase = (uint8_t)((r->state.phase + 1U) % COMPANION_U5_GAIT_PHASES);
        r->state.phase_started_at_ms = now;
        gait_targets(r);
    }
    r->last_step_at_ms = now;
    slew(r);
    return r->state.fault == COMPANION_U5_ACTUATOR_FAULT_NONE;
}
bool companion_u5_actuator_read(const companion_u5_actuator_runtime_t *r,
                                companion_u5_actuator_state_t *s) {
    if (r == NULL || s == NULL || !r->initialized)
        return false;
    *s = r->state;
    return true;
}
