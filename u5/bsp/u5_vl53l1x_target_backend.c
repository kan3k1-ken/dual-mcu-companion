#include "u5_vl53l1x_target_backend.h"
#include "companion_contracts.h"

#include <stddef.h>

/* ST VL53L1X reference startup configuration, registers 0x002D..0x0087.
 * Source: STMicroelectronics VL53L1X reference API (2018, BSD-3-Clause).
 * Provenance and the complete notice are retained in the engineering record. */
static const uint8_t vl53l1x_default_configuration[] = {
    0x00U, 0x00U, 0x00U, 0x01U, 0x02U, 0x00U, 0x02U, 0x08U, 0x00U, 0x08U, 0x10U, 0x01U, 0x01U,
    0x00U, 0x00U, 0x00U, 0x00U, 0xFFU, 0x00U, 0x0FU, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x20U,
    0x0BU, 0x00U, 0x00U, 0x02U, 0x0AU, 0x21U, 0x00U, 0x00U, 0x05U, 0x00U, 0x00U, 0x00U, 0x00U,
    0xC8U, 0x00U, 0x00U, 0x38U, 0xFFU, 0x01U, 0x00U, 0x08U, 0x00U, 0x00U, 0x01U, 0xCCU, 0x0FU,
    0x01U, 0xF1U, 0x0DU, 0x01U, 0x68U, 0x00U, 0x80U, 0x08U, 0xB8U, 0x00U, 0x00U, 0x00U, 0x00U,
    0x0FU, 0x89U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x0FU, 0x0DU, 0x0EU,
    0x0EU, 0x00U, 0x00U, 0x02U, 0xC7U, 0xFFU, 0x9BU, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U,
};

_Static_assert(sizeof(vl53l1x_default_configuration) ==
                   COMPANION_U5_VL53L1X_DEFAULT_CONFIGURATION_BYTES,
               "VL53L1X default configuration byte count changed");

static bool valid_bus(const companion_u5_vl53l1x_target_bus_t *bus) {
    return bus != NULL && bus->set_xshut != NULL && bus->delay_ms != NULL &&
           bus->read_registers != NULL && bus->write_registers != NULL;
}

static bool valid_config(const companion_u5_vl53l1x_target_config_t *config) {
    return config != NULL && config->xshut_low_delay_ms > 0U &&
           config->xshut_low_delay_ms <= COMPANION_U5_VL53L1X_MAX_DELAY_MS &&
           config->boot_delay_ms > 0U &&
           config->boot_delay_ms <= COMPANION_U5_VL53L1X_MAX_DELAY_MS &&
           config->i2c_timeout_ms > 0U &&
           config->i2c_timeout_ms <= COMPANION_U5_VL53L1X_MAX_I2C_TIMEOUT_MS;
}

static void clear_measurement(companion_u5_tof_measurement_t *measurement) {
    if (measurement != NULL) {
        *measurement = (companion_u5_tof_measurement_t){0};
    }
}

static uint16_t read_be_u16(const uint8_t bytes[2]) {
    return (uint16_t)(((uint16_t)bytes[0] << 8U) | bytes[1]);
}

static bool write_byte(companion_u5_vl53l1x_target_backend_t *backend, uint16_t register_address,
                       uint8_t value, companion_u5_vl53l1x_operation_t operation) {
    const bool written = backend->bus.write_registers(backend->bus.context, register_address,
                                                      &value, 1U, backend->config.i2c_timeout_ms);
    if (!written) {
        backend->last_failure_operation = operation;
    }
    return written;
}

static bool transaction_expired(const companion_u5_vl53l1x_target_backend_t *backend,
                                uint32_t started_ms, uint32_t now_ms) {
    const uint32_t elapsed_ms = now_ms - started_ms;
    return elapsed_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS ||
           elapsed_ms > backend->config.tof.maximum_transaction_ms;
}

