#include "u5_task_watchdog_target.h"

#include "stm32u5xx.h"

#include <stddef.h>

#define COMPANION_U5_IWDG_KEY_ENABLE UINT32_C(0xCCCC)
#define COMPANION_U5_IWDG_KEY_REFRESH UINT32_C(0xAAAA)
#define COMPANION_U5_IWDG_KEY_WRITE_ACCESS UINT32_C(0x5555)
#define COMPANION_U5_IWDG_STATUS_CONFIGURATION_MASK (IWDG_SR_PVU | IWDG_SR_RVU | IWDG_SR_WVU)

static void saturating_increment(uint32_t *value) {
    if (value != NULL && *value != UINT32_MAX) {
        ++*value;
    }
}

static void record_configuration_poll(companion_u5_task_watchdog_target_t *target) {
    ++target->configuration_polls;
    if (target->configuration_polls >= target->config.maximum_configuration_polls) {
        target->failure_state = target->state;
        target->state = COMPANION_U5_TASK_WATCHDOG_TARGET_FAILED;
        saturating_increment(&target->initialization_failures);
    }
}

bool companion_u5_task_watchdog_target_init(
    companion_u5_task_watchdog_target_t *target,
    const companion_u5_task_watchdog_target_config_t *config) {
    if (target == NULL || config == NULL || config->reload == 0U || config->reload > IWDG_RLR_RL ||
        config->prescaler > IWDG_PR_PR || config->maximum_configuration_polls == 0U) {
        return false;
    }
    *target = (companion_u5_task_watchdog_target_t){.config = *config};
    return true;
}

bool companion_u5_task_watchdog_target_refresh(void *context) {
    companion_u5_task_watchdog_target_t *target = context;

    if (target == NULL || target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_FAILED) {
        return false;
    }
    if (target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_UNCONFIGURED) {
        PWR->DBPR |= PWR_DBPR_DBP;
        target->state = COMPANION_U5_TASK_WATCHDOG_TARGET_BACKUP_ACCESS_STARTING;
        return false;
    }
    if (target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_BACKUP_ACCESS_STARTING) {
        if ((PWR->DBPR & PWR_DBPR_DBP) == 0U) {
            record_configuration_poll(target);
            return false;
        }
        RCC->BDCR |= RCC_BDCR_LSION;
        target->state = COMPANION_U5_TASK_WATCHDOG_TARGET_CLOCK_STARTING;
        return false;
    }
    if (target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_CLOCK_STARTING) {
        if ((RCC->BDCR & RCC_BDCR_LSIRDY) == 0U) {
            record_configuration_poll(target);
            return false;
        }
        IWDG->KR = COMPANION_U5_IWDG_KEY_ENABLE;
        target->state = COMPANION_U5_TASK_WATCHDOG_TARGET_STARTING;
        return false;
    }
    if (target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_STARTING) {
        IWDG->KR = COMPANION_U5_IWDG_KEY_WRITE_ACCESS;
        IWDG->PR = target->config.prescaler;
        IWDG->RLR = target->config.reload;
        IWDG->WINR = IWDG_WINR_WIN;
        target->state = COMPANION_U5_TASK_WATCHDOG_TARGET_CONFIGURING;
        return false;
    }
    if (target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_CONFIGURING) {
        if ((IWDG->SR & COMPANION_U5_IWDG_STATUS_CONFIGURATION_MASK) != 0U) {
            record_configuration_poll(target);
            return false;
        }
        target->state = COMPANION_U5_TASK_WATCHDOG_TARGET_RUNNING;
    }
    IWDG->KR = COMPANION_U5_IWDG_KEY_REFRESH;
    saturating_increment(&target->refreshes);
    return true;
}

bool companion_u5_task_watchdog_target_started(const companion_u5_task_watchdog_target_t *target) {
    return target != NULL && target->state == COMPANION_U5_TASK_WATCHDOG_TARGET_RUNNING;
}
