#include "remote_entry_adapter.h"

#include <stddef.h>

static companion_s3_remote_entry_result_t rejected(companion_s3_remote_reason_t reason) {
    return (companion_s3_remote_entry_result_t){
        .accepted = false,
        .reason = reason,
        .agent_request = {.intent = COMPANION_INTENT_STOP},
    };
}

static bool action_intent_matches(const companion_s3_remote_entry_request_t *request) {
    switch (request->action) {
    case COMPANION_S3_REMOTE_ACTION_STATUS:
    case COMPANION_S3_REMOTE_ACTION_ENVIRONMENT:
        return request->intent == COMPANION_INTENT_STATUS_REQUEST;
    case COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO:
        return request->intent == COMPANION_INTENT_PHOTO_REQUEST;
    case COMPANION_S3_REMOTE_ACTION_SPEAK:
        return request->intent == COMPANION_INTENT_SPEAK;
    case COMPANION_S3_REMOTE_ACTION_INTENT:
        /* Photo and speech have dedicated policy paths.  Keeping them out of
         * the generic intent action prevents a caller from avoiding the
         * capture/voice admission and resource reservations. */
        return (request->intent != COMPANION_INTENT_PHOTO_REQUEST) &&
               (request->intent != COMPANION_INTENT_SPEAK);
    case COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST:
        return true;
    case COMPANION_S3_REMOTE_ACTION_COUNT:
    default:
        return false;
    }
}

companion_s3_remote_entry_result_t
companion_s3_remote_entry_normalize(const companion_s3_remote_entry_request_t *request) {
    companion_s3_agent_request_t agent_request;

    if (request == NULL || request->channel < COMPANION_S3_REMOTE_CHANNEL_LAN_PWA ||
        request->channel >= COMPANION_S3_REMOTE_CHANNEL_COUNT ||
        request->action < COMPANION_S3_REMOTE_ACTION_STATUS ||
        request->action >= COMPANION_S3_REMOTE_ACTION_COUNT ||
        request->role <= COMPANION_ROLE_UNKNOWN || request->role > COMPANION_ROLE_ADMINISTRATOR ||
        request->request_id == 0U || request->intent < COMPANION_INTENT_STOP ||
        request->intent >= COMPANION_INTENT_COUNT) {
        return rejected(COMPANION_S3_REMOTE_INVALID_INPUT);
    }
    if (!request->authenticated) {
        return rejected(COMPANION_S3_REMOTE_AUTH_REQUIRED);
    }
    if (!action_intent_matches(request)) {
        return rejected(COMPANION_S3_REMOTE_INVALID_INPUT);
    }
    if (request->action == COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST) {
        return rejected(COMPANION_S3_REMOTE_NEEDS_AGENT_NORMALIZATION);
    }
    if ((request->action == COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO) &&
        (request->role == COMPANION_ROLE_MEMBER)) {
        /* A member has no current-photo scope on any remote channel. */
        return rejected(COMPANION_S3_REMOTE_ROLE_REJECTED);
    }
    if ((request->action == COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO) &&
        (request->channel == COMPANION_S3_REMOTE_CHANNEL_WECHAT) &&
        (request->role != COMPANION_ROLE_ADMINISTRATOR)) {
        return rejected(COMPANION_S3_REMOTE_ROLE_REJECTED);
    }
    if (request->action == COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO && !request->capture_allowed) {
        return rejected(COMPANION_S3_REMOTE_PRIVACY_REQUIRED);
    }

    agent_request = (companion_s3_agent_request_t){
        .intent = request->intent,
        .requires_remote = request->action == COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO,
        .requires_capture = request->action == COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO,
        .authenticated = request->authenticated,
        .capture_allowed = request->capture_allowed,
    };
    return (companion_s3_remote_entry_result_t){
        .accepted = true,
        .reason = COMPANION_S3_REMOTE_OK,
        .agent_request = agent_request,
    };
}
