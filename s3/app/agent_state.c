#include "agent_state.h"

#include <stddef.h>

static companion_intent_t safe_intent(const companion_s3_agent_request_t *request) {
    if (request == NULL || request->intent < COMPANION_INTENT_STOP ||
        request->intent >= COMPANION_INTENT_COUNT) {
        return COMPANION_INTENT_STOP;
    }
    return request->intent;
}

static companion_s3_agent_result_t result_for(const companion_s3_agent_request_t *request,
                                              bool accepted,
                                              companion_s3_agent_execution_t execution,
                                              companion_s3_agent_reason_t reason) {
    companion_s3_agent_result_t result = {
        .accepted = accepted,
        .execution = execution,
        .reason = reason,
        .intent = safe_intent(request),
    };
    return result;
}

companion_s3_agent_result_t companion_s3_agent_admit(const companion_s3_agent_state_t *state,
                                                     const companion_s3_agent_request_t *request) {
    if (state == NULL || request == NULL ||
        state->connectivity < COMPANION_S3_CONNECTIVITY_UNKNOWN ||
        state->connectivity > COMPANION_S3_CONNECTIVITY_ONLINE ||
        request->intent < COMPANION_INTENT_STOP || request->intent >= COMPANION_INTENT_COUNT) {
        return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                          COMPANION_S3_AGENT_INVALID_INPUT);
    }
    if (request->requires_remote) {
        if (state->connectivity != COMPANION_S3_CONNECTIVITY_ONLINE) {
            return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                              COMPANION_S3_AGENT_OFFLINE_FALLBACK);
        }
        if (!request->authenticated) {
            return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                              COMPANION_S3_AGENT_AUTH_REQUIRED);
        }
        if (request->requires_capture && !request->capture_allowed) {
            return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                              COMPANION_S3_AGENT_PRIVACY_REQUIRED);
        }
        return result_for(request, true, COMPANION_S3_AGENT_REMOTE, COMPANION_S3_AGENT_OK);
    }
    if (request->requires_capture && !request->capture_allowed) {
        return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                          COMPANION_S3_AGENT_PRIVACY_REQUIRED);
    }
    if (request->requires_capture && state->connectivity != COMPANION_S3_CONNECTIVITY_ONLINE) {
        return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                          COMPANION_S3_AGENT_OFFLINE_FALLBACK);
    }
    if (state->connectivity == COMPANION_S3_CONNECTIVITY_UNKNOWN) {
        return result_for(request, false, COMPANION_S3_AGENT_INVALID,
                          COMPANION_S3_AGENT_OFFLINE_FALLBACK);
    }
    return result_for(request, true, COMPANION_S3_AGENT_LOCAL, COMPANION_S3_AGENT_OK);
}
