#ifndef COMPANION_S3_ESPCLAW_SKILL_DISPATCHER_H
#define COMPANION_S3_ESPCLAW_SKILL_DISPATCHER_H

#include "remote_entry_policy.h"

typedef enum {
    COMPANION_S3_ESPCLAW_SKILL_STATUS = 0,
    COMPANION_S3_ESPCLAW_SKILL_ENVIRONMENT,
    COMPANION_S3_ESPCLAW_SKILL_CURRENT_PHOTO,
    COMPANION_S3_ESPCLAW_SKILL_SPEAK,
    COMPANION_S3_ESPCLAW_SKILL_HIGH_LEVEL_INTENT,
    /* Text must be normalized by an admitted online/local AI provider. This
     * dispatcher deliberately has no keyword or natural-language parser. */
    COMPANION_S3_ESPCLAW_SKILL_TEXT,
    /* The remaining identifiers exist to make prohibited direct-operation
     * requests explicit and testable. They can never reach an S3 target or U5. */
    COMPANION_S3_ESPCLAW_SKILL_DIRECT_GPIO,
    COMPANION_S3_ESPCLAW_SKILL_DIRECT_UART,
    COMPANION_S3_ESPCLAW_SKILL_WIFI_PROVISION,
    COMPANION_S3_ESPCLAW_SKILL_ROLE_GRANT,
    COMPANION_S3_ESPCLAW_SKILL_BIOMETRIC_ENROLLMENT,
    COMPANION_S3_ESPCLAW_SKILL_COUNT
} companion_s3_espclaw_skill_t;

typedef enum {
    COMPANION_S3_ESPCLAW_SKILL_OK = 0,
    COMPANION_S3_ESPCLAW_SKILL_INVALID_INPUT,
    COMPANION_S3_ESPCLAW_SKILL_POLICY_REJECTED,
    COMPANION_S3_ESPCLAW_SKILL_PROVIDER_REQUIRED,
    COMPANION_S3_ESPCLAW_SKILL_PRIVILEGE_REJECTED
} companion_s3_espclaw_skill_reason_t;

typedef struct {
    companion_s3_remote_channel_t channel;
    companion_s3_espclaw_skill_t skill;
    companion_role_t role;
    bool authenticated;
    uint32_t session_id;
    uint32_t request_id;
    uint32_t now_ms;
    bool capture_allowed;
    companion_intent_t intent;
} companion_s3_espclaw_skill_request_t;

typedef struct {
    bool accepted;
    companion_s3_espclaw_skill_reason_t reason;
    companion_s3_remote_policy_result_t policy;
} companion_s3_espclaw_skill_result_t;

/* Owner: an already authenticated S3 Agent/skill adapter. Valid input names a
 * bounded allow-listed skill plus the established session facts. Return/error:
 * accepted results are normalized only through the existing remote-entry
 * policy, preserving session, role, replay and privacy checks. This function
 * does not create a session, parse text, grant a role, write configuration,
 * reserve a peripheral, send UART, or perform any U5 arbitration. Call
 * context: task or host-test; not ISR. Blocking/timeout: none. */
companion_s3_espclaw_skill_result_t
companion_s3_espclaw_skill_dispatch(companion_s3_remote_policy_state_t *state,
                                    const companion_s3_espclaw_skill_request_t *request);

#endif
