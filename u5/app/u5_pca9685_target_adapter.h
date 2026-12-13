#ifndef COMPANION_U5_PCA9685_TARGET_ADAPTER_H
#define COMPANION_U5_PCA9685_TARGET_ADAPTER_H

#include "u5_pca9685_servo_protocol.h"
#include "u5_i2c_owner.h"
#include "u5_servo_output_safety.h"

typedef bool (*companion_u5_pca9685_write_fn)(void *context, uint8_t address, const uint8_t *bytes,
                                              size_t length);
typedef bool (*companion_u5_pca9685_read_fn)(void *context, uint8_t address, uint8_t reg,
                                             uint8_t *value);
typedef bool (*companion_u5_pca9685_delay_us_fn)(void *context, uint32_t delay_us);

typedef struct {
    companion_u5_pca9685_config_t config;
    companion_u5_pca9685_write_fn write;
    companion_u5_pca9685_read_fn read;
    companion_u5_pca9685_delay_us_fn delay_us;
    void *write_context;
    void *read_context;
    companion_u5_servo_output_safety_t *output_safety;
    bool initialized;
    bool hardware_attached;
    bool faulted;
    uint32_t frames_written;
    uint32_t write_failures;
} companion_u5_pca9685_target_adapter_t;

bool companion_u5_pca9685_target_adapter_init(companion_u5_pca9685_target_adapter_t *adapter,
                                              const companion_u5_pca9685_config_t *config,
                                              companion_u5_pca9685_write_fn write, void *context);
bool companion_u5_pca9685_target_adapter_init_ex(companion_u5_pca9685_target_adapter_t *adapter,
                                                 const companion_u5_pca9685_config_t *config,
                                                 companion_u5_pca9685_write_fn write,
                                                 companion_u5_pca9685_read_fn read,
                                                 companion_u5_pca9685_delay_us_fn delay_us,
                                                 void *context);
/* Establish the software-side adapter without touching the external bus. */
bool companion_u5_pca9685_target_adapter_init_deferred(
    companion_u5_pca9685_target_adapter_t *adapter, const companion_u5_pca9685_config_t *config);
bool companion_u5_pca9685_target_adapter_attach_hardware(
    companion_u5_pca9685_target_adapter_t *adapter, companion_u5_pca9685_write_fn write,
    companion_u5_pca9685_read_fn read, companion_u5_pca9685_delay_us_fn delay_us, void *context);
bool companion_u5_pca9685_target_adapter_init_owner(companion_u5_pca9685_target_adapter_t *adapter,
                                                    const companion_u5_pca9685_config_t *config,
                                                    companion_u5_i2c_owner_t *owner);
bool companion_u5_pca9685_target_adapter_bind_output_safety(
    companion_u5_pca9685_target_adapter_t *adapter,
    companion_u5_servo_output_safety_t *output_safety);
bool companion_u5_pca9685_target_adapter_write_frame(
    companion_u5_pca9685_target_adapter_t *adapter,
    const uint16_t pulses_us[COMPANION_U5_PCA9685_CHANNELS]);
/* Latches software inhibition even when bound output disable fails. Without
 * a bound output-safety callback, success reports only software inhibition. */
bool companion_u5_pca9685_target_adapter_abort(companion_u5_pca9685_target_adapter_t *adapter);

#endif
