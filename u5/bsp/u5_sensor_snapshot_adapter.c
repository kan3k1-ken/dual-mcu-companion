#include "u5_sensor_snapshot_adapter.h"

#include <stddef.h>

static bool valid_privacy_state(companion_physical_resource_state_t state) {
    return state >= COMPANION_PHYSICAL_RESOURCE_UNKNOWN &&
           state <= COMPANION_PHYSICAL_RESOURCE_ENABLED;
}

static bool valid_environment_config(const companion_environment_config_t *config) {
    return config != NULL && config->temperature_min_centi_c <= config->temperature_max_centi_c &&
           config->humidity_min_centipercent <= config->humidity_max_centipercent;
}

bool companion_u5_sensor_snapshot_build(const companion_u5_sensor_snapshot_config_t *config,
                                        const companion_u5_sensor_snapshot_t *sensors,
                                        const companion_u5_link_snapshot_t *links, uint32_t now_ms,
                                        companion_u5_runtime_input_t *runtime_input,
                                        companion_safety_inputs_t *safety_inputs) {
    bool power_ok;

    if (config == NULL || !valid_environment_config(&config->environment_config) ||
        sensors == NULL || links == NULL || runtime_input == NULL || safety_inputs == NULL ||
        !valid_privacy_state(sensors->camera_privacy_state) ||
        !valid_privacy_state(sensors->microphone_privacy_state)) {
        return false;
    }

    power_ok = sensors->power.sample_valid && !sensors->power.thermal_trip &&
               !sensors->power.overcurrent_trip;
    *runtime_input = (companion_u5_runtime_input_t){
        .now_ms = now_ms,
        .safety_state =
            sensors->stop_requested ? COMPANION_SAFETY_EMERGENCY_STOP : COMPANION_SAFETY_SAFE_IDLE,
        .environment_sample_seen = sensors->environment_sample_seen || sensors->environment.valid,
        .tof_sample_seen = sensors->tof_sample_seen || sensors->tof_valid,
        .imu_sample_seen = sensors->imu_sample_seen || sensors->imu_valid,
        .tof_clear = sensors->tof_valid && sensors->tof_clear,
        .tof_valid = sensors->tof_valid,
        .tof_distance_mm = sensors->tof_distance_mm,
        .imu_valid = sensors->imu_valid,
        .imu_stable = sensors->imu_valid && sensors->imu_stable,
        .s3_network_available = links->s3_network_available,
        .s3_link_heartbeat_present = links->s3_heartbeat.present,
        .s3_link_heartbeat_verified = links->s3_heartbeat.verified,
        .s3_link_sequence = links->s3_heartbeat.sequence,
        .s3_link_received_at_ms = links->s3_heartbeat.received_at_ms,
        .esp12f_network_available = links->esp12f_network_available,
        .camera_privacy_state = sensors->camera_privacy_state,
        .microphone_privacy_state = sensors->microphone_privacy_state,
        .power = sensors->power,
        .environment = sensors->environment,
        .environment_config = config->environment_config,
    };
    *safety_inputs = (companion_safety_inputs_t){
        .heartbeat_present = links->s3_heartbeat.present && links->s3_heartbeat.verified,
        .power_ok = power_ok,
        .tof_clear = sensors->tof_valid && sensors->tof_clear,
        .imu_stable = sensors->imu_valid && sensors->imu_stable,
        .stop_requested = sensors->stop_requested,
        .camera_privacy_state = sensors->camera_privacy_state,
        .microphone_privacy_state = sensors->microphone_privacy_state,
        .decision = {.evaluated_at_ms = now_ms},
    };
    return true;
}

companion_uart_u5_telemetry_frame_t
companion_u5_sensor_snapshot_to_telemetry(const companion_u5_sensor_snapshot_t *sensors,
                                          companion_safety_state_t safety_state, uint32_t sequence,
                                          bool esp12f_observed, bool esp12f_online) {
    companion_uart_u5_telemetry_frame_t telemetry = {.sequence = sequence};

    if (sensors == NULL || sequence == 0U) {
        return (companion_uart_u5_telemetry_frame_t){0};
    }
    if (sensors->environment.valid && sensors->environment.temperature_centi_c >= -4000 &&
        sensors->environment.temperature_centi_c <= 8500 &&
        sensors->environment.humidity_centipercent <= 10000U) {
        telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_ENVIRONMENT_VALID;
        telemetry.temperature_centi_c = sensors->environment.temperature_centi_c;
        telemetry.humidity_centipercent = sensors->environment.humidity_centipercent;
    }
    if (sensors->tof_valid && sensors->tof_distance_mm > 0U && sensors->tof_distance_mm <= 4000U) {
        telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_TOF_VALID;
        telemetry.tof_distance_mm = sensors->tof_distance_mm;
    }
    if (sensors->imu_valid && sensors->pitch_deg100 >= -18000 && sensors->pitch_deg100 <= 18000 &&
        sensors->roll_deg100 >= -18000 && sensors->roll_deg100 <= 18000) {
        telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_IMU_VALID;
        telemetry.pitch_deg100 = sensors->pitch_deg100;
        telemetry.roll_deg100 = sensors->roll_deg100;
        if (sensors->imu_stable) {
            telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_IMU_STABLE;
        }
    }
    if (sensors->power.sample_valid && sensors->power.battery_per_mille <= 1000U) {
        telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_POWER_VALID;
        telemetry.battery_per_mille = sensors->power.battery_per_mille;
        telemetry.external_power_present = sensors->power.external_power_present;
    }
    if (safety_state >= COMPANION_SAFETY_SAFE_IDLE &&
        safety_state <= COMPANION_SAFETY_EMERGENCY_STOP) {
        telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_SAFETY_VALID;
        telemetry.safety_state = (uint8_t)safety_state;
    }
    if (esp12f_observed) {
        telemetry.valid_flags |= COMPANION_UART_U5_TELEMETRY_ESP12F_OBSERVED;
        telemetry.esp12f_online = esp12f_online;
    }
    return telemetry;
}
