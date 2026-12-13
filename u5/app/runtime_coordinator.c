#include "runtime_coordinator.h"

#include <stddef.h>

bool companion_u5_runtime_step(companion_u5_runtime_state_t *state,
                               const companion_u5_runtime_input_t *input,
                               companion_u5_runtime_output_t *output) {
    companion_environment_condition_t condition;
    companion_u5_device_status_input_t device_input;
    companion_u5_ui_input_t ui_input;
    bool s3_primary_available;

    if (state == NULL || input == NULL || output == NULL) {
        return false;
    }

    *output = (companion_u5_runtime_output_t){0};
    output->environment = companion_environment_evaluate(
        &state->environment_state, &input->environment_config, &input->environment, input->now_ms);
    output->power = companion_u5_power_evaluate(&input->power);
    output->s3_link =
        companion_u5_s3_link_supervise(&state->s3_link_state,
                                       &(companion_u5_s3_link_heartbeat_t){
                                           .present = input->s3_link_heartbeat_present,
                                           .verified = input->s3_link_heartbeat_verified,
                                           .sequence = input->s3_link_sequence,
                                           .received_at_ms = input->s3_link_received_at_ms,
                                       },
                                       input->now_ms);
    s3_primary_available = input->s3_network_available && output->s3_link.healthy;
    /* An unavailable sensor is a valid degraded operating state, not an
     * invalid enum. Keep the environment result invalid so high-load policy
     * remains fail-closed, while projecting NONE to status/UI so the device
     * can display ATTENTION and continue its safe runtime. */
    condition = output->environment.valid ? output->environment.condition
                                          : COMPANION_ENVIRONMENT_CONDITION_NONE;
    device_input = (companion_u5_device_status_input_t){
        .safety_state = input->safety_state,
        .environment_condition = condition,
        .tof_clear = input->tof_clear,
        .imu_stable = input->imu_stable,
        .power_ok = output->power.valid && output->power.high_load_allowed,
        .s3_network_available = s3_primary_available,
        .esp12f_network_available = input->esp12f_network_available,
        .battery_valid = input->power.sample_valid,
        .battery_per_mille = input->power.battery_per_mille,
        .external_power_present = input->power.external_power_present,
        .camera_privacy_state = input->camera_privacy_state,
        .microphone_privacy_state = input->microphone_privacy_state,
    };
    output->device = companion_u5_device_status_project(&device_input);
    if (!output->environment.valid && output->device.valid) {
        /* Preserve a usable projected state while surfacing the degraded
         * sensor condition to the device status/UI owner. */
        output->device.status = COMPANION_U5_DEVICE_STATUS_ATTENTION;
        output->device.attention_required = true;
    }
    ui_input = (companion_u5_ui_input_t){
        .safety_state = input->safety_state,
        .camera_privacy_state = input->camera_privacy_state,
        .microphone_privacy_state = input->microphone_privacy_state,
        .environment_condition = condition,
        .network_available = s3_primary_available || input->esp12f_network_available,
        .s3_network_available = s3_primary_available,
        .esp12f_network_available = input->esp12f_network_available,
        .battery_valid = input->power.sample_valid,
        .battery_per_mille = input->power.battery_per_mille,
        .external_power_present = input->power.external_power_present,
        .environment_sample_seen = input->environment_sample_seen,
        .tof_sample_seen = input->tof_sample_seen,
        .imu_sample_seen = input->imu_sample_seen,
        .environment_sample_valid = input->environment.valid,
        .temperature_centi_c = input->environment.temperature_centi_c,
        .humidity_centipercent = input->environment.humidity_centipercent,
        .tof_valid = input->tof_valid,
        .tof_distance_mm = input->tof_distance_mm,
        .imu_valid = input->imu_valid,
        .imu_stable = input->imu_stable,
    };
    output->ui = companion_u5_ui_project_normal(&ui_input);
    output->valid = output->environment.valid && output->power.valid && output->device.valid &&
                    output->ui.valid;
    output->high_load_allowed = output->valid && output->power.high_load_allowed &&
                                output->device.status == COMPANION_U5_DEVICE_STATUS_NOMINAL;
    return true;
}
