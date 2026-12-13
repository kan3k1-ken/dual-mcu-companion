#include "xiaozhi_activation_state.h"

#include <string.h>

void companion_s3_xiaozhi_activation_state_init(
    companion_s3_xiaozhi_activation_state_machine_t *machine) {
    if (machine != NULL) {
        (void)memset(machine, 0, sizeof(*machine));
        machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_IDLE;
    }
}

bool companion_s3_xiaozhi_activation_state_begin(
    companion_s3_xiaozhi_activation_state_machine_t *machine, const char *json, size_t json_bytes) {
    companion_s3_xiaozhi_activation_t parsed;

    if (machine == NULL ||
        !companion_s3_xiaozhi_activation_parse_response(json, json_bytes, &parsed)) {
        return false;
    }
    machine->response = parsed;
    machine->attempts = 0U;
    if (!parsed.has_code && !parsed.has_challenge && parsed.has_websocket_url &&
        parsed.has_websocket_token) {
        machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_ACTIVE;
        return true;
    }
    if (!parsed.has_code && !parsed.has_challenge) {
        machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_IDLE;
        return true;
    }
    if (!parsed.has_code || !parsed.has_challenge) {
        machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_FAILED;
        return false;
    }
    machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_CODE_AVAILABLE;
    return true;
}

bool companion_s3_xiaozhi_activation_state_on_activate_status(
    companion_s3_xiaozhi_activation_state_machine_t *machine, int http_status) {
    if (machine == NULL ||
        (machine->state != COMPANION_S3_XIAOZHI_ACTIVATION_CODE_AVAILABLE &&
         machine->state != COMPANION_S3_XIAOZHI_ACTIVATION_WAITING_FOR_BINDING)) {
        return false;
    }
    machine->attempts++;
    if (http_status == 200) {
        machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_ACTIVE;
        return true;
    }
    if (http_status == 202) {
        machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_WAITING_FOR_BINDING;
        return true;
    }
    machine->state = COMPANION_S3_XIAOZHI_ACTIVATION_FAILED;
    return false;
}

bool companion_s3_xiaozhi_activation_state_has_code(
    const companion_s3_xiaozhi_activation_state_machine_t *machine) {
    return machine != NULL && machine->response.has_code &&
           machine->state != COMPANION_S3_XIAOZHI_ACTIVATION_FAILED;
}

bool companion_s3_xiaozhi_activation_state_to_session(
    const companion_s3_xiaozhi_activation_state_machine_t *machine, const char *device_id,
    const char *client_id, uint32_t connect_timeout_ms,
    companion_s3_xiaozhi_session_config_t *session) {
    if (machine == NULL || machine->state != COMPANION_S3_XIAOZHI_ACTIVATION_ACTIVE) {
        return false;
    }
    return companion_s3_xiaozhi_activation_to_session(&machine->response, device_id, client_id,
                                                      connect_timeout_ms, session);
}
