#include "u5_touch_recovery.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

int main(void) {
    companion_u5_touch_recovery_t recovery;
    companion_u5_touch_recovery_action_t action;

    companion_u5_touch_recovery_init(&recovery, 10U, COMPANION_U5_TOUCH_RESET_SETTLE_MS);
    if (require(companion_u5_touch_recovery_step(&recovery, 0U) ==
                    COMPANION_U5_TOUCH_RECOVERY_ACTION_NONE,
                "idle recovery has no side effect") ||
        require(companion_u5_touch_recovery_request(&recovery), "first request is accepted") ||
        require(!companion_u5_touch_recovery_request(&recovery), "repeated request is coalesced") ||
        require(companion_u5_touch_recovery_active(&recovery),
                "pending recovery rejects touch bus work") ||
        require((action = companion_u5_touch_recovery_step(&recovery, 20U)) ==
                    COMPANION_U5_TOUCH_RECOVERY_ACTION_ASSERT_RESET,
                "runtime owner asserts reset once") ||
        require(companion_u5_touch_recovery_active(&recovery), "reset pulse remains active") ||
        require(companion_u5_touch_recovery_step(&recovery, 29U) ==
                    COMPANION_U5_TOUCH_RECOVERY_ACTION_NONE,
                "reset release waits for the minimum pulse") ||
        require(companion_u5_touch_recovery_step(&recovery, 30U) ==
                    COMPANION_U5_TOUCH_RECOVERY_ACTION_RELEASE_RESET,
                "runtime owner releases reset after the pulse") ||
        require(companion_u5_touch_recovery_step(&recovery, 329U) ==
                    COMPANION_U5_TOUCH_RECOVERY_ACTION_NONE,
                "datasheet settling interval remains non-blocking") ||
        require(companion_u5_touch_recovery_step(&recovery, 330U) ==
                    COMPANION_U5_TOUCH_RECOVERY_ACTION_COMPLETE,
                "recovery completes after the datasheet settling interval") ||
        require(!companion_u5_touch_recovery_active(&recovery),
                "completed recovery allows touch bus work")) {
        return 1;
    }

    return 0;
}
