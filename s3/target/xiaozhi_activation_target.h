#ifndef COMPANION_S3_XIAOZHI_ACTIVATION_TARGET_H
#define COMPANION_S3_XIAOZHI_ACTIVATION_TARGET_H

#include "xiaozhi_activation_state.h"
#include "xiaozhi_websocket_session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_XIAOZHI_OTA_URL_MAX 192U
#define COMPANION_S3_XIAOZHI_OTA_RESPONSE_MAX 4096U
#define COMPANION_S3_XIAOZHI_OTA_ID_MAX 64U

typedef struct {
    companion_s3_xiaozhi_activation_state_machine_t state;
    char ota_url[COMPANION_S3_XIAOZHI_OTA_URL_MAX + 1U];
    char device_id[COMPANION_S3_XIAOZHI_OTA_ID_MAX + 1U];
    char client_id[COMPANION_S3_XIAOZHI_OTA_ID_MAX + 1U];
    uint8_t response[COMPANION_S3_XIAOZHI_OTA_RESPONSE_MAX + 1U];
    size_t response_bytes;
    bool initialized;
} companion_s3_xiaozhi_activation_target_t;

bool companion_s3_xiaozhi_activation_target_init(companion_s3_xiaozhi_activation_target_t *target,
                                                 const char *ota_url, const char *device_id,
                                                 const char *client_id);

/* Performs the official POST version check and parses activation.code/challenge. */
bool companion_s3_xiaozhi_activation_target_check(companion_s3_xiaozhi_activation_target_t *target,
                                                  const char *system_info_json,
                                                  size_t system_info_bytes);

/* Performs the official /activate request. HTTP 202 remains retryable. */
bool companion_s3_xiaozhi_activation_target_activate(
    companion_s3_xiaozhi_activation_target_t *target);

const companion_s3_xiaozhi_activation_t *
companion_s3_xiaozhi_activation_target_code(const companion_s3_xiaozhi_activation_target_t *target);

/* Converts the latest official response into the existing session contract.
 * Only an ACTIVE target with a complete websocket pair is accepted. */
bool companion_s3_xiaozhi_activation_target_session(
    const companion_s3_xiaozhi_activation_target_t *target, uint32_t connect_timeout_ms,
    companion_s3_xiaozhi_session_config_t *session);

#endif
