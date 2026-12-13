#ifndef COMPANION_U5_TASK_WATCHDOG_TARGET_H
#define COMPANION_U5_TASK_WATCHDOG_TARGET_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_TASK_WATCHDOG_TARGET_UNCONFIGURED = 0,
    COMPANION_U5_TASK_WATCHDOG_TARGET_BACKUP_ACCESS_STARTING,
    COMPANION_U5_TASK_WATCHDOG_TARGET_CLOCK_STARTING,
    COMPANION_U5_TASK_WATCHDOG_TARGET_CONFIGURING,
    COMPANION_U5_TASK_WATCHDOG_TARGET_RUNNING,
    COMPANION_U5_TASK_WATCHDOG_TARGET_FAILED,
    COMPANION_U5_TASK_WATCHDOG_TARGET_STARTING
} companion_u5_task_watchdog_target_state_t;

typedef struct {
    uint16_t reload;
    uint8_t prescaler;
    uint8_t maximum_configuration_polls;
} companion_u5_task_watchdog_target_config_t;

typedef struct {
    companion_u5_task_watchdog_target_config_t config;
    companion_u5_task_watchdog_target_state_t state;
    companion_u5_task_watchdog_target_state_t failure_state;
    uint32_t refreshes;
    uint32_t initialization_failures;
    uint8_t configuration_polls;
} companion_u5_task_watchdog_target_t;

bool companion_u5_task_watchdog_target_init(
    companion_u5_task_watchdog_target_t *target,
    const companion_u5_task_watchdog_target_config_t *config);
bool companion_u5_task_watchdog_target_refresh(void *context);
bool companion_u5_task_watchdog_target_started(const companion_u5_task_watchdog_target_t *target);

#endif
