#include "u5_pca9685_servo_protocol.h"

#include <stddef.h>

#define MODE1_REG 0x00U
#define MODE2_REG 0x01U
#define PRESCALE_REG 0xFEU
#define LED0_ON_L 0x06U
#define MODE1_RESTART 0x80U
#define MODE1_AI 0x20U
#define MODE2_OUTDRV 0x04U

static bool valid(const companion_u5_pca9685_config_t *c) {
    return c != NULL && c->i2c_address >= 0x03U && c->i2c_address <= 0x77U &&
           c->oscillator_hz >= 1000000U && c->oscillator_hz <= 30000000U && c->frame_hz >= 40U &&
           c->frame_hz <= 100U && c->min_pulse_us < c->max_pulse_us;
}

static uint16_t pulse_to_tick(const companion_u5_pca9685_config_t *c, uint16_t pulse) {
    uint32_t prescale = ((uint32_t)c->oscillator_hz + (uint32_t)c->frame_hz * 4096U / 2U) /
                            ((uint32_t)c->frame_hz * 4096U) -
                        1U;
    uint32_t denominator;
    uint32_t ticks;
    if (prescale > 255U)
        prescale = 255U;
    denominator = (prescale + 1U) * 1000000U;
    ticks = ((uint32_t)pulse * c->oscillator_hz + denominator / 2U) / denominator;
    return (uint16_t)(ticks > 4095U ? 4095U : ticks);
}

bool companion_u5_pca9685_build_init(const companion_u5_pca9685_config_t *config,
                                     companion_u5_pca9685_register_write_t writes[4],
                                     size_t *length) {
    uint32_t prescale;
    if (!valid(config) || writes == NULL || length == NULL)
        return false;
    prescale = ((uint32_t)config->oscillator_hz + (uint32_t)config->frame_hz * 4096U / 2U) /
                   ((uint32_t)config->frame_hz * 4096U) -
               1U;
    if (prescale > 255U)
        prescale = 255U;
    writes[0] = (companion_u5_pca9685_register_write_t){MODE1_REG, 0x10U};
    writes[1] = (companion_u5_pca9685_register_write_t){PRESCALE_REG, (uint8_t)prescale};
    writes[2] = (companion_u5_pca9685_register_write_t){MODE2_REG, MODE2_OUTDRV};
    writes[3] = (companion_u5_pca9685_register_write_t){MODE1_REG, MODE1_RESTART | MODE1_AI};
    *length = 4U;
    return true;
}

bool companion_u5_pca9685_build_frame(const companion_u5_pca9685_config_t *config,
                                      const uint16_t pulses_us[COMPANION_U5_PCA9685_CHANNELS],
                                      uint8_t bytes[COMPANION_U5_PCA9685_FRAME_BYTES],
                                      size_t *length) {
    uint32_t i;
    if (!valid(config) || pulses_us == NULL || bytes == NULL || length == NULL)
        return false;
    bytes[0] = LED0_ON_L;
    for (i = 0U; i < COMPANION_U5_PCA9685_CHANNELS; ++i) {
        uint16_t pulse = pulses_us[i];
        uint16_t off;
        if (pulse < config->min_pulse_us || pulse > config->max_pulse_us)
            return false;
        off = pulse_to_tick(config, pulse);
        bytes[1U + i * 4U] = 0U;
        bytes[2U + i * 4U] = 0U;
        bytes[3U + i * 4U] = (uint8_t)(off & 0xFFU);
        bytes[4U + i * 4U] = (uint8_t)(off >> 8U);
    }
    *length = COMPANION_U5_PCA9685_FRAME_BYTES;
    return true;
}
