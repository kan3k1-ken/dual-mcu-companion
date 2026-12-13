#ifndef COMPANION_U5_RUNTIME_COORDINATOR_H
#define COMPANION_U5_RUNTIME_COORDINATOR_H

#include "device_status_service.h"
#include "environment_service.h"
#include "power_policy.h"
#include "s3_link_supervisor.h"
#include "ui_state.h"

typedef struct {
    companion_environment_state_t environment_state;
    companion_u5_s3_link_supervisor_t s3_link_state;
} companion_u5_runtime_state_t;

typedef struct {
    uint32_t now_ms;
    companion_safety_state_t safety_state;
    bool environment_sample_seen;
    bool tof_sample_seen;
    bool imu_sample_seen;
    bool tof_clear;
    bool tof_valid;
    uint16_t tof_distance_mm;
    bool imu_valid;
    bool imu_stable;
    bool s3_network_available;
    bool s3_link_heartbeat_present;
    bool s3_link_heartbeat_verified;
    uint32_t s3_link_sequence;
    uint32_t s3_link_received_at_ms;
    bool esp12f_network_available;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
    companion_u5_power_input_t power;
    companion_environment_sample_t environment;
    companion_environment_config_t environment_config;
} companion_u5_runtime_input_t;

typedef struct {
    bool valid;
    bool high_load_allowed;
    companion_environment_result_t environment;
    companion_u5_power_result_t power;
    companion_u5_s3_link_result_t s3_link;
    companion_u5_device_status_result_t device;
    companion_u5_ui_normal_state_t ui;
} companion_u5_runtime_output_t;

/*
 * Owner: U5 coordinator task. It consumes one immutable adapter snapshot,
 * updates serialized environment continuity, and publishes one deterministic
 * aggregate for UI, local information, and high-load admission. It performs
 * no sensor reads, I/O, allocation, blocking, or actuator action.
 */
bool companion_u5_runtime_step(companion_u5_runtime_state_t *state,
                               const companion_u5_runtime_input_t *input,
                               companion_u5_runtime_output_t *output);

#endif
