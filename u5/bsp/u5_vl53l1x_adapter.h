#ifndef COMPANION_U5_VL53L1X_ADAPTER_H
#define COMPANION_U5_VL53L1X_ADAPTER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_TOF_RESULT_OK = 0,
    COMPANION_U5_TOF_RESULT_INVALID_ARGUMENT,
    COMPANION_U5_TOF_RESULT_IDENTITY_UNVERIFIED,
    COMPANION_U5_TOF_RESULT_INVALID_STATE,
    COMPANION_U5_TOF_RESULT_TRANSPORT_FAILURE,
    COMPANION_U5_TOF_RESULT_MEASUREMENT_INVALID,
    COMPANION_U5_TOF_RESULT_RANGE_INVALID,
    COMPANION_U5_TOF_RESULT_TIMESTAMP_INVALID
} companion_u5_tof_result_t;

typedef enum {
    COMPANION_U5_TOF_STATE_UNAVAILABLE = 0,
    COMPANION_U5_TOF_STATE_READY,
    COMPANION_U5_TOF_STATE_AWAITING_RESULT,
    COMPANION_U5_TOF_STATE_FAULT
} companion_u5_tof_state_t;

typedef struct {
    uint16_t minimum_distance_mm;
    uint16_t maximum_distance_mm;
    uint32_t maximum_transaction_ms;
} companion_u5_tof_config_t;

typedef struct {
    bool valid;
    uint16_t distance_mm;
    uint32_t measured_at_ms;
} companion_u5_tof_measurement_t;

typedef struct {
    companion_u5_tof_state_t state;
    companion_u5_tof_config_t config;
    uint32_t transaction_started_ms;
} companion_u5_tof_adapter_t;

/**
 * Owner: the U5 sensor task serializes one adapter instance. The future I2C
 * transport must verify VL53L1X identity and supply all configuration bounds.
 * Valid input: min/max distance are nonzero and ordered; transaction duration
 * is nonzero and below the project monotonic ambiguity limit. Call context:
 * task or host test only, never an ISR. No HAL, I2C, GPIO, allocation, delay,
 * device address, XSHUT, register or pin selection occurs in this adapter.
 */
companion_u5_tof_result_t companion_u5_tof_adapter_init(companion_u5_tof_adapter_t *adapter,
                                                        const companion_u5_tof_config_t *config);

/* The transport calls this only after identity readback is independently verified. */
companion_u5_tof_result_t
companion_u5_tof_adapter_set_identity_verified(companion_u5_tof_adapter_t *adapter,
                                               bool identity_verified);

companion_u5_tof_result_t companion_u5_tof_adapter_begin(companion_u5_tof_adapter_t *adapter,
                                                         uint32_t now_ms);

companion_u5_tof_result_t companion_u5_tof_adapter_complete(
    companion_u5_tof_adapter_t *adapter, uint32_t now_ms, bool transport_succeeded,
    bool measurement_valid, uint16_t distance_mm, companion_u5_tof_measurement_t *measurement);

#endif
