#ifndef COMPANION_S3_OWNER_IDENTITY_TARGET_H
#define COMPANION_S3_OWNER_IDENTITY_TARGET_H

#include "owner_identity.h"
#include "u5_uart_backend.h"

typedef struct {
    companion_s3_owner_identity_t identity;
    companion_s3_u5_uart_backend_t *uart;
    void *session_context;
    bool (*next_session_id)(void *context, uint32_t *session_id);
    SemaphoreHandle_t mutex;
    StaticSemaphore_t mutex_storage;
    companion_uart_pin_result_frame_t pin_result;
    bool pin_result_pending;
} companion_s3_owner_identity_target_t;

bool companion_s3_owner_identity_target_init(
    companion_s3_owner_identity_target_t *target, companion_s3_u5_uart_backend_t *uart,
    bool (*next_session_id)(void *context, uint32_t *session_id), void *session_context);
const char *companion_s3_owner_identity_target_begin(companion_s3_owner_identity_target_t *target,
                                                     companion_s3_administrator_pairing_t *pairing,
                                                     const char *proof, size_t proof_length,
                                                     const char *pin, size_t pin_length,
                                                     const uint8_t *name, size_t name_length,
                                                     uint32_t now_ms);
const char *
companion_s3_owner_identity_target_login(companion_s3_owner_identity_target_t *target,
                                         const char *pin, size_t pin_length, uint32_t now_ms,
                                         companion_s3_session_grant_t *grant,
                                         char name[COMPANION_UART_OWNER_PROVISION_NAME_BYTES + 1U]);
bool companion_s3_owner_identity_target_status(companion_s3_owner_identity_target_t *target,
                                               companion_s3_owner_state_t *state,
                                               const char **reason);
bool companion_s3_owner_identity_target_matches_pin(companion_s3_owner_identity_target_t *target,
                                                    const char *pin, size_t pin_length,
                                                    bool *matched);
void companion_s3_owner_identity_target_clear_login_failure(
    companion_s3_owner_identity_target_t *target);
/* Called only by the main-loop UART RX owner after its driver poll. */
void companion_s3_owner_identity_target_service(companion_s3_owner_identity_target_t *target,
                                                uint32_t now_ms);

#endif
