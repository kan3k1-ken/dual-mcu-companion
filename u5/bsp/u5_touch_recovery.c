#include "u5_touch_recovery.h"

#include <stddef.h>

static bool deadline_reached(uint32_t now_ms, uint32_t deadline_ms) {
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

void companion_u5_touch_recovery_init(companion_u5_touch_recovery_t *recovery,
                                      uint32_t reset_low_ms, uint32_t settle_ms) {
    if (recovery != NULL) {
        *recovery =
            (companion_u5_touch_recovery_t){.reset_low_ms = reset_low_ms, .settle_ms = settle_ms};
    }
}

bool companion_u5_touch_recovery_request(companion_u5_touch_recovery_t *recovery) {
    if (recovery == NULL || recovery->pending ||
        recovery->state != COMPANION_U5_TOUCH_RECOVERY_IDLE) {
        return false;
    }
    recovery->pending = true;
    return true;
}

bool companion_u5_touch_recovery_active(const companion_u5_touch_recovery_t *recovery) {
    return recovery != NULL &&
           (recovery->pending || recovery->state != COMPANION_U5_TOUCH_RECOVERY_IDLE);
}

companion_u5_touch_recovery_action_t
companion_u5_touch_recovery_step(companion_u5_touch_recovery_t *recovery, uint32_t now_ms) {
    if (recovery == NULL) {
        return COMPANION_U5_TOUCH_RECOVERY_ACTION_NONE;
    }
    if (recovery->state == COMPANION_U5_TOUCH_RECOVERY_IDLE && recovery->pending) {
        recovery->pending = false;
        recovery->state = COMPANION_U5_TOUCH_RECOVERY_RESET_ASSERTED;
        recovery->deadline_ms = now_ms + recovery->reset_low_ms;
        return COMPANION_U5_TOUCH_RECOVERY_ACTION_ASSERT_RESET;
    }
    if (recovery->state == COMPANION_U5_TOUCH_RECOVERY_RESET_ASSERTED &&
        deadline_reached(now_ms, recovery->deadline_ms)) {
        recovery->state = COMPANION_U5_TOUCH_RECOVERY_SETTLING;
        recovery->deadline_ms = now_ms + recovery->settle_ms;
        return COMPANION_U5_TOUCH_RECOVERY_ACTION_RELEASE_RESET;
    }
    if (recovery->state == COMPANION_U5_TOUCH_RECOVERY_SETTLING &&
        deadline_reached(now_ms, recovery->deadline_ms)) {
        recovery->state = COMPANION_U5_TOUCH_RECOVERY_IDLE;
        return COMPANION_U5_TOUCH_RECOVERY_ACTION_COMPLETE;
    }
    return COMPANION_U5_TOUCH_RECOVERY_ACTION_NONE;
}
