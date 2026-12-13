#include "session_bootstrap.h"

#include <stddef.h>

static companion_s3_session_bootstrap_result_t
rejected(companion_s3_session_bootstrap_reason_t reason) {
    return (companion_s3_session_bootstrap_result_t){
        .accepted = false,
        .reason = reason,
        .grant =
            {
                .role = COMPANION_ROLE_UNKNOWN,
                .session_id = 0U,
                .started_ms = 0U,
                .temporary_photo_granted = false,
            },
    };
}

static bool role_is_issuable(companion_role_t role) {
    return role == COMPANION_ROLE_TEMPORARY || role == COMPANION_ROLE_MEMBER ||
           role == COMPANION_ROLE_ADMINISTRATOR;
}

companion_s3_session_bootstrap_result_t
companion_s3_session_bootstrap_admit(const companion_s3_session_bootstrap_request_t *request) {
    companion_biometric_auth_result_t biometric;

    if (request == NULL || request->server_session_id == 0U ||
        !role_is_issuable(request->requested_role)) {
        return rejected(COMPANION_S3_SESSION_BOOTSTRAP_INVALID_INPUT);
    }

    biometric = companion_biometric_authenticate(&request->biometric);
    if (!biometric.authorized) {
        return rejected(COMPANION_S3_SESSION_BOOTSTRAP_BIOMETRIC_REJECTED);
    }
    if (request->requested_role == COMPANION_ROLE_ADMINISTRATOR &&
        !request->mobile_administrator_grant) {
        /* Device recognition can identify people, but cannot create or elevate
         * the unique administrator without a separately verified mobile grant. */
        return rejected(COMPANION_S3_SESSION_BOOTSTRAP_MOBILE_ADMIN_GRANT_REQUIRED);
    }

    return (companion_s3_session_bootstrap_result_t){
        .accepted = true,
        .reason = COMPANION_S3_SESSION_BOOTSTRAP_OK,
        .grant =
            {
                .role = request->requested_role,
                .session_id = request->server_session_id,
                .started_ms = request->issued_at_ms,
                .temporary_photo_granted = request->temporary_photo_granted,
            },
    };
}