static void fail_closed(companion_u5_vl53l1x_target_backend_t *backend, uint32_t now_ms,
                        companion_u5_tof_measurement_t *measurement,
                        companion_u5_vl53l1x_fault_reason_t reason) {
    companion_u5_tof_measurement_t discarded;
    clear_measurement(measurement);
    if (backend->adapter.state == COMPANION_U5_TOF_STATE_READY) {
        (void)companion_u5_tof_adapter_begin(&backend->adapter, now_ms);
    }
    if (backend->adapter.state == COMPANION_U5_TOF_STATE_AWAITING_RESULT) {
        (void)companion_u5_tof_adapter_complete(&backend->adapter, now_ms, false, false, 0U,
                                                &discarded);
    } else if (backend->adapter.state != COMPANION_U5_TOF_STATE_FAULT) {
        (void)companion_u5_tof_adapter_set_identity_verified(&backend->adapter, false);
    }
    backend->state = COMPANION_U5_VL53L1X_TARGET_FAULT;
    backend->fault_latched_ms = now_ms;
    backend->last_fault_reason = reason;
    backend->last_poll_outcome = COMPANION_U5_VL53L1X_POLL_FAULT;
}

static bool restart_after_transient_invalid(companion_u5_vl53l1x_target_backend_t *backend,
                                            uint32_t now_ms, companion_u5_tof_result_t result,
                                            companion_u5_tof_measurement_t *measurement) {
    companion_u5_tof_measurement_t discarded;

    clear_measurement(measurement);
    if (backend->transient_invalid_samples >= COMPANION_U5_VL53L1X_MAX_TRANSIENT_INVALID_SAMPLES) {
        return false;
    }
    backend->transient_invalid_samples++;
    (void)companion_u5_tof_adapter_complete(&backend->adapter, now_ms, true, false, 0U, &discarded);
    if (companion_u5_tof_adapter_set_identity_verified(&backend->adapter, true) !=
            COMPANION_U5_TOF_RESULT_OK ||
        companion_u5_tof_adapter_begin(&backend->adapter, now_ms) != COMPANION_U5_TOF_RESULT_OK) {
        (void)result;
        return false;
    }
    backend->state = COMPANION_U5_VL53L1X_TARGET_MEASUREMENT_AWAITING_READY;
    (void)result;
    return true;
}

bool companion_u5_vl53l1x_target_init(companion_u5_vl53l1x_target_backend_t *backend,
                                      const companion_u5_vl53l1x_target_bus_t *bus,
                                      const companion_u5_vl53l1x_target_config_t *config) {
    if (backend == NULL || !valid_bus(bus) || !valid_config(config) ||
        companion_u5_tof_adapter_init(&backend->adapter, &config->tof) !=
            COMPANION_U5_TOF_RESULT_OK) {
        return false;
    }
    *backend = (companion_u5_vl53l1x_target_backend_t){
        .bus = *bus,
        .config = *config,
        .adapter = backend->adapter,
        .state = COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE,
        .last_range_status = 0xFFU,
        .last_data_ready = 0xFFU,
        .last_poll_outcome = COMPANION_U5_VL53L1X_POLL_FAULT,
        .last_fault_reason = COMPANION_U5_VL53L1X_FAULT_NONE,
        .last_adapter_result = COMPANION_U5_TOF_RESULT_INVALID_ARGUMENT,
        .initialized = true,
    };
    return true;
}

