#ifndef COMPANION_U5_TASK_WATCHDOG_H
#define COMPANION_U5_TASK_WATCHDOG_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_TASK_WATCHDOG_WAIT = 0,
    COMPANION_U5_TASK_WATCHDOG_START_AND_REFRESH,
    COMPANION_U5_TASK_WATCHDOG_REFRESH,
    COMPANION_U5_TASK_WATCHDOG_STARVED
} companion_u5_task_watchdog_action_t;

typedef struct {
    uint32_t timeout_ms;
} companion_u5_task_watchdog_config_t;

typedef struct {
    companion_u5_task_watchdog_config_t config;
    uint32_t last_runtime_epoch;
    uint32_t last_ui_epoch;
    uint32_t last_refresh_ms;
    uint32_t starvations;
    bool started;
    bool starved;
} companion_u5_task_watchdog_t;

bool companion_u5_task_watchdog_init(companion_u5_task_watchdog_t *watchdog,
                                     const companion_u5_task_watchdog_config_t *config);
companion_u5_task_watchdog_action_t
companion_u5_task_watchdog_step(companion_u5_task_watchdog_t *watchdog, uint32_t now_ms,
                                uint32_t runtime_epoch, uint32_t ui_epoch);
uint32_t companion_u5_task_watchdog_starvations(const companion_u5_task_watchdog_t *watchdog);

#endif
