#ifndef COMPANION_U5_VL53L1X_TARGET_BACKEND_H
#define COMPANION_U5_VL53L1X_TARGET_BACKEND_H

#include "u5_vl53l1x_adapter.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_VL53L1X_I2C_ADDRESS_7BIT (0x29U)
#define COMPANION_U5_VL53L1X_MODEL_ID (0xEACCU)

#define COMPANION_U5_VL53L1X_REGISTER_VHV_TIMEOUT (0x0008U)
#define COMPANION_U5_VL53L1X_REGISTER_VHV_START (0x000BU)
#define COMPANION_U5_VL53L1X_REGISTER_DEFAULT_CONFIGURATION (0x002DU)
#define COMPANION_U5_VL53L1X_REGISTER_DATA_READY (0x0031U)
#define COMPANION_U5_VL53L1X_REGISTER_INTERRUPT_CLEAR (0x0086U)
#define COMPANION_U5_VL53L1X_REGISTER_MODE_START (0x0087U)
#define COMPANION_U5_VL53L1X_REGISTER_RANGE_STATUS (0x0089U)
#define COMPANION_U5_VL53L1X_REGISTER_DISTANCE_MM (0x0096U)
#define COMPANION_U5_VL53L1X_REGISTER_MODEL_ID (0x010FU)

#define COMPANION_U5_VL53L1X_DEFAULT_CONFIGURATION_BYTES (91U)
#define COMPANION_U5_VL53L1X_DATA_READY_MASK (0x01U)
#define COMPANION_U5_VL53L1X_RANGE_STATUS_MASK (0x1FU)
#define COMPANION_U5_VL53L1X_RANGE_STATUS_VALID (0x09U)
#define COMPANION_U5_VL53L1X_RANGE_START_VALUE (0x40U)
#define COMPANION_U5_VL53L1X_INTERRUPT_CLEAR_VALUE (0x01U)
#define COMPANION_U5_VL53L1X_MAX_DELAY_MS (100U)
#define COMPANION_U5_VL53L1X_MAX_I2C_TIMEOUT_MS (100U)
#define COMPANION_U5_VL53L1X_MAX_TRANSIENT_INVALID_SAMPLES (3U)
#define COMPANION_U5_VL53L1X_RECOVERY_COOLDOWN_MS (1000U)
#define COMPANION_U5_VL53L1X_RUNTIME_TRANSACTION_MS (500U)
#define COMPANION_U5_VL53L1X_RUNTIME_CACHE_MAX_AGE_MS (250U)
#define COMPANION_U5_VL53L1X_RECOVERY_WINDOW_MS (30000U)
#define COMPANION_U5_VL53L1X_MAX_RECOVERY_ATTEMPTS (3U)

typedef void (*companion_u5_vl53l1x_set_xshut_fn)(void *context, bool enabled);
typedef void (*companion_u5_vl53l1x_delay_ms_fn)(void *context, uint32_t milliseconds);
typedef bool (*companion_u5_vl53l1x_recover_bus_fn)(void *context);
typedef bool (*companion_u5_vl53l1x_read_registers_fn)(void *context, uint16_t register_address,
                                                       uint8_t *bytes, uint32_t byte_count,
                                                       uint32_t timeout_ms);
typedef bool (*companion_u5_vl53l1x_write_registers_fn)(void *context, uint16_t register_address,
                                                        const uint8_t *bytes, uint32_t byte_count,
                                                        uint32_t timeout_ms);

typedef struct {
    void *context;
    companion_u5_vl53l1x_set_xshut_fn set_xshut;
    companion_u5_vl53l1x_delay_ms_fn delay_ms;
    companion_u5_vl53l1x_recover_bus_fn recover_bus;
    companion_u5_vl53l1x_read_registers_fn read_registers;
    companion_u5_vl53l1x_write_registers_fn write_registers;
} companion_u5_vl53l1x_target_bus_t;

typedef struct {
    companion_u5_tof_config_t tof;
    uint32_t xshut_low_delay_ms;
    uint32_t boot_delay_ms;
    uint32_t i2c_timeout_ms;
} companion_u5_vl53l1x_target_config_t;

typedef enum {
    COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE = 0,
    COMPANION_U5_VL53L1X_TARGET_BOOTSTRAP_AWAITING_READY,
    COMPANION_U5_VL53L1X_TARGET_MEASUREMENT_AWAITING_READY,
    COMPANION_U5_VL53L1X_TARGET_FAULT
} companion_u5_vl53l1x_target_state_t;

