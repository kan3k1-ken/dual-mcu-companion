#include "u5_i2c1_recovery.h"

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
    companion_u5_i2c1_recovery_t recovery;
    const companion_u5_i2c1_recovery_config_t config = {
        .timeout_error_mask = 0x20U,
        .failure_threshold = 2U,
        .cooldown_ms = 1000U,
        .max_attempts_per_window = 3U,
        .attempt_window_ms = 30000U,
    };

    if (require(companion_u5_i2c1_recovery_init(&recovery, &config),
                "recovery policy initializes") ||
        require(!companion_u5_i2c1_recovery_take_due(&recovery, 10U, 0x20U),
                "one timeout does not recover") ||
        require(companion_u5_i2c1_recovery_take_due(&recovery, 20U, 0x20U),
                "second timeout schedules one recovery") ||
        require(!companion_u5_i2c1_recovery_take_due(&recovery, 30U, 0x20U),
                "cooldown blocks repeated recovery") ||
        require(!companion_u5_i2c1_recovery_take_due(&recovery, 1020U, 0U),
                "successful transfer clears timeout streak") ||
        require(!companion_u5_i2c1_recovery_take_due(&recovery, 1030U, 0x04U),
                "non-timeout error does not schedule bus recovery") ||
        require(companion_u5_i2c1_recovery_start(&recovery, 2000U) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_ASSERT_RESET,
                "recovery starts by asserting reset") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2009U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_NONE,
                "reset-low delay is non-blocking") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2010U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_RELEASE_RESET,
                "reset release occurs at deadline") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2109U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_NONE,
                "settling delay is non-blocking") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2110U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_CONFIGURE_BUS_CLEAR,
                "settling completes before bus clear") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2110U, true) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_LOW,
                "stuck data line begins a bounded clock pulse") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2111U, true) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_HIGH,
                "clock pulse high edge is delayed") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2112U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_LOW,
                "released data line ends the pulse train") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2113U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_HIGH,
                "stop condition raises clock") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2114U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_HIGH,
                "stop condition raises data") ||
        require(companion_u5_i2c1_recovery_step(&recovery, 2115U, false) ==
                    COMPANION_U5_I2C1_RECOVERY_ACTION_REINITIALIZE,
                "recovery reinitializes after bounded bus clear") ||
        require(companion_u5_i2c1_recovery_complete_reinitialize(&recovery, true),
                "successful reinitialization completes recovery") ||
        require(!companion_u5_i2c1_recovery_active(&recovery),
                "completed recovery releases state ownership")) {
        return 1;
    }

    return 0;
}
