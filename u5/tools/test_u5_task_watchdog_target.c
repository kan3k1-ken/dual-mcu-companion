#include "u5_task_watchdog_target.h"

#include "stm32u5xx.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

RCC_TypeDef companion_test_rcc;
PWR_TypeDef companion_test_pwr;
IWDG_TypeDef companion_test_iwdg;

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

static void reset_registers(void) {
    (void)memset(&companion_test_rcc, 0, sizeof(companion_test_rcc));
    (void)memset(&companion_test_pwr, 0, sizeof(companion_test_pwr));
    (void)memset(&companion_test_iwdg, 0, sizeof(companion_test_iwdg));
}

static int test_backup_access_precedes_lsi_and_iwdg(void) {
    companion_u5_task_watchdog_target_t target;
    const companion_u5_task_watchdog_target_config_t config = {
        .reload = 999U, .prescaler = 3U, .maximum_configuration_polls = 10U};

    reset_registers();
    if (require(companion_u5_task_watchdog_target_init(&target, &config), "target initializes") ||
        require(!companion_u5_task_watchdog_target_refresh(&target),
                "backup-domain request does not report a refresh") ||
        require((PWR->DBPR & PWR_DBPR_DBP) != 0U, "backup-domain access is requested") ||
        require((RCC->BDCR & RCC_BDCR_LSION) == 0U,
                "LSI is not touched in the backup-domain request step") ||
        require(target.state == COMPANION_U5_TASK_WATCHDOG_TARGET_BACKUP_ACCESS_STARTING,
                "state waits for backup-domain access")) {
        return 1;
    }

    PWR->DBPR &= ~PWR_DBPR_DBP;
    if (require(!companion_u5_task_watchdog_target_refresh(&target),
                "write-protected backup domain remains pending") ||
        require((RCC->BDCR & RCC_BDCR_LSION) == 0U, "LSI remains untouched while DBP is clear") ||
        require(target.configuration_polls == 1U, "DBP wait consumes one bounded poll")) {
        return 1;
    }

    PWR->DBPR |= PWR_DBPR_DBP;
    if (require(!companion_u5_task_watchdog_target_refresh(&target),
                "LSI start is a separate nonblocking step") ||
        require((RCC->BDCR & RCC_BDCR_LSION) != 0U, "LSI is enabled after DBP is observed") ||
        require(target.state == COMPANION_U5_TASK_WATCHDOG_TARGET_CLOCK_STARTING,
                "state waits for LSI ready")) {
        return 1;
    }

    RCC->BDCR |= RCC_BDCR_LSIRDY;
    if (require(!companion_u5_task_watchdog_target_refresh(&target),
                "IWDG start is a separate nonblocking step") ||
        require(IWDG->KR == UINT32_C(0xCCCC), "IWDG is enabled before configuration") ||
        require(IWDG->PR == 0U, "prescaler remains untouched until IWDG is enabled") ||
        require(IWDG->RLR == 0U, "reload remains untouched until IWDG is enabled") ||
        require(IWDG->WINR == 0U, "window remains untouched until IWDG is enabled") ||
        require(target.state != COMPANION_U5_TASK_WATCHDOG_TARGET_CONFIGURING,
                "state separates IWDG start from configuration")) {
        return 1;
    }

    if (require(!companion_u5_task_watchdog_target_refresh(&target),
                "IWDG configuration follows the start step") ||
        require(IWDG->KR == UINT32_C(0x5555), "configuration write access follows start") ||
        require(IWDG->PR == config.prescaler, "prescaler is configured") ||
        require(IWDG->RLR == config.reload, "reload is configured") ||
        require(IWDG->WINR == IWDG_WINR_WIN, "window is configured") ||
        require(target.state == COMPANION_U5_TASK_WATCHDOG_TARGET_CONFIGURING,
                "state waits for IWDG register update")) {
        return 1;
    }

    if (require(companion_u5_task_watchdog_target_refresh(&target),
                "ready IWDG starts and refreshes") ||
        require(companion_u5_task_watchdog_target_started(&target), "started state is reported") ||
        require(IWDG->KR == UINT32_C(0xAAAA), "final key reloads the counter") ||
        require(target.refreshes == 1U, "first refresh is counted") ||
        require(target.initialization_failures == 0U, "normal startup has no failure")) {
        return 1;
    }
    return 0;
}

