#include "u5_i2c1_recovery.h"

#include <stddef.h>

#define COMPANION_U5_I2C1_RESET_LOW_MS (10U)
#define COMPANION_U5_I2C1_SETTLE_MS (100U)
#define COMPANION_U5_I2C1_BUS_PULSE_MS (1U)
#define COMPANION_U5_I2C1_MAX_CLOCK_PULSES (9U)

static bool elapsed_at_least(uint32_t now_ms, uint32_t then_ms, uint32_t interval_ms) {
    return (uint32_t)(now_ms - then_ms) >= interval_ms;
}

static bool deadline_reached(uint32_t now_ms, uint32_t deadline_ms) {
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static bool valid_config(const companion_u5_i2c1_recovery_config_t *config) {
    return config != NULL && config->timeout_error_mask != 0U && config->cooldown_ms > 0U &&
           config->attempt_window_ms >= config->cooldown_ms && config->failure_threshold > 0U &&
           config->max_attempts_per_window > 0U;
}

bool companion_u5_i2c1_recovery_init(companion_u5_i2c1_recovery_t *recovery,
                                     const companion_u5_i2c1_recovery_config_t *config) {
    if (recovery == NULL || !valid_config(config)) {
        return false;
    }
    *recovery = (companion_u5_i2c1_recovery_t){.config = *config, .initialized = true};
    return true;
}

bool companion_u5_i2c1_recovery_take_due(companion_u5_i2c1_recovery_t *recovery, uint32_t now_ms,
                                         uint32_t error_code) {
    if (recovery == NULL || !recovery->initialized) {
        return false;
    }
    if ((error_code & recovery->config.timeout_error_mask) == 0U) {
        recovery->consecutive_timeouts = 0U;
        return false;
    }
    if (recovery->consecutive_timeouts < UINT8_MAX) {
        ++recovery->consecutive_timeouts;
    }
    if (recovery->consecutive_timeouts < recovery->config.failure_threshold) {
        return false;
    }
    if (recovery->attempts_in_window == 0U ||
        elapsed_at_least(now_ms, recovery->attempt_window_started_ms,
                         recovery->config.attempt_window_ms)) {
        recovery->attempt_window_started_ms = now_ms;
        recovery->attempts_in_window = 0U;
    }
    if (recovery->attempts_in_window >= recovery->config.max_attempts_per_window ||
        (recovery->attempts_in_window != 0U &&
         !elapsed_at_least(now_ms, recovery->last_attempt_ms, recovery->config.cooldown_ms))) {
        return false;
    }
    ++recovery->attempts_in_window;
    recovery->last_attempt_ms = now_ms;
    recovery->consecutive_timeouts = 0U;
    return true;
}

bool companion_u5_i2c1_recovery_active(const companion_u5_i2c1_recovery_t *recovery) {
    return recovery != NULL && recovery->initialized &&
           recovery->state != COMPANION_U5_I2C1_RECOVERY_IDLE;
}

companion_u5_i2c1_recovery_action_t
companion_u5_i2c1_recovery_start(companion_u5_i2c1_recovery_t *recovery, uint32_t now_ms) {
    if (recovery == NULL || !recovery->initialized ||
        recovery->state != COMPANION_U5_I2C1_RECOVERY_IDLE) {
        return COMPANION_U5_I2C1_RECOVERY_ACTION_NONE;
    }
    recovery->clock_pulses = 0U;
    recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_RESET_LOW_MS;
    recovery->state = COMPANION_U5_I2C1_RECOVERY_RESET_LOW;
    return COMPANION_U5_I2C1_RECOVERY_ACTION_ASSERT_RESET;
}

companion_u5_i2c1_recovery_action_t
companion_u5_i2c1_recovery_step(companion_u5_i2c1_recovery_t *recovery, uint32_t now_ms,
                                bool sda_is_low) {
    if (recovery == NULL || !recovery->initialized ||
        recovery->state == COMPANION_U5_I2C1_RECOVERY_IDLE ||
        recovery->state == COMPANION_U5_I2C1_RECOVERY_REINITIALIZING ||
        !deadline_reached(now_ms, recovery->deadline_ms)) {
        return COMPANION_U5_I2C1_RECOVERY_ACTION_NONE;
    }
    switch (recovery->state) {
    case COMPANION_U5_I2C1_RECOVERY_RESET_LOW:
        recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_SETTLE_MS;
        recovery->state = COMPANION_U5_I2C1_RECOVERY_SETTLING;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_RELEASE_RESET;
    case COMPANION_U5_I2C1_RECOVERY_SETTLING:
        recovery->state = COMPANION_U5_I2C1_RECOVERY_BUS_CLEAR;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_CONFIGURE_BUS_CLEAR;
    case COMPANION_U5_I2C1_RECOVERY_BUS_CLEAR:
        if (sda_is_low) {
            recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
            recovery->state = COMPANION_U5_I2C1_RECOVERY_CLOCK_LOW;
            return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_LOW;
        }
        recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
        recovery->state = COMPANION_U5_I2C1_RECOVERY_STOP_DATA_LOW;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_LOW;
    case COMPANION_U5_I2C1_RECOVERY_CLOCK_LOW:
        recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
        recovery->state = COMPANION_U5_I2C1_RECOVERY_CLOCK_HIGH;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_HIGH;
    case COMPANION_U5_I2C1_RECOVERY_CLOCK_HIGH:
        ++recovery->clock_pulses;
        if (sda_is_low && recovery->clock_pulses < COMPANION_U5_I2C1_MAX_CLOCK_PULSES) {
            recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
            recovery->state = COMPANION_U5_I2C1_RECOVERY_CLOCK_LOW;
            return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_LOW;
        }
        recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
        recovery->state = COMPANION_U5_I2C1_RECOVERY_STOP_DATA_LOW;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_LOW;
    case COMPANION_U5_I2C1_RECOVERY_STOP_DATA_LOW:
        recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
        recovery->state = COMPANION_U5_I2C1_RECOVERY_STOP_CLOCK_HIGH;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_HIGH;
    case COMPANION_U5_I2C1_RECOVERY_STOP_CLOCK_HIGH:
        recovery->deadline_ms = now_ms + COMPANION_U5_I2C1_BUS_PULSE_MS;
        recovery->state = COMPANION_U5_I2C1_RECOVERY_STOP_DATA_HIGH;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_HIGH;
    case COMPANION_U5_I2C1_RECOVERY_STOP_DATA_HIGH:
        recovery->state = COMPANION_U5_I2C1_RECOVERY_REINITIALIZING;
        return COMPANION_U5_I2C1_RECOVERY_ACTION_REINITIALIZE;
    default:
        return COMPANION_U5_I2C1_RECOVERY_ACTION_NONE;
    }
}

bool companion_u5_i2c1_recovery_complete_reinitialize(companion_u5_i2c1_recovery_t *recovery,
                                                      bool succeeded) {
    if (recovery == NULL || !recovery->initialized ||
        recovery->state != COMPANION_U5_I2C1_RECOVERY_REINITIALIZING) {
        return false;
    }
    recovery->state = COMPANION_U5_I2C1_RECOVERY_IDLE;
    return succeeded;
}
