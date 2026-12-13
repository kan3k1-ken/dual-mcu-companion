#ifndef COMPANION_U5_I2C1_RECOVERY_H
#define COMPANION_U5_I2C1_RECOVERY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t timeout_error_mask;
    uint32_t cooldown_ms;
    uint32_t attempt_window_ms;
    uint8_t failure_threshold;
    uint8_t max_attempts_per_window;
} companion_u5_i2c1_recovery_config_t;

typedef enum {
    COMPANION_U5_I2C1_RECOVERY_IDLE = 0,
    COMPANION_U5_I2C1_RECOVERY_RESET_LOW,
    COMPANION_U5_I2C1_RECOVERY_SETTLING,
    COMPANION_U5_I2C1_RECOVERY_BUS_CLEAR,
    COMPANION_U5_I2C1_RECOVERY_CLOCK_LOW,
    COMPANION_U5_I2C1_RECOVERY_CLOCK_HIGH,
    COMPANION_U5_I2C1_RECOVERY_STOP_DATA_LOW,
    COMPANION_U5_I2C1_RECOVERY_STOP_CLOCK_HIGH,
    COMPANION_U5_I2C1_RECOVERY_STOP_DATA_HIGH,
    COMPANION_U5_I2C1_RECOVERY_REINITIALIZING
} companion_u5_i2c1_recovery_state_t;

typedef enum {
    COMPANION_U5_I2C1_RECOVERY_ACTION_NONE = 0,
    COMPANION_U5_I2C1_RECOVERY_ACTION_ASSERT_RESET,
    COMPANION_U5_I2C1_RECOVERY_ACTION_RELEASE_RESET,
    COMPANION_U5_I2C1_RECOVERY_ACTION_CONFIGURE_BUS_CLEAR,
    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_LOW,
    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_HIGH,
    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_LOW,
    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_HIGH,
    COMPANION_U5_I2C1_RECOVERY_ACTION_REINITIALIZE
} companion_u5_i2c1_recovery_action_t;

typedef struct {
    companion_u5_i2c1_recovery_config_t config;
    uint32_t last_attempt_ms;
    uint32_t attempt_window_started_ms;
    uint8_t consecutive_timeouts;
    uint8_t attempts_in_window;
    uint8_t clock_pulses;
    uint32_t deadline_ms;
    companion_u5_i2c1_recovery_state_t state;
    bool initialized;
} companion_u5_i2c1_recovery_t;

bool companion_u5_i2c1_recovery_init(companion_u5_i2c1_recovery_t *recovery,
                                     const companion_u5_i2c1_recovery_config_t *config);

/* Records one transfer result and returns true exactly when a bounded controller
 * recovery is due. A non-timeout result clears the consecutive-timeout streak. */
bool companion_u5_i2c1_recovery_take_due(companion_u5_i2c1_recovery_t *recovery, uint32_t now_ms,
                                         uint32_t error_code);

/* The target owns the side effects corresponding to returned actions. Each
 * step emits at most one action and never waits; call complete_reinitialize()
 * after the final hardware initialization action. */
companion_u5_i2c1_recovery_action_t
companion_u5_i2c1_recovery_start(companion_u5_i2c1_recovery_t *recovery, uint32_t now_ms);
companion_u5_i2c1_recovery_action_t
companion_u5_i2c1_recovery_step(companion_u5_i2c1_recovery_t *recovery, uint32_t now_ms,
                                bool sda_is_low);
bool companion_u5_i2c1_recovery_complete_reinitialize(companion_u5_i2c1_recovery_t *recovery,
                                                      bool succeeded);
bool companion_u5_i2c1_recovery_active(const companion_u5_i2c1_recovery_t *recovery);

#endif
