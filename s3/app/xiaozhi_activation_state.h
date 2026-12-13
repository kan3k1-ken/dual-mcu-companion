#ifndef COMPANION_S3_XIAOZHI_ACTIVATION_STATE_H
#define COMPANION_S3_XIAOZHI_ACTIVATION_STATE_H

#include "xiaozhi_activation.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_XIAOZHI_ACTIVATION_IDLE = 0,
    COMPANION_S3_XIAOZHI_ACTIVATION_CODE_AVAILABLE,
    COMPANION_S3_XIAOZHI_ACTIVATION_WAITING_FOR_BINDING,
    COMPANION_S3_XIAOZHI_ACTIVATION_ACTIVE,
    COMPANION_S3_XIAOZHI_ACTIVATION_FAILED
} companion_s3_xiaozhi_activation_state_t;

typedef struct {
    companion_s3_xiaozhi_activation_state_t state;
    companion_s3_xiaozhi_activation_t response;
    uint32_t attempts;
} companion_s3_xiaozhi_activation_state_machine_t;

void companion_s3_xiaozhi_activation_state_init(
    companion_s3_xiaozhi_activation_state_machine_t *machine);

bool companion_s3_xiaozhi_activation_state_begin(
    companion_s3_xiaozhi_activation_state_machine_t *machine, const char *json, size_t json_bytes);

/* Maps the official /activate HTTP result: 200 = active, 202 = keep polling. */
bool companion_s3_xiaozhi_activation_state_on_activate_status(
    companion_s3_xiaozhi_activation_state_machine_t *machine, int http_status);

bool companion_s3_xiaozhi_activation_state_has_code(
    const companion_s3_xiaozhi_activation_state_machine_t *machine);

/* The official OTA check owns the protocol configuration. A successful
 * /activate response is a binding acknowledgement and need not repeat that
 * configuration, so derive the session from the retained OTA state. */
bool companion_s3_xiaozhi_activation_state_to_session(
    const companion_s3_xiaozhi_activation_state_machine_t *machine, const char *device_id,
    const char *client_id, uint32_t connect_timeout_ms,
    companion_s3_xiaozhi_session_config_t *session);

#endif