bool companion_u5_vl53l1x_target_boot(companion_u5_vl53l1x_target_backend_t *backend,
                                      uint32_t now_ms) {
    uint8_t identity_bytes[2];
    uint16_t model_id;

    if (backend == NULL || !backend->initialized || !valid_bus(&backend->bus) ||
        !valid_config(&backend->config)) {
        return false;
    }
    backend->model_id = 0U;
    backend->state = COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE;
    backend->fault_latched_ms = now_ms;
    (void)companion_u5_tof_adapter_set_identity_verified(&backend->adapter, false);

    backend->bus.set_xshut(backend->bus.context, false);
    backend->bus.delay_ms(backend->bus.context, backend->config.xshut_low_delay_ms);
    backend->bus.set_xshut(backend->bus.context, true);
    backend->bus.delay_ms(backend->bus.context, backend->config.boot_delay_ms);

    if (!backend->bus.read_registers(backend->bus.context, COMPANION_U5_VL53L1X_REGISTER_MODEL_ID,
                                     identity_bytes, sizeof(identity_bytes),
                                     backend->config.i2c_timeout_ms)) {
        backend->last_failure_operation = COMPANION_U5_VL53L1X_OPERATION_MODEL_ID_READ;
        fail_closed(backend, now_ms, NULL, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    model_id = read_be_u16(identity_bytes);
    backend->model_id = model_id;
    if (model_id != COMPANION_U5_VL53L1X_MODEL_ID) {
        backend->last_failed_model_id = model_id;
        backend->last_failure_operation = COMPANION_U5_VL53L1X_OPERATION_MODEL_ID_VERIFY;
        fail_closed(backend, now_ms, NULL, COMPANION_U5_VL53L1X_FAULT_IDENTITY);
        return false;
    }
    backend->transient_invalid_samples = 0U;
    (void)companion_u5_tof_adapter_set_identity_verified(&backend->adapter, true);

    if (!backend->bus.write_registers(
            backend->bus.context, COMPANION_U5_VL53L1X_REGISTER_DEFAULT_CONFIGURATION,
            vl53l1x_default_configuration, sizeof(vl53l1x_default_configuration),
            backend->config.i2c_timeout_ms)) {
        backend->last_failure_operation =
            COMPANION_U5_VL53L1X_OPERATION_DEFAULT_CONFIGURATION_WRITE;
        fail_closed(backend, now_ms, NULL, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    if (!write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_MODE_START,
                    COMPANION_U5_VL53L1X_RANGE_START_VALUE,
                    COMPANION_U5_VL53L1X_OPERATION_RANGE_START_WRITE)) {
        fail_closed(backend, now_ms, NULL, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    backend->bootstrap_started_ms = now_ms;
    backend->state = COMPANION_U5_VL53L1X_TARGET_BOOTSTRAP_AWAITING_READY;
    backend->last_poll_outcome = COMPANION_U5_VL53L1X_POLL_PENDING;
    return true;
}

bool companion_u5_vl53l1x_target_recover(companion_u5_vl53l1x_target_backend_t *backend,
                                         uint32_t now_ms) {
    if (backend == NULL || !backend->initialized ||
        (backend->state != COMPANION_U5_VL53L1X_TARGET_FAULT &&
         backend->state != COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE)) {
        return false;
    }
    if ((uint32_t)(now_ms - backend->fault_latched_ms) <
        COMPANION_U5_VL53L1X_RECOVERY_COOLDOWN_MS) {
        return false;
    }
    if (backend->recovery_attempts >= COMPANION_U5_VL53L1X_MAX_RECOVERY_ATTEMPTS) {
        if ((uint32_t)(now_ms - backend->recovery_window_started_ms) <
            COMPANION_U5_VL53L1X_RECOVERY_WINDOW_MS) {
            return false;
        }
        backend->recovery_attempts = 0U;
        backend->recovery_window_started_ms = now_ms;
    }
    if (backend->recovery_attempts != 0U && (uint32_t)(now_ms - backend->last_recovery_attempt_ms) <
                                                COMPANION_U5_VL53L1X_RECOVERY_COOLDOWN_MS) {
        return false;
    }
    if (backend->recovery_attempts == 0U) {
        backend->recovery_window_started_ms = now_ms;
    }
    backend->last_recovery_attempt_ms = now_ms;
    backend->recovery_attempts++;
    if (backend->last_fault_reason == COMPANION_U5_VL53L1X_FAULT_TRANSPORT) {
        backend->bus.set_xshut(backend->bus.context, false);
        backend->bus.delay_ms(backend->bus.context, backend->config.xshut_low_delay_ms);
        if (backend->bus.recover_bus == NULL || !backend->bus.recover_bus(backend->bus.context)) {
            backend->state = COMPANION_U5_VL53L1X_TARGET_FAULT;
            backend->fault_latched_ms = now_ms;
            backend->last_failure_operation = COMPANION_U5_VL53L1X_OPERATION_BUS_RECOVERY;
            backend->last_poll_outcome = COMPANION_U5_VL53L1X_POLL_FAULT;
            return false;
        }
    }
    return companion_u5_vl53l1x_target_boot(backend, now_ms);
}

bool companion_u5_vl53l1x_target_ensure_active(companion_u5_vl53l1x_target_backend_t *backend,
                                               uint32_t now_ms) {
    if (backend == NULL || !backend->initialized) {
        return false;
    }
    if (backend->state == COMPANION_U5_VL53L1X_TARGET_BOOTSTRAP_AWAITING_READY ||
        backend->state == COMPANION_U5_VL53L1X_TARGET_MEASUREMENT_AWAITING_READY) {
        return true;
    }
    if (backend->state != COMPANION_U5_VL53L1X_TARGET_FAULT &&
        backend->state != COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE) {
        return false;
    }
    return companion_u5_vl53l1x_target_recover(backend, now_ms);
}

bool companion_u5_vl53l1x_target_poll(companion_u5_vl53l1x_target_backend_t *backend,
                                      uint32_t now_ms,
                                      companion_u5_tof_measurement_t *measurement) {
    uint8_t data_ready;
    uint8_t range_status;
    uint8_t distance_bytes[2];
    uint16_t distance_mm;

    clear_measurement(measurement);
    if (backend == NULL || measurement == NULL || !backend->initialized ||
        !valid_bus(&backend->bus) || backend->state == COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE ||
        backend->state == COMPANION_U5_VL53L1X_TARGET_FAULT) {
        if (backend != NULL) {
            backend->last_poll_outcome = COMPANION_U5_VL53L1X_POLL_FAULT;
        }
        return false;
    }
    backend->last_poll_outcome = COMPANION_U5_VL53L1X_POLL_PENDING;
    if (!backend->bus.read_registers(backend->bus.context, COMPANION_U5_VL53L1X_REGISTER_DATA_READY,
                                     &data_ready, 1U, backend->config.i2c_timeout_ms)) {
        backend->last_failure_operation = COMPANION_U5_VL53L1X_OPERATION_DATA_READY_READ;
        fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    backend->last_data_ready = data_ready;
    if ((data_ready & COMPANION_U5_VL53L1X_DATA_READY_MASK) == 0U) {
        if (backend->state == COMPANION_U5_VL53L1X_TARGET_BOOTSTRAP_AWAITING_READY) {
            if (transaction_expired(backend, backend->bootstrap_started_ms, now_ms)) {
                fail_closed(backend, now_ms, measurement,
                            COMPANION_U5_VL53L1X_FAULT_BOOTSTRAP_READY_TIMEOUT);
            }
        } else if (transaction_expired(backend, backend->adapter.transaction_started_ms, now_ms)) {
            fail_closed(backend, now_ms, measurement,
                        COMPANION_U5_VL53L1X_FAULT_MEASUREMENT_READY_TIMEOUT);
        }
        return false;
    }

    if (backend->state == COMPANION_U5_VL53L1X_TARGET_BOOTSTRAP_AWAITING_READY) {
        if (!write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_INTERRUPT_CLEAR,
                        COMPANION_U5_VL53L1X_INTERRUPT_CLEAR_VALUE,
                        COMPANION_U5_VL53L1X_OPERATION_BOOTSTRAP_INTERRUPT_CLEAR_WRITE) ||
            !write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_MODE_START, 0U,
                        COMPANION_U5_VL53L1X_OPERATION_BOOTSTRAP_STOP_WRITE) ||
            !write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_VHV_TIMEOUT, 0x09U,
                        COMPANION_U5_VL53L1X_OPERATION_VHV_TIMEOUT_WRITE) ||
            !write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_VHV_START, 0U,
                        COMPANION_U5_VL53L1X_OPERATION_VHV_START_WRITE) ||
            !write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_MODE_START,
                        COMPANION_U5_VL53L1X_RANGE_START_VALUE,
                        COMPANION_U5_VL53L1X_OPERATION_BOOTSTRAP_RESTART_WRITE)) {
            fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
            return false;
        }
        backend->last_adapter_result = companion_u5_tof_adapter_begin(&backend->adapter, now_ms);
        if (backend->last_adapter_result != COMPANION_U5_TOF_RESULT_OK) {
            fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_ADAPTER);
            return false;
        }
        backend->state = COMPANION_U5_VL53L1X_TARGET_MEASUREMENT_AWAITING_READY;
        /* A reset/configure sequence is not a recovery until its first ready
         * interrupt has restarted bounded measurement acquisition. */
        backend->last_fault_reason = COMPANION_U5_VL53L1X_FAULT_NONE;
        return false;
    }

    if (!backend->bus.read_registers(backend->bus.context,
                                     COMPANION_U5_VL53L1X_REGISTER_RANGE_STATUS, &range_status, 1U,
                                     backend->config.i2c_timeout_ms)) {
        backend->last_failure_operation = COMPANION_U5_VL53L1X_OPERATION_RANGE_STATUS_READ;
        fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    backend->last_range_status = range_status;
    /* ST's API reports status 0 for a valid ranging result. Some board
     * revisions expose the legacy encoded 0x09 value; accept both known
     * encodings while rejecting all other status codes fail-closed. */
    const uint8_t normalized_range_status =
        (uint8_t)(range_status & COMPANION_U5_VL53L1X_RANGE_STATUS_MASK);
    if (normalized_range_status != 0U &&
        normalized_range_status != COMPANION_U5_VL53L1X_RANGE_STATUS_VALID) {
        if (!write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_INTERRUPT_CLEAR,
                        COMPANION_U5_VL53L1X_INTERRUPT_CLEAR_VALUE,
                        COMPANION_U5_VL53L1X_OPERATION_MEASUREMENT_INTERRUPT_CLEAR_WRITE)) {
            fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
            return false;
        }
        if (!restart_after_transient_invalid(
                backend, now_ms, COMPANION_U5_TOF_RESULT_MEASUREMENT_INVALID, measurement)) {
            fail_closed(backend, now_ms, measurement,
                        COMPANION_U5_VL53L1X_FAULT_INVALID_MEASUREMENT);
        }
        return false;
    }
    if (!backend->bus.read_registers(backend->bus.context,
                                     COMPANION_U5_VL53L1X_REGISTER_DISTANCE_MM, distance_bytes,
                                     sizeof(distance_bytes), backend->config.i2c_timeout_ms)) {
        backend->last_failure_operation = COMPANION_U5_VL53L1X_OPERATION_DISTANCE_READ;
        fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    if (!write_byte(backend, COMPANION_U5_VL53L1X_REGISTER_INTERRUPT_CLEAR,
                    COMPANION_U5_VL53L1X_INTERRUPT_CLEAR_VALUE,
                    COMPANION_U5_VL53L1X_OPERATION_MEASUREMENT_INTERRUPT_CLEAR_WRITE)) {
        fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_TRANSPORT);
        return false;
    }
    distance_mm = read_be_u16(distance_bytes);
    {
        const companion_u5_tof_result_t result = companion_u5_tof_adapter_complete(
            &backend->adapter, now_ms, true, true, distance_mm, measurement);
        backend->last_adapter_result = result;
        if (result != COMPANION_U5_TOF_RESULT_OK) {
            if (result == COMPANION_U5_TOF_RESULT_RANGE_INVALID ||
                result == COMPANION_U5_TOF_RESULT_MEASUREMENT_INVALID) {
                if (restart_after_transient_invalid(backend, now_ms, result, measurement)) {
                    return false;
                }
            }
            fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_ADAPTER);
            return false;
        }
        backend->last_adapter_result = companion_u5_tof_adapter_begin(&backend->adapter, now_ms);
        if (backend->last_adapter_result != COMPANION_U5_TOF_RESULT_OK) {
            fail_closed(backend, now_ms, measurement, COMPANION_U5_VL53L1X_FAULT_ADAPTER);
            return false;
        }
        backend->transient_invalid_samples = 0U;
    }
    backend->last_poll_outcome = COMPANION_U5_VL53L1X_POLL_SAMPLE;
    return true;
}
