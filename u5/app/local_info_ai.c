#include "local_info_ai.h"

#include <stddef.h>

static companion_u5_local_info_result_t rejected(companion_u5_local_reason_t reason) {
    return (companion_u5_local_info_result_t){
        .accepted = false,
        .reason = reason,
        .reply = COMPANION_U5_LOCAL_REPLY_STATUS,
        .intent = COMPANION_INTENT_STOP,
    };
}

static companion_u5_local_info_result_t accepted(companion_u5_local_reply_t reply) {
    return (companion_u5_local_info_result_t){
        .accepted = true,
        .reason = COMPANION_U5_LOCAL_REASON_OK,
        .reply = reply,
        .intent = COMPANION_INTENT_STATUS_REQUEST,
    };
}

companion_u5_local_info_result_t
companion_u5_local_info_answer(const companion_u5_local_info_request_t *request) {
    if (request == NULL || request->kind >= COMPANION_U5_LOCAL_INFO_COUNT ||
        request->role < COMPANION_ROLE_UNKNOWN || request->role > COMPANION_ROLE_ADMINISTRATOR) {
        return rejected(COMPANION_U5_LOCAL_REASON_INVALID_INPUT);
    }
    if (request->text_bytes > COMPANION_U5_LOCAL_MAX_TEXT_BYTES) {
        return rejected(COMPANION_U5_LOCAL_REASON_INPUT_TOO_LARGE);
    }
    if (request->kind == COMPANION_U5_LOCAL_INFO_PROFILE &&
        (!request->authenticated || request->role < COMPANION_ROLE_MEMBER)) {
        return rejected(COMPANION_U5_LOCAL_REASON_AUTH_REQUIRED);
    }
    if (request->kind == COMPANION_U5_LOCAL_INFO_ENVIRONMENT && !request->environment_available) {
        return rejected(COMPANION_U5_LOCAL_REASON_DATA_UNAVAILABLE);
    }
    if (request->kind == COMPANION_U5_LOCAL_INFO_PROFILE && !request->profile_available) {
        return rejected(COMPANION_U5_LOCAL_REASON_DATA_UNAVAILABLE);
    }

    switch (request->kind) {
    case COMPANION_U5_LOCAL_INFO_STATUS:
        return accepted(COMPANION_U5_LOCAL_REPLY_STATUS);
    case COMPANION_U5_LOCAL_INFO_ENVIRONMENT:
        return accepted(COMPANION_U5_LOCAL_REPLY_ENVIRONMENT);
    case COMPANION_U5_LOCAL_INFO_PROFILE:
        return accepted(COMPANION_U5_LOCAL_REPLY_PROFILE);
    case COMPANION_U5_LOCAL_INFO_COMMAND:
        return accepted(COMPANION_U5_LOCAL_REPLY_COMMAND);
    case COMPANION_U5_LOCAL_INFO_COUNT:
    default:
        return rejected(COMPANION_U5_LOCAL_REASON_INVALID_INPUT);
    }
}
