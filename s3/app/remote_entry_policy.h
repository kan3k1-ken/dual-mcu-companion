#ifndef COMPANION_S3_REMOTE_ENTRY_POLICY_H
#define COMPANION_S3_REMOTE_ENTRY_POLICY_H

#include "remote_entry_adapter.h"

#define COMPANION_S3_SESSION_MAX_AGE_MS (1800000U)
#define COMPANION_S3_WECHAT_PHOTO_INTERVAL_MS (300000U)
#define COMPANION_S3_ADMINISTRATOR_PHOTO_INTERVAL_MS (COMPANION_ADMINISTRATOR_PHOTO_INTERVAL_MS)
#define COMPANION_S3_MAX_MONOTONIC_INTERVAL_MS (0x7FFFFFFFU)

typedef struct {
    bool authenticated;
    companion_role_t role;
    uint32_t session_id;
    uint32_t session_started_ms;
    bool temporary_photo_granted;
    bool temporary_photo_has_been_taken;
    bool wechat_photo_has_been_taken;
    uint32_t last_wechat_photo_ms;
    /* The authenticated transport assigns monotonic request IDs per session.
     * Retaining the accepted WeChat ID rejects callback replay before any
     * downstream Agent or physical path is reachable. */
    bool wechat_request_id_seen;
    uint32_t wechat_request_session_id;
    uint32_t last_wechat_request_id;
    /* Administrator photo authorization is channel-independent. */
    bool administrator_photo_has_been_taken;
    uint32_t last_administrator_photo_ms;
} companion_s3_remote_policy_state_t;

typedef struct {
    companion_s3_remote_entry_request_t entry;
    uint32_t now_ms;
    uint32_t session_id;
} companion_s3_remote_policy_request_t;

typedef struct {
    bool accepted;
    companion_s3_remote_reason_t reason;
    companion_s3_remote_entry_result_t normalized;
} companion_s3_remote_policy_result_t;

/* Session and channel policy owned by the S3 remote-entry task. Current-photo
 * authorization is channel-independent for administrator interval limits;
 * member roles are rejected and temporary access remains one-shot. Callers
 * that stage a request must commit this state only with the accepted request. */
companion_s3_remote_policy_result_t
companion_s3_remote_policy_admit(companion_s3_remote_policy_state_t *state,
                                 const companion_s3_remote_policy_request_t *request);

#endif
