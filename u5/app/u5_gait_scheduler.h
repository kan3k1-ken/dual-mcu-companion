#ifndef COMPANION_U5_GAIT_SCHEDULER_H
#define COMPANION_U5_GAIT_SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_GAIT_LEGS 4U
#define COMPANION_U5_GAIT_PHASE_COUNT 8U

typedef struct {
    uint8_t phase;
    bool running;
    bool paused;
    uint32_t phase_period_ms;
    uint32_t phase_started_ms;
} companion_u5_gait_scheduler_t;

bool companion_u5_gait_scheduler_init(companion_u5_gait_scheduler_t *scheduler,
                                      uint32_t phase_period_ms);
bool companion_u5_gait_scheduler_start(companion_u5_gait_scheduler_t *scheduler, uint32_t now_ms);
bool companion_u5_gait_scheduler_pause(companion_u5_gait_scheduler_t *scheduler);
bool companion_u5_gait_scheduler_resume(companion_u5_gait_scheduler_t *scheduler, uint32_t now_ms);
bool companion_u5_gait_scheduler_tick(companion_u5_gait_scheduler_t *scheduler, uint32_t now_ms);
uint8_t companion_u5_gait_scheduler_swing_mask(uint8_t phase);

#endif
