#include "u5_pca9685_target_adapter.h"

#include <stddef.h>

static bool owner_write(void *context, uint8_t address, const uint8_t *bytes, size_t length) {
    return companion_u5_i2c_owner_write((companion_u5_i2c_owner_t *)context, address, bytes,
                                        length);
}

static bool owner_read(void *context, uint8_t address, uint8_t reg, uint8_t *value) {
    return companion_u5_i2c_owner_read_register((companion_u5_i2c_owner_t *)context, address, reg,
                                                value);
}

static bool latch_output_fault(companion_u5_pca9685_target_adapter_t *adapter) {
    return adapter != NULL &&
           (adapter->output_safety == NULL ||
            companion_u5_servo_output_safety_latch_fault(adapter->output_safety));
}

bool companion_u5_pca9685_target_adapter_bind_output_safety(
    companion_u5_pca9685_target_adapter_t *adapter,
    companion_u5_servo_output_safety_t *output_safety) {
    if (adapter == NULL || output_safety == NULL || !adapter->initialized || adapter->faulted ||
        output_safety->fault_latched ||
        !companion_u5_servo_output_safety_mark_configured(output_safety))
        return false;
    adapter->output_safety = output_safety;
    return true;
}

bool companion_u5_pca9685_target_adapter_init_owner(companion_u5_pca9685_target_adapter_t *adapter,
                                                    const companion_u5_pca9685_config_t *config,
                                                    companion_u5_i2c_owner_t *owner) {
    if (owner == NULL)
        return false;
    return companion_u5_pca9685_target_adapter_init_ex(adapter, config, owner_write, owner_read,
                                                       NULL, owner);
}

bool companion_u5_pca9685_target_adapter_init_ex(companion_u5_pca9685_target_adapter_t *adapter,
                                                 const companion_u5_pca9685_config_t *config,
                                                 companion_u5_pca9685_write_fn write,
                                                 companion_u5_pca9685_read_fn read,
                                                 companion_u5_pca9685_delay_us_fn delay_us,
                                                 void *context) {
    companion_u5_pca9685_register_write_t writes[4];
    size_t length;
    uint8_t old_mode = 0U;
    if (adapter == NULL || config == NULL || write == NULL ||
        !companion_u5_pca9685_build_init(config, writes, &length))
        return false;
    *adapter = (companion_u5_pca9685_target_adapter_t){.config = *config,
                                                       .write = write,
                                                       .read = read,
                                                       .delay_us = delay_us,
                                                       .write_context = context,
                                                       .read_context = context};
    if (read != NULL &&
        !read(context, config->i2c_address, writes[0].register_address, &old_mode)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    if (!write(context, config->i2c_address,
               (const uint8_t[]){writes[0].register_address, (uint8_t)((old_mode & 0x7FU) | 0x10U)},
               2U)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    if (!write(context, config->i2c_address,
               (const uint8_t[]){writes[1].register_address, writes[1].value}, 2U)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    if (!write(context, config->i2c_address,
               (const uint8_t[]){writes[0].register_address, old_mode}, 2U)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    if (!write(context, config->i2c_address,
               (const uint8_t[]){writes[2].register_address, writes[2].value}, 2U)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    if (delay_us != NULL && !delay_us(context, 500U)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    if (!write(context, config->i2c_address,
               (const uint8_t[]){writes[3].register_address, (uint8_t)(old_mode | 0xA0U)}, 2U)) {
        adapter->faulted = true;
        adapter->write_failures++;
        return false;
    }
    adapter->initialized = true;
    adapter->hardware_attached = true;
    return true;
}

bool companion_u5_pca9685_target_adapter_init_deferred(
    companion_u5_pca9685_target_adapter_t *adapter, const companion_u5_pca9685_config_t *config) {
    companion_u5_pca9685_register_write_t writes[4];
    size_t length;
    if (adapter == NULL || config == NULL ||
        !companion_u5_pca9685_build_init(config, writes, &length))
        return false;
    *adapter = (companion_u5_pca9685_target_adapter_t){
        .config = *config, .initialized = true, .hardware_attached = false};
    return true;
}

bool companion_u5_pca9685_target_adapter_attach_hardware(
    companion_u5_pca9685_target_adapter_t *adapter, companion_u5_pca9685_write_fn write,
    companion_u5_pca9685_read_fn read, companion_u5_pca9685_delay_us_fn delay_us, void *context) {
    companion_u5_pca9685_target_adapter_t configured = {0};
    if (adapter == NULL || !adapter->initialized || adapter->faulted ||
        adapter->hardware_attached || write == NULL)
        return false;
    if (!companion_u5_pca9685_target_adapter_init_ex(&configured, &adapter->config, write, read,
                                                     delay_us, context)) {
        adapter->faulted = true;
        adapter->write_failures += configured.write_failures;
        latch_output_fault(adapter);
        return false;
    }
    configured.output_safety = adapter->output_safety;
    *adapter = configured;
    return true;
}

bool companion_u5_pca9685_target_adapter_init(companion_u5_pca9685_target_adapter_t *adapter,
                                              const companion_u5_pca9685_config_t *config,
                                              companion_u5_pca9685_write_fn write, void *context) {
    companion_u5_pca9685_register_write_t writes[4];
    size_t length;
    uint32_t i;
    if (adapter == NULL || config == NULL || write == NULL ||
        !companion_u5_pca9685_build_init(config, writes, &length))
        return false;
    *adapter = (companion_u5_pca9685_target_adapter_t){
        .config = *config, .write = write, .write_context = context};
    for (i = 0U; i < length; ++i) {
        uint8_t bytes[2] = {writes[i].register_address, writes[i].value};
        if (!write(context, config->i2c_address, bytes, sizeof(bytes))) {
            adapter->faulted = true;
            adapter->write_failures++;
            return false;
        }
    }
    adapter->initialized = true;
    adapter->hardware_attached = true;
    return true;
}

bool companion_u5_pca9685_target_adapter_write_frame(
    companion_u5_pca9685_target_adapter_t *adapter,
    const uint16_t pulses_us[COMPANION_U5_PCA9685_CHANNELS]) {
    uint8_t bytes[COMPANION_U5_PCA9685_FRAME_BYTES];
    size_t length;
    if (adapter == NULL || pulses_us == NULL || !adapter->initialized ||
        !adapter->hardware_attached || adapter->faulted ||
        !companion_u5_pca9685_build_frame(&adapter->config, pulses_us, bytes, &length))
        return false;
    if (!adapter->write(adapter->write_context, adapter->config.i2c_address, bytes, length)) {
        adapter->faulted = true;
        adapter->write_failures++;
        latch_output_fault(adapter);
        return false;
    }
    adapter->frames_written++;
    return true;
}

bool companion_u5_pca9685_target_adapter_abort(companion_u5_pca9685_target_adapter_t *adapter) {
    if (adapter != NULL) {
        adapter->faulted = true;
        return latch_output_fault(adapter);
    }
    return false;
}
