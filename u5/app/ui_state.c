#include "ui_state.h"

#include <stddef.h>

static bool valid_safety_state(companion_safety_state_t state) {
    return (state >= COMPANION_SAFETY_SAFE_IDLE) && (state <= COMPANION_SAFETY_EMERGENCY_STOP);
}

static bool valid_resource_state(companion_physical_resource_state_t state) {
    return (state >= COMPANION_PHYSICAL_RESOURCE_UNKNOWN) &&
           (state <= COMPANION_PHYSICAL_RESOURCE_ENABLED);
}

static bool valid_environment_condition(companion_environment_condition_t condition) {
    return (condition >= COMPANION_ENVIRONMENT_CONDITION_NONE) &&
           (condition < COMPANION_ENVIRONMENT_CONDITION_COUNT);
}

static companion_u5_ui_normal_state_t fail_closed_state(void) {
    return (companion_u5_ui_normal_state_t){
        .valid = false,
        .safety_state = COMPANION_SAFETY_SAFE_IDLE,
        .camera_privacy_state = COMPANION_PHYSICAL_RESOURCE_UNKNOWN,
        .microphone_privacy_state = COMPANION_PHYSICAL_RESOURCE_UNKNOWN,
        .environment_condition = COMPANION_ENVIRONMENT_CONDITION_NONE,
        .network_available = false,
        .s3_network_available = false,
        .esp12f_network_available = false,
        .battery_valid = false,
        .battery_per_mille = 0U,
        .external_power_present = false,
        .camera_available = false,
        .microphone_available = false,
        .privacy_attention_required = true,
        .environment_sample_valid = false,
        .temperature_centi_c = 0,
        .humidity_centipercent = 0U,
        .tof_valid = false,
        .tof_distance_mm = 0U,
        .imu_valid = false,
        .imu_stable = false,
    };
}

companion_u5_ui_normal_state_t
companion_u5_ui_project_normal(const companion_u5_ui_input_t *input) {
    companion_u5_ui_normal_state_t state;

    if ((input == NULL) || !valid_safety_state(input->safety_state) ||
        !valid_resource_state(input->camera_privacy_state) ||
        !valid_resource_state(input->microphone_privacy_state) ||
        !valid_environment_condition(input->environment_condition) ||
        (input->battery_valid && input->battery_per_mille > 1000U) ||
        (input->environment_sample_valid && input->humidity_centipercent > 10000U) ||
        (input->tof_valid && input->tof_distance_mm == 0U)) {
        return fail_closed_state();
    }

    state.valid = true;
    state.safety_state = input->safety_state;
    state.camera_privacy_state = input->camera_privacy_state;
    state.microphone_privacy_state = input->microphone_privacy_state;
    state.environment_condition = input->environment_condition;
    state.network_available = input->network_available;
    state.s3_network_available = input->s3_network_available;
    state.esp12f_network_available = input->esp12f_network_available;
    state.battery_valid = input->battery_valid;
    state.battery_per_mille = input->battery_per_mille;
    state.external_power_present = input->external_power_present;
    state.camera_available = input->camera_privacy_state == COMPANION_PHYSICAL_RESOURCE_ENABLED;
    state.microphone_available =
        input->microphone_privacy_state == COMPANION_PHYSICAL_RESOURCE_ENABLED;
    state.privacy_attention_required = !state.camera_available || !state.microphone_available;
    state.environment_sample_seen =
        input->environment_sample_seen || input->environment_sample_valid;
    state.tof_sample_seen = input->tof_sample_seen || input->tof_valid;
    state.imu_sample_seen = input->imu_sample_seen || input->imu_valid;
    state.environment_sample_valid = input->environment_sample_valid;
    state.temperature_centi_c = input->temperature_centi_c;
    state.humidity_centipercent = input->humidity_centipercent;
    state.tof_valid = input->tof_valid;
    state.tof_distance_mm = input->tof_distance_mm;
    state.imu_valid = input->imu_valid;
    state.imu_stable = input->imu_stable;
    return state;
}
