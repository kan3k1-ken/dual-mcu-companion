#include "u5_task_watchdog.h"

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
    companion_u5_task_watchdog_t watchdog;
    const companion_u5_task_watchdog_config_t config = {.timeout_ms = 1000U};

    if (require(!companion_u5_task_watchdog_init(NULL, &config), "null state is rejected") ||
        require(!companion_u5_task_watchdog_init(&watchdog, NULL), "null config is rejected") ||
        require(!companion_u5_task_watchdog_init(&watchdog,
                                                 &(const companion_u5_task_watchdog_config_t){0U}),
                "zero timeout is rejected") ||
        require(companion_u5_task_watchdog_init(&watchdog, &config), "watchdog initializes") ||
        require(companion_u5_task_watchdog_step(&watchdog, 0U, 1U, 0U) ==
                    COMPANION_U5_TASK_WATCHDOG_WAIT,
                "runtime alone cannot start watchdog") ||
        require(companion_u5_task_watchdog_step(&watchdog, 20U, 1U, 1U) ==
                    COMPANION_U5_TASK_WATCHDOG_START_AND_REFRESH,
                "both first heartbeats start and refresh watchdog") ||
        require(companion_u5_task_watchdog_step(&watchdog, 40U, 2U, 1U) ==
                    COMPANION_U5_TASK_WATCHDOG_WAIT,
                "runtime alone cannot refresh watchdog") ||
        require(companion_u5_task_watchdog_step(&watchdog, 50U, 2U, 2U) ==
                    COMPANION_U5_TASK_WATCHDOG_REFRESH,
                "both new heartbeats refresh watchdog") ||
        require(companion_u5_task_watchdog_step(&watchdog, 1050U, 3U, 2U) ==
                    COMPANION_U5_TASK_WATCHDOG_STARVED,
                "one stalled task records starvation after timeout") ||
        require(companion_u5_task_watchdog_starvations(&watchdog) == 1U,
                "starvation is counted once") ||
        require(companion_u5_task_watchdog_step(&watchdog, 1100U, 4U, 4U) ==
                    COMPANION_U5_TASK_WATCHDOG_STARVED,
                "starved watchdog never resumes refresh") ||
        require(companion_u5_task_watchdog_starvations(&watchdog) == 1U,
                "starvation remains saturated at one for one reset epoch") ||
        require(companion_u5_task_watchdog_init(&watchdog, &config), "watchdog reinitializes") ||
        require(companion_u5_task_watchdog_step(&watchdog, UINT32_MAX - 10U, 1U, 1U) ==
                    COMPANION_U5_TASK_WATCHDOG_START_AND_REFRESH,
                "watchdog starts near millisecond wrap") ||
        require(companion_u5_task_watchdog_step(&watchdog, 990U, 2U, 1U) ==
                    COMPANION_U5_TASK_WATCHDOG_STARVED,
                "elapsed timeout is wrap-safe")) {
        return 1;
    }
    return 0;
}
