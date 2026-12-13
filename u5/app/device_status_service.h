#ifndef COMPANION_U5_DEVICE_STATUS_SERVICE_H
#define COMPANION_U5_DEVICE_STATUS_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "environment_service.h"
#include "safety_authority.h"

typedef enum {
    COMPANION_U5_DEVICE_STATUS_UNKNOWN = 0,
    COMPANION_U5_DEVICE_STATUS_NOMINAL,
    COMPANION_U5_DEVICE_STATUS_ATTENTION,
    COMPANION_U5_DEVICE_STATUS_EMERGENCY,
    COMPANION_U5_DEVICE_STATUS_COUNT
} companion_u5_device_status_t;

typedef enum {
    COMPANION_U5_NETWORK_NONE = 0,
    COMPANION_U5_NETWORK_ESP12F_FALLBACK,
    COMPANION_U5_NETWORK_S3_PRIMARY,
    COMPANION_U5_NETWORK_BOTH,
    COMPANION_U5_NETWORK_COUNT
} companion_u5_network_state_t;

typedef struct {
    companion_safety_state_t safety_state;
    companion_environment_condition_t environment_condition;
    bool tof_clear;
    bool imu_stable;
    bool power_ok;
    bool battery_valid;
    uint16_t battery_per_mille;
    bool external_power_present;
    bool s3_network_available;
    bool esp12f_network_available;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
} companion_u5_device_status_input_t;

typedef struct {
    bool valid;
    companion_u5_device_status_t status;
    companion_u5_network_state_t network;
    bool attention_required;
    bool camera_available;
    bool microphone_available;
} companion_u5_device_status_result_t;

/*
 * Owner: U5 device-status task. Projects already-validated facts into the
 * deterministic snapshot consumed by UI and local information services. It
 * performs no sensor reads, I/O, allocation, or blocking.
 */
companion_u5_device_status_result_t
companion_u5_device_status_project(const companion_u5_device_status_input_t *input);

#endif
