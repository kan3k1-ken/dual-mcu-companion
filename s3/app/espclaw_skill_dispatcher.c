#include "espclaw_skill_dispatcher.h"

#include <stddef.h>

static companion_s3_espclaw_skill_result_t rejected(companion_s3_espclaw_skill_reason_t reason) {
    return (companion_s3_espclaw_skill_result_t){
        .accepted = false,
        .reason = reason,
        .policy = {.accepted = false, .reason = COMPANION_S3_REMOTE_INVALID_INPUT},
    };
}

static bool skill_is_privileged_or_direct(companion_s3_espclaw_skill_t skill) {
    return skill == COMPANION_S3_ESPCLAW_SKILL_DIRECT_GPIO ||
           skill == COMPANION_S3_ESPCLAW_SKILL_DIRECT_UART ||
           skill == COMPANION_S3_ESPCLAW_SKILL_WIFI_PROVISION ||
           skill == COMPANION_S3_ESPCLAW_SKILL_ROLE_GRANT ||
           skill == COMPANION_S3_ESPCLAW_SKILL_BIOMETRIC_ENROLLMENT;
}

static bool normalize_skill(const companion_s3_espclaw_skill_request_t *request,
                            companion_s3_remote_entry_request_t *entry) {
    companion_s3_remote_action_t action;
    companion_intent_t intent;

    if (request == NULL || entry == NULL) {
        return false;
    }
    switch (request->skill) {
    case COMPANION_S3_ESPCLAW_SKILL_STATUS:
        action = COMPANION_S3_REMOTE_ACTION_STATUS;
        intent = COMPANION_INTENT_STATUS_REQUEST;
        break;
    case COMPANION_S3_ESPCLAW_SKILL_ENVIRONMENT:
        action = COMPANION_S3_REMOTE_ACTION_ENVIRONMENT;
        intent = COMPANION_INTENT_STATUS_REQUEST;
        break;
    case COMPANION_S3_ESPCLAW_SKILL_CURRENT_PHOTO:
        action = COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO;
        intent = COMPANION_INTENT_PHOTO_REQUEST;
        break;
    case COMPANION_S3_ESPCLAW_SKILL_SPEAK:
        action = COMPANION_S3_REMOTE_ACTION_SPEAK;
        intent = COMPANION_INTENT_SPEAK;
        break;
    case COMPANION_S3_ESPCLAW_SKILL_HIGH_LEVEL_INTENT:
        if (request->intent < COMPANION_INTENT_STOP || request->intent >= COMPANION_INTENT_COUNT ||
            request->intent == COMPANION_INTENT_PHOTO_REQUEST ||
            request->intent == COMPANION_INTENT_SPEAK) {
            return false;
        }
        action = COMPANION_S3_REMOTE_ACTION_INTENT;
        intent = request->intent;
        break;
    case COMPANION_S3_ESPCLAW_SKILL_TEXT:
    case COMPANION_S3_ESPCLAW_SKILL_DIRECT_GPIO:
    case COMPANION_S3_ESPCLAW_SKILL_DIRECT_UART:
    case COMPANION_S3_ESPCLAW_SKILL_WIFI_PROVISION:
    case COMPANION_S3_ESPCLAW_SKILL_ROLE_GRANT:
    case COMPANION_S3_ESPCLAW_SKILL_BIOMETRIC_ENROLLMENT:
    case COMPANION_S3_ESPCLAW_SKILL_COUNT:
    default:
        return false;
    }
    *entry = (companion_s3_remote_entry_request_t){
        .channel = request->channel,
        .action = action,
        .role = request->role,
        .authenticated = request->authenticated,
        .request_id = request->request_id,
        .intent = intent,
        .capture_allowed = request->capture_allowed,
    };
    return true;
}

companion_s3_espclaw_skill_result_t
companion_s3_espclaw_skill_dispatch(companion_s3_remote_policy_state_t *state,
                                    const companion_s3_espclaw_skill_request_t *request) {
    companion_s3_remote_entry_request_t entry;
    companion_s3_remote_policy_request_t policy_request;
    companion_s3_remote_policy_result_t policy;

    if (state == NULL || request == NULL || request->skill < COMPANION_S3_ESPCLAW_SKILL_STATUS ||
        request->skill >= COMPANION_S3_ESPCLAW_SKILL_COUNT || request->session_id == 0U ||
        request->request_id == 0U) {
        return rejected(COMPANION_S3_ESPCLAW_SKILL_INVALID_INPUT);
    }
    if (skill_is_privileged_or_direct(request->skill)) {
        return rejected(COMPANION_S3_ESPCLAW_SKILL_PRIVILEGE_REJECTED);
    }
    if (request->skill == COMPANION_S3_ESPCLAW_SKILL_TEXT) {
        return rejected(COMPANION_S3_ESPCLAW_SKILL_PROVIDER_REQUIRED);
    }
    if (!normalize_skill(request, &entry)) {
        return rejected(COMPANION_S3_ESPCLAW_SKILL_INVALID_INPUT);
    }
    policy_request = (companion_s3_remote_policy_request_t){
        .entry = entry,
        .now_ms = request->now_ms,
        .session_id = request->session_id,
    };
    policy = companion_s3_remote_policy_admit(state, &policy_request);
    if (!policy.accepted) {
        return (companion_s3_espclaw_skill_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_SKILL_POLICY_REJECTED,
            .policy = policy,
        };
    }
    return (companion_s3_espclaw_skill_result_t){
        .accepted = true,
        .reason = COMPANION_S3_ESPCLAW_SKILL_OK,
        .policy = policy,
    };
}
