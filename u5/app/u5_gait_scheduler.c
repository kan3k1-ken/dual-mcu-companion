#include "u5_gait_scheduler.h"

#include <stddef.h>

static const uint8_t swing_masks[COMPANION_U5_GAIT_PHASE_COUNT] = {0x05U, 0x01U, 0x09U, 0x08U,
                                                                   0x0AU, 0x02U, 0x06U, 0x04U};

bool companion_u5_gait_scheduler_init(companion_u5_gait_scheduler_t *scheduler,
                                      uint32_t phase_period_ms) {
    if (scheduler == NULL || phase_period_ms == 0U)
        return false;
    *scheduler = (companion_u5_gait_scheduler_t){.phase_period_ms = phase_period_ms};
    return true;
}

bool companion_u5_gait_scheduler_start(companion_u5_gait_scheduler_t *scheduler, uint32_t now_ms) {
    if (scheduler == NULL || scheduler->phase_period_ms == 0U)
        return false;
    scheduler->phase = 0U;
    scheduler->phase_started_ms = now_ms;
    scheduler->running = true;
    scheduler->paused = false;
    return true;
}

bool companion_u5_gait_scheduler_pause(companion_u5_gait_scheduler_t *scheduler) {
    if (scheduler == NULL || !scheduler->running)
        return false;
    scheduler->paused = true;
    return true;
}

bool companion_u5_gait_scheduler_resume(companion_u5_gait_scheduler_t *scheduler, uint32_t now_ms) {
    if (scheduler == NULL || !scheduler->running || !scheduler->paused)
        return false;
    scheduler->phase_started_ms = now_ms;
    scheduler->paused = false;
    return true;
}

bool companion_u5_gait_scheduler_tick(companion_u5_gait_scheduler_t *scheduler, uint32_t now_ms) {
    uint32_t elapsed;
    uint32_t steps;
    if (scheduler == NULL || !scheduler->running || scheduler->paused ||
        scheduler->phase_period_ms == 0U)
        return false;
    elapsed = now_ms - scheduler->phase_started_ms;
    if (elapsed < scheduler->phase_period_ms)
        return true;
    steps = elapsed / scheduler->phase_period_ms;
    if (steps >= COMPANION_U5_GAIT_PHASE_COUNT)
        steps = COMPANION_U5_GAIT_PHASE_COUNT - 1U;
    scheduler->phase = (uint8_t)((scheduler->phase + steps) % COMPANION_U5_GAIT_PHASE_COUNT);
    scheduler->phase_started_ms += steps * scheduler->phase_period_ms;
    return true;
}

uint8_t companion_u5_gait_scheduler_swing_mask(uint8_t phase) {
    return phase < COMPANION_U5_GAIT_PHASE_COUNT ? swing_masks[phase] : 0U;
}
