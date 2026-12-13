#include "device_status_service.h"

#include <stddef.h>

static companion_u5_device_status_result_t unknown_result(void) {
    return (companion_u5_device_status_result_t){
        .valid = false,
        .status = COMPANION_U5_DEVICE_STATUS_UNKNOWN,
        .network = COMPANION_U5_NETWORK_NONE,
        .attention_required = true,
        .camera_available = false,
        .microphone_available = false,
    };
}

static bool safety_valid(companion_safety_state_t state) {
    return state <= COMPANION_SAFETY_EMERGENCY_STOP;
}

static bool environment_valid(companion_environment_condition_t condition) {
    return condition < COMPANION_ENVIRONMENT_CONDITION_COUNT;
}

static bool privacy_known(companion_physical_resource_state_t state) {
    return state != COMPANION_PHYSICAL_RESOURCE_UNKNOWN;
}

companion_u5_device_status_result_t
companion_u5_device_status_project(const companion_u5_device_status_input_t *input) {
    companion_u5_device_status_result_t result;
    bool sensor_attention;

    if (input == NULL || !safety_valid(input->safety_state) ||
        !environment_valid(input->environment_condition) ||
        !privacy_known(input->camera_privacy_state) ||
        !privacy_known(input->microphone_privacy_state)) {
        return unknown_result();
    }

    result.valid = true;
    result.network = COMPANION_U5_NETWORK_NONE;
    if (input->s3_network_available && input->esp12f_network_available) {
        result.network = COMPANION_U5_NETWORK_BOTH;
    } else if (input->s3_network_available) {
        result.network = COMPANION_U5_NETWORK_S3_PRIMARY;
    } else if (input->esp12f_network_available) {
        result.network = COMPANION_U5_NETWORK_ESP12F_FALLBACK;
    }
    result.camera_available = input->camera_privacy_state == COMPANION_PHYSICAL_RESOURCE_ENABLED;
    result.microphone_available =
        input->microphone_privacy_state == COMPANION_PHYSICAL_RESOURCE_ENABLED;
    sensor_attention = !input->tof_clear || !input->imu_stable || !input->power_ok ||
                       input->environment_condition != COMPANION_ENVIRONMENT_CONDITION_NONE;
    result.attention_required = sensor_attention ||
                                result.network != COMPANION_U5_NETWORK_S3_PRIMARY ||
                                !result.camera_available || !result.microphone_available;
    if (input->safety_state == COMPANION_SAFETY_EMERGENCY_STOP) {
        result.status = COMPANION_U5_DEVICE_STATUS_EMERGENCY;
        result.attention_required = true;
    } else if (sensor_attention || input->safety_state != COMPANION_SAFETY_ACTIVE ||
               result.network != COMPANION_U5_NETWORK_S3_PRIMARY || !result.camera_available ||
               !result.microphone_available) {
        result.status = COMPANION_U5_DEVICE_STATUS_ATTENTION;
    } else {
        result.status = COMPANION_U5_DEVICE_STATUS_NOMINAL;
    }
    return result;
}