static int test_backup_access_failure_is_bounded(void) {
    companion_u5_task_watchdog_target_t target;
    const companion_u5_task_watchdog_target_config_t config = {
        .reload = 999U, .prescaler = 3U, .maximum_configuration_polls = 2U};

    reset_registers();
    if (require(companion_u5_task_watchdog_target_init(&target, &config),
                "bounded target initializes") ||
        require(!companion_u5_task_watchdog_target_refresh(&target),
                "backup access request remains nonblocking")) {
        return 1;
    }
    PWR->DBPR &= ~PWR_DBPR_DBP;
    if (require(!companion_u5_task_watchdog_target_refresh(&target), "first DBP wait fails") ||
        require(target.initialization_failures == 0U, "first wait does not exhaust budget")) {
        return 1;
    }
    if (require(!companion_u5_task_watchdog_target_refresh(&target), "second DBP wait fails") ||
        require(target.state == COMPANION_U5_TASK_WATCHDOG_TARGET_FAILED,
                "exhausted DBP wait fails closed") ||
        require(target.initialization_failures == 1U, "failure is counted once") ||
        require(target.failure_state == COMPANION_U5_TASK_WATCHDOG_TARGET_BACKUP_ACCESS_STARTING,
                "backup-access failure stage is retained") ||
        require((RCC->BDCR & RCC_BDCR_LSION) == 0U,
                "failed backup access never writes LSI control")) {
        return 1;
    }
    return 0;
}

static int test_lsi_ready_failure_stage_is_retained(void) {
    companion_u5_task_watchdog_target_t target;
    const companion_u5_task_watchdog_target_config_t config = {
        .reload = 999U, .prescaler = 3U, .maximum_configuration_polls = 1U};

    reset_registers();
    if (require(companion_u5_task_watchdog_target_init(&target, &config),
                "LSI failure target initializes") ||
        require(!companion_u5_task_watchdog_target_refresh(&target),
                "backup access request remains pending") ||
        require(!companion_u5_task_watchdog_target_refresh(&target), "LSI start remains pending") ||
        require(!companion_u5_task_watchdog_target_refresh(&target),
                "LSI ready exhaustion does not report refresh") ||
        require(target.state == COMPANION_U5_TASK_WATCHDOG_TARGET_FAILED,
                "LSI ready exhaustion fails closed") ||
        require(target.failure_state == COMPANION_U5_TASK_WATCHDOG_TARGET_CLOCK_STARTING,
                "LSI ready failure stage is retained")) {
        return 1;
    }
    return 0;
}

static int test_iwdg_status_failure_stage_is_retained(void) {
    companion_u5_task_watchdog_target_t target;
    const companion_u5_task_watchdog_target_config_t config = {
        .reload = 999U, .prescaler = 3U, .maximum_configuration_polls = 1U};

    reset_registers();
    if (require(companion_u5_task_watchdog_target_init(&target, &config),
                "IWDG status failure target initializes") ||
        require(!companion_u5_task_watchdog_target_refresh(&target),
                "backup access request remains pending") ||
        require(!companion_u5_task_watchdog_target_refresh(&target), "LSI start remains pending")) {
        return 1;
    }
    RCC->BDCR |= RCC_BDCR_LSIRDY;
    if (require(!companion_u5_task_watchdog_target_refresh(&target),
                "IWDG start remains pending") ||
        require(!companion_u5_task_watchdog_target_refresh(&target),
                "IWDG configuration remains pending")) {
        return 1;
    }
    IWDG->SR = IWDG_SR_PVU;
    if (require(!companion_u5_task_watchdog_target_refresh(&target),
                "IWDG status exhaustion does not report refresh") ||
        require(target.state == COMPANION_U5_TASK_WATCHDOG_TARGET_FAILED,
                "IWDG status exhaustion fails closed") ||
        require(target.failure_state == COMPANION_U5_TASK_WATCHDOG_TARGET_CONFIGURING,
                "IWDG status failure stage is retained")) {
        return 1;
    }
    return 0;
}

int main(void) {
    if (test_backup_access_precedes_lsi_and_iwdg() != 0 ||
        test_backup_access_failure_is_bounded() != 0 ||
        test_lsi_ready_failure_stage_is_retained() != 0 ||
        test_iwdg_status_failure_stage_is_retained() != 0) {
        return 1;
    }
    return 0;
}
