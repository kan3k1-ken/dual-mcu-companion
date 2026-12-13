#ifndef COMPANION_S3_COTA_U5_DURABLE_STATE_OWNER_H
#define COMPANION_S3_COTA_U5_DURABLE_STATE_OWNER_H

#include "s3_cota_session_owner.h"

#define COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES 28U
#define COMPANION_S3_COTA_U5_DURABLE_STATE_VERSION 1U

typedef struct {
    uint32_t swap_type;
    uint32_t admission_transaction;
    uint32_t install_transaction;
    uint8_t diagnostic;
    uint8_t image_state;
    uint8_t admission_result;
    uint8_t admission_valid;
    uint8_t install_result;
    uint8_t install_valid;
} companion_s3_cota_u5_durable_state_t;

typedef enum {
    COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_NONE = 0,
    COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_PEER_ERROR,
    COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_RESPONSE_INVALID
} companion_s3_cota_u5_durable_state_diagnostic_t;

typedef struct {
    companion_s3_cota_session_owner_t *session_owner;
    companion_s3_cota_u5_durable_state_t state;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    uint32_t sequence;
    uint8_t peer_error;
    companion_s3_cota_u5_durable_state_diagnostic_t diagnostic;
    bool initialized;
    bool pending;
    bool valid;
} companion_s3_cota_u5_durable_state_owner_t;

bool companion_s3_cota_u5_durable_state_owner_init(
    companion_s3_cota_u5_durable_state_owner_t *owner,
    companion_s3_cota_session_owner_t *session_owner);
void companion_s3_cota_u5_durable_state_owner_invalidate(
    companion_s3_cota_u5_durable_state_owner_t *owner);
bool companion_s3_cota_u5_durable_state_owner_start(
    companion_s3_cota_u5_durable_state_owner_t *owner, uint32_t timeout_ms);
bool companion_s3_cota_u5_durable_state_owner_poll(
    companion_s3_cota_u5_durable_state_owner_t *owner);
bool companion_s3_cota_u5_durable_state_owner_take(
    companion_s3_cota_u5_durable_state_owner_t *owner,
    companion_s3_cota_u5_durable_state_t *state);
bool companion_s3_cota_u5_durable_state_owner_take_diagnostic(
    companion_s3_cota_u5_durable_state_owner_t *owner,
    companion_s3_cota_u5_durable_state_diagnostic_t *diagnostic, uint8_t *peer_error);

#endif
