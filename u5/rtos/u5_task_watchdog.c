#include "u5_task_watchdog.h"

#include <stddef.h>

static bool elapsed(uint32_t now_ms, uint32_t previous_ms, uint32_t interval_ms) {
    return (uint32_t)(now_ms - previous_ms) >= interval_ms;
}

bool companion_u5_task_watchdog_init(companion_u5_task_watchdog_t *watchdog,
                                     const companion_u5_task_watchdog_config_t *config) {
    if (watchdog == NULL || config == NULL || config->timeout_ms == 0U) {
        return false;
    }
    *watchdog = (companion_u5_task_watchdog_t){.config = *config};
    return true;
}

companion_u5_task_watchdog_action_t
companion_u5_task_watchdog_step(companion_u5_task_watchdog_t *watchdog, uint32_t now_ms,
                                uint32_t runtime_epoch, uint32_t ui_epoch) {
    if (watchdog == NULL || watchdog->config.timeout_ms == 0U) {
        return COMPANION_U5_TASK_WATCHDOG_STARVED;
    }
    if (watchdog->starved) {
        return COMPANION_U5_TASK_WATCHDOG_STARVED;
    }
    if (!watchdog->started) {
        if (runtime_epoch == 0U || ui_epoch == 0U) {
            return COMPANION_U5_TASK_WATCHDOG_WAIT;
        }
        watchdog->started = true;
        watchdog->last_runtime_epoch = runtime_epoch;
        watchdog->last_ui_epoch = ui_epoch;
        watchdog->last_refresh_ms = now_ms;
        return COMPANION_U5_TASK_WATCHDOG_START_AND_REFRESH;
    }
    if (runtime_epoch != watchdog->last_runtime_epoch && ui_epoch != watchdog->last_ui_epoch) {
        watchdog->last_runtime_epoch = runtime_epoch;
        watchdog->last_ui_epoch = ui_epoch;
        watchdog->last_refresh_ms = now_ms;
        return COMPANION_U5_TASK_WATCHDOG_REFRESH;
    }
    if (elapsed(now_ms, watchdog->last_refresh_ms, watchdog->config.timeout_ms)) {
        watchdog->starved = true;
        if (watchdog->starvations != UINT32_MAX) {
            ++watchdog->starvations;
        }
        return COMPANION_U5_TASK_WATCHDOG_STARVED;
    }
    return COMPANION_U5_TASK_WATCHDOG_WAIT;
}

uint32_t companion_u5_task_watchdog_starvations(const companion_u5_task_watchdog_t *watchdog) {
    return watchdog == NULL ? 0U : watchdog->starvations;
}
