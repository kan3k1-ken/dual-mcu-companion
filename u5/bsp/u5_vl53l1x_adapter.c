#include "u5_vl53l1x_adapter.h"

#include "companion_contracts.h"

#include <stddef.h>

static companion_u5_tof_result_t unavailable(companion_u5_tof_adapter_t *adapter,
                                             companion_u5_tof_measurement_t *measurement,
                                             companion_u5_tof_result_t result) {
    if (measurement != NULL) {
        measurement->valid = false;
        measurement->distance_mm = 0U;
        measurement->measured_at_ms = 0U;
    }
    if (adapter != NULL) {
        adapter->state = COMPANION_U5_TOF_STATE_FAULT;
        adapter->transaction_started_ms = 0U;
    }
    return result;
}

static bool config_is_valid(const companion_u5_tof_config_t *config) {
    return config != NULL && config->minimum_distance_mm > 0U &&
           config->minimum_distance_mm <= config->maximum_distance_mm &&
           config->maximum_transaction_ms > 0U &&
           config->maximum_transaction_ms < COMPANION_MAX_MONOTONIC_INTERVAL_MS;
}

companion_u5_tof_result_t companion_u5_tof_adapter_init(companion_u5_tof_adapter_t *adapter,
                                                        const companion_u5_tof_config_t *config) {
    if (adapter == NULL || !config_is_valid(config)) {
        return COMPANION_U5_TOF_RESULT_INVALID_ARGUMENT;
    }
    adapter->state = COMPANION_U5_TOF_STATE_UNAVAILABLE;
    adapter->config = *config;
    adapter->transaction_started_ms = 0U;
    return COMPANION_U5_TOF_RESULT_OK;
}

companion_u5_tof_result_t
companion_u5_tof_adapter_set_identity_verified(companion_u5_tof_adapter_t *adapter,
                                               bool identity_verified) {
    if (adapter == NULL) {
        return COMPANION_U5_TOF_RESULT_INVALID_ARGUMENT;
    }
    adapter->transaction_started_ms = 0U;
    adapter->state =
        identity_verified ? COMPANION_U5_TOF_STATE_READY : COMPANION_U5_TOF_STATE_UNAVAILABLE;
    return identity_verified ? COMPANION_U5_TOF_RESULT_OK
                             : COMPANION_U5_TOF_RESULT_IDENTITY_UNVERIFIED;
}

companion_u5_tof_result_t companion_u5_tof_adapter_begin(companion_u5_tof_adapter_t *adapter,
                                                         uint32_t now_ms) {
    if (adapter == NULL) {
        return COMPANION_U5_TOF_RESULT_INVALID_ARGUMENT;
    }
    if (adapter->state == COMPANION_U5_TOF_STATE_UNAVAILABLE) {
        return COMPANION_U5_TOF_RESULT_IDENTITY_UNVERIFIED;
    }
    if (adapter->state != COMPANION_U5_TOF_STATE_READY) {
        return COMPANION_U5_TOF_RESULT_INVALID_STATE;
    }
    adapter->transaction_started_ms = now_ms;
    adapter->state = COMPANION_U5_TOF_STATE_AWAITING_RESULT;
    return COMPANION_U5_TOF_RESULT_OK;
}

companion_u5_tof_result_t companion_u5_tof_adapter_complete(
    companion_u5_tof_adapter_t *adapter, uint32_t now_ms, bool transport_succeeded,
    bool measurement_valid, uint16_t distance_mm, companion_u5_tof_measurement_t *measurement) {
    uint32_t elapsed_ms;

    if (adapter == NULL || measurement == NULL) {
        return COMPANION_U5_TOF_RESULT_INVALID_ARGUMENT;
    }
    if (adapter->state != COMPANION_U5_TOF_STATE_AWAITING_RESULT) {
        measurement->valid = false;
        measurement->distance_mm = 0U;
        measurement->measured_at_ms = 0U;
        return COMPANION_U5_TOF_RESULT_INVALID_STATE;
    }
    elapsed_ms = now_ms - adapter->transaction_started_ms;
    if (elapsed_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS ||
        elapsed_ms > adapter->config.maximum_transaction_ms) {
        return unavailable(adapter, measurement, COMPANION_U5_TOF_RESULT_TIMESTAMP_INVALID);
    }
    if (!transport_succeeded) {
        return unavailable(adapter, measurement, COMPANION_U5_TOF_RESULT_TRANSPORT_FAILURE);
    }
    if (!measurement_valid) {
        return unavailable(adapter, measurement, COMPANION_U5_TOF_RESULT_MEASUREMENT_INVALID);
    }
    if (distance_mm < adapter->config.minimum_distance_mm ||
        distance_mm > adapter->config.maximum_distance_mm) {
        return unavailable(adapter, measurement, COMPANION_U5_TOF_RESULT_RANGE_INVALID);
    }
    measurement->valid = true;
    measurement->distance_mm = distance_mm;
    measurement->measured_at_ms = now_ms;
    adapter->transaction_started_ms = 0U;
    adapter->state = COMPANION_U5_TOF_STATE_READY;
    return COMPANION_U5_TOF_RESULT_OK;
}
