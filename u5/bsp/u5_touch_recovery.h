#ifndef COMPANION_U5_TOUCH_RECOVERY_H
#define COMPANION_U5_TOUCH_RECOVERY_H

#include <stdbool.h>
#include <stdint.h>

/* FT6336G datasheet V1.0, table 3-5: Trsi is 300 ms after reset release. */
#define COMPANION_U5_TOUCH_RESET_SETTLE_MS 300U

typedef enum {
    COMPANION_U5_TOUCH_RECOVERY_ACTION_NONE = 0,
    COMPANION_U5_TOUCH_RECOVERY_ACTION_ASSERT_RESET,
    COMPANION_U5_TOUCH_RECOVERY_ACTION_RELEASE_RESET,
    COMPANION_U5_TOUCH_RECOVERY_ACTION_COMPLETE,
} companion_u5_touch_recovery_action_t;

typedef enum {
    COMPANION_U5_TOUCH_RECOVERY_IDLE = 0,
    COMPANION_U5_TOUCH_RECOVERY_RESET_ASSERTED,
    COMPANION_U5_TOUCH_RECOVERY_SETTLING,
} companion_u5_touch_recovery_state_t;

typedef struct {
    companion_u5_touch_recovery_state_t state;
    uint32_t deadline_ms;
    uint32_t reset_low_ms;
    uint32_t settle_ms;
    bool pending;
} companion_u5_touch_recovery_t;

void companion_u5_touch_recovery_init(companion_u5_touch_recovery_t *recovery,
                                      uint32_t reset_low_ms, uint32_t settle_ms);
bool companion_u5_touch_recovery_request(companion_u5_touch_recovery_t *recovery);
bool companion_u5_touch_recovery_active(const companion_u5_touch_recovery_t *recovery);
companion_u5_touch_recovery_action_t
companion_u5_touch_recovery_step(companion_u5_touch_recovery_t *recovery, uint32_t now_ms);

#endif
