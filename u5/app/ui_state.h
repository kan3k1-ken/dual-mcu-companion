#ifndef COMPANION_U5_UI_STATE_H
#define COMPANION_U5_UI_STATE_H

#include "environment_service.h"
#include "safety_authority.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_safety_state_t safety_state;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
    companion_environment_condition_t environment_condition;
    bool network_available;
    bool s3_network_available;
    bool esp12f_network_available;
    bool battery_valid;
    uint16_t battery_per_mille;
    bool external_power_present;
    bool environment_sample_seen;
    bool tof_sample_seen;
    bool imu_sample_seen;
    bool environment_sample_valid;
    int16_t temperature_centi_c;
    uint16_t humidity_centipercent;
    bool tof_valid;
    uint16_t tof_distance_mm;
    bool imu_valid;
    bool imu_stable;
} companion_u5_ui_input_t;

typedef struct {
    bool valid;
    companion_safety_state_t safety_state;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
    companion_environment_condition_t environment_condition;
    bool network_available;
    bool s3_network_available;
    bool esp12f_network_available;
    bool battery_valid;
    uint16_t battery_per_mille;
    bool external_power_present;
    bool camera_available;
    bool microphone_available;
    bool privacy_attention_required;
    bool environment_sample_seen;
    bool tof_sample_seen;
    bool imu_sample_seen;
    bool environment_sample_valid;
    int16_t temperature_centi_c;
    uint16_t humidity_centipercent;
    bool tof_valid;
    uint16_t tof_distance_mm;
    bool imu_valid;
    bool imu_stable;
} companion_u5_ui_normal_state_t;

/**
 * Owner: U5 UI state task; caller supplies one immutable U5-owned status snapshot. Valid input:
 * known safety, privacy, and environment enums. Return/error: a display-neutral normal-face state;
 * NULL or invalid enum input returns valid=false and privacy unknown. This function does not render
 * a display, call TouchGFX/LVGL, access hardware, allocate, block, or perform I/O. Call context:
 * task or host-test; not an ISR. Blocking/timeout: none.
 */
companion_u5_ui_normal_state_t companion_u5_ui_project_normal(const companion_u5_ui_input_t *input);

#endif