typedef enum {
    COMPANION_U5_VL53L1X_FAULT_NONE = 0,
    COMPANION_U5_VL53L1X_FAULT_TRANSPORT,
    COMPANION_U5_VL53L1X_FAULT_BOOTSTRAP_READY_TIMEOUT,
    COMPANION_U5_VL53L1X_FAULT_MEASUREMENT_READY_TIMEOUT,
    COMPANION_U5_VL53L1X_FAULT_INVALID_MEASUREMENT,
    COMPANION_U5_VL53L1X_FAULT_ADAPTER,
    COMPANION_U5_VL53L1X_FAULT_IDENTITY
} companion_u5_vl53l1x_fault_reason_t;

typedef enum {
    COMPANION_U5_VL53L1X_OPERATION_NONE = 0,
    COMPANION_U5_VL53L1X_OPERATION_MODEL_ID_READ,
    COMPANION_U5_VL53L1X_OPERATION_MODEL_ID_VERIFY,
    COMPANION_U5_VL53L1X_OPERATION_DEFAULT_CONFIGURATION_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_RANGE_START_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_DATA_READY_READ,
    COMPANION_U5_VL53L1X_OPERATION_BOOTSTRAP_INTERRUPT_CLEAR_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_BOOTSTRAP_STOP_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_VHV_TIMEOUT_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_VHV_START_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_BOOTSTRAP_RESTART_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_RANGE_STATUS_READ,
    COMPANION_U5_VL53L1X_OPERATION_DISTANCE_READ,
    COMPANION_U5_VL53L1X_OPERATION_MEASUREMENT_INTERRUPT_CLEAR_WRITE,
    COMPANION_U5_VL53L1X_OPERATION_BUS_RECOVERY
} companion_u5_vl53l1x_operation_t;

typedef enum {
    COMPANION_U5_VL53L1X_POLL_PENDING = 0,
    COMPANION_U5_VL53L1X_POLL_SAMPLE,
    COMPANION_U5_VL53L1X_POLL_FAULT
} companion_u5_vl53l1x_poll_outcome_t;

typedef struct {
    companion_u5_vl53l1x_target_bus_t bus;
    companion_u5_vl53l1x_target_config_t config;
    companion_u5_tof_adapter_t adapter;
    companion_u5_vl53l1x_target_state_t state;
    uint16_t model_id;
    uint8_t last_range_status;
    uint8_t last_data_ready;
    companion_u5_vl53l1x_poll_outcome_t last_poll_outcome;
    companion_u5_vl53l1x_fault_reason_t last_fault_reason;
    companion_u5_vl53l1x_operation_t last_failure_operation;
    uint16_t last_failed_model_id;
    /* Last portable-adapter result. This distinguishes a target transport
     * fault from a rejected adapter transition without changing policy. */
    companion_u5_tof_result_t last_adapter_result;
    uint8_t transient_invalid_samples;
    uint8_t recovery_attempts;
    uint32_t last_recovery_attempt_ms;
    uint32_t recovery_window_started_ms;
    uint32_t fault_latched_ms;
    uint32_t bootstrap_started_ms;
    bool initialized;
} companion_u5_vl53l1x_target_backend_t;

/* Task-context only. This object owns one I2C2/XSHUT transaction sequence;
 * it does not own a GPIO interrupt, DMA channel, scheduler, or safety policy. */
bool companion_u5_vl53l1x_target_init(companion_u5_vl53l1x_target_backend_t *backend,
                                      const companion_u5_vl53l1x_target_bus_t *bus,
                                      const companion_u5_vl53l1x_target_config_t *config);

/* Performs XSHUT reset, identity verification, the ST default startup preset,
 * and starts the one-shot initialization range. No distance is emitted here. */
bool companion_u5_vl53l1x_target_boot(companion_u5_vl53l1x_target_backend_t *backend,
                                      uint32_t now_ms);

/* Attempts one bounded XSHUT/bootstrap recovery after a latched fault. */
bool companion_u5_vl53l1x_target_recover(companion_u5_vl53l1x_target_backend_t *backend,
                                         uint32_t now_ms);

/* Returns true only when the backend may be polled. FAULT and UNAVAILABLE
 * states are routed through the existing cooldown-limited recovery path. */
bool companion_u5_vl53l1x_target_ensure_active(companion_u5_vl53l1x_target_backend_t *backend,
                                               uint32_t now_ms);

/* Advances one bounded transaction step. A successful initialization sample is
 * discarded; only later valid distance samples are published through adapter. */
bool companion_u5_vl53l1x_target_poll(companion_u5_vl53l1x_target_backend_t *backend,
                                      uint32_t now_ms, companion_u5_tof_measurement_t *measurement);

#endif
