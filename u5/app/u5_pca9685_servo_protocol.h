#ifndef COMPANION_U5_PCA9685_SERVO_PROTOCOL_H
#define COMPANION_U5_PCA9685_SERVO_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_PCA9685_CHANNELS 12U
#define COMPANION_U5_PCA9685_FRAME_BYTES (1U + (COMPANION_U5_PCA9685_CHANNELS * 4U))

typedef struct {
    uint8_t i2c_address;
    uint32_t oscillator_hz;
    uint16_t frame_hz;
    uint16_t min_pulse_us;
    uint16_t max_pulse_us;
} companion_u5_pca9685_config_t;

typedef struct {
    uint8_t register_address;
    uint8_t value;
} companion_u5_pca9685_register_write_t;

bool companion_u5_pca9685_build_init(const companion_u5_pca9685_config_t *config,
                                     companion_u5_pca9685_register_write_t writes[4],
                                     size_t *length);
bool companion_u5_pca9685_build_frame(const companion_u5_pca9685_config_t *config,
                                      const uint16_t pulses_us[COMPANION_U5_PCA9685_CHANNELS],
                                      uint8_t bytes[COMPANION_U5_PCA9685_FRAME_BYTES],
                                      size_t *length);

#endif
