#include "provisioning_authorization.h"

#include <stddef.h>

static companion_s3_provisioning_authorization_result_t
rejected(companion_s3_provisioning_authorization_reason_t reason) {
    return (companion_s3_provisioning_authorization_result_t){
        .authorized = false,
        .reason = reason,
        .authorization = {.session_id = 0U, .issued_at_ms = 0U, .authorized = false},
    };
}

companion_s3_provisioning_authorization_result_t
companion_s3_provisioning_authorize(const companion_s3_session_grant_t *grant,
                                    companion_role_t current_role, uint32_t current_session_id,
                                    uint32_t now_ms) {
    uint32_t elapsed_ms;

    if (grant == NULL || current_session_id == 0U || current_role < COMPANION_ROLE_TEMPORARY ||
        current_role > COMPANION_ROLE_ADMINISTRATOR) {
        return rejected(COMPANION_S3_PROVISIONING_AUTHORIZATION_INVALID_INPUT);
    }
    if (grant->role != COMPANION_ROLE_ADMINISTRATOR ||
        current_role != COMPANION_ROLE_ADMINISTRATOR) {
        return rejected(COMPANION_S3_PROVISIONING_AUTHORIZATION_ADMIN_REQUIRED);
    }
    if (grant->session_id == 0U || grant->session_id != current_session_id) {
        return rejected(COMPANION_S3_PROVISIONING_AUTHORIZATION_SESSION_MISMATCH);
    }
    elapsed_ms = (uint32_t)(now_ms - grant->started_ms);
    if (elapsed_ms > COMPANION_S3_PROVISIONING_MAX_SESSION_AGE_MS) {
        return rejected(COMPANION_S3_PROVISIONING_AUTHORIZATION_SESSION_EXPIRED);
    }
    return (companion_s3_provisioning_authorization_result_t){
        .authorized = true,
        .reason = COMPANION_S3_PROVISIONING_AUTHORIZATION_OK,
        .authorization =
            {
                .session_id = grant->session_id,
                .issued_at_ms = grant->started_ms,
                .authorized = true,
            },
    };
}

bool companion_s3_provisioning_authorization_is_valid(
    const companion_s3_provisioning_authorization_t *authorization) {
    return authorization != NULL && authorization->authorized && authorization->session_id != 0U;
}
