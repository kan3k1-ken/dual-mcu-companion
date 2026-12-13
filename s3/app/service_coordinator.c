#include "service_coordinator.h"

#include <stddef.h>

static companion_intent_t safe_intent(const companion_s3_agent_request_t *request) {
    if (request == NULL || request->intent < COMPANION_INTENT_STOP ||
        request->intent >= COMPANION_INTENT_COUNT) {
        return COMPANION_INTENT_STOP;
    }
    return request->intent;
}

static companion_s3_coordinator_result_t
invalid_result(const companion_s3_agent_request_t *request) {
    return (companion_s3_coordinator_result_t){
        .accepted = false,
        .intent = safe_intent(request),
        .execution = COMPANION_S3_AGENT_INVALID,
        .agent_reason = COMPANION_S3_AGENT_INVALID_INPUT,
        .scheduler_reason = COMPANION_S3_SCHEDULER_INVALID_INPUT,
        .provider_reason = COMPANION_S3_PROVIDER_INVALID_INPUT,
        .provider_checked = false,
    };
}

static bool mode_service_matches(companion_s3_mode_t mode, companion_s3_service_t service) {
    switch (mode) {
    case COMPANION_S3_MODE_CONVERSATION:
        return service == COMPANION_S3_SERVICE_VOICE_SESSION;
    case COMPANION_S3_MODE_VISION:
        return service == COMPANION_S3_SERVICE_VISION_INFERENCE;
    case COMPANION_S3_MODE_LOCAL_MODEL:
        return service == COMPANION_S3_SERVICE_LOCAL_MODEL_INFERENCE;
    case COMPANION_S3_MODE_REMOTE_OBSERVATION:
        return service == COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD;
    case COMPANION_S3_MODE_STANDBY:
    case COMPANION_S3_MODE_COUNT:
    default:
        return false;
    }
}

static bool local_voice_provider(companion_s3_provider_kind_t provider) {
    return provider == COMPANION_S3_PROVIDER_ASR || provider == COMPANION_S3_PROVIDER_TTS;
}

static bool conversation_output_matches(companion_s3_provider_kind_t provider,
                                        companion_s3_provider_output_t output) {
    switch (provider) {
    case COMPANION_S3_PROVIDER_ASR:
        return output == COMPANION_S3_PROVIDER_OUTPUT_TEXT;
    case COMPANION_S3_PROVIDER_TTS:
        return output == COMPANION_S3_PROVIDER_OUTPUT_AUDIO;
    case COMPANION_S3_PROVIDER_REMOTE:
        return output == COMPANION_S3_PROVIDER_OUTPUT_TEXT ||
               output == COMPANION_S3_PROVIDER_OUTPUT_AUDIO;
    case COMPANION_S3_PROVIDER_LOCAL_MODEL:
    case COMPANION_S3_PROVIDER_COUNT:
    default:
        return false;
    }
}

static bool mapping_matches(const companion_s3_agent_result_t *agent_result,
                            const companion_s3_agent_request_t *agent_request,
                            companion_s3_mode_t mode,
                            const companion_s3_provider_request_t *provider_request,
                            companion_s3_provider_reason_t *reason) {
    if (agent_result == NULL || agent_request == NULL || provider_request == NULL ||
        reason == NULL) {
        return false;
    }
    *reason = COMPANION_S3_PROVIDER_INVALID_INPUT;
    if (provider_request->intent != agent_request->intent) {
        *reason = COMPANION_S3_PROVIDER_OUTPUT_INVALID;
        return false;
    }
    if (!provider_request->high_load_exclusive) {
        *reason = COMPANION_S3_PROVIDER_RESOURCE_CONFLICT;
        return false;
    }
    switch (mode) {
    case COMPANION_S3_MODE_CONVERSATION:
        if (!conversation_output_matches(provider_request->provider, provider_request->output)) {
            *reason = COMPANION_S3_PROVIDER_OUTPUT_INVALID;
            return false;
        }
        if (agent_result->execution == COMPANION_S3_AGENT_LOCAL &&
            !agent_request->requires_remote && !agent_request->requires_capture &&
            !provider_request->capture_used && local_voice_provider(provider_request->provider) &&
            conversation_output_matches(provider_request->provider, provider_request->output)) {
            return true;
        }
        if (agent_result->execution == COMPANION_S3_AGENT_REMOTE &&
            agent_request->requires_remote && !agent_request->requires_capture &&
            !provider_request->capture_used &&
            provider_request->provider == COMPANION_S3_PROVIDER_REMOTE &&
            conversation_output_matches(provider_request->provider, provider_request->output)) {
            return true;
        }
        return false;
    case COMPANION_S3_MODE_VISION:
        return agent_result->execution == COMPANION_S3_AGENT_LOCAL &&
               !agent_request->requires_remote && agent_request->requires_capture &&
               agent_request->capture_allowed &&
               provider_request->provider == COMPANION_S3_PROVIDER_LOCAL_MODEL &&
               provider_request->output == COMPANION_S3_PROVIDER_OUTPUT_VISION_EVENT &&
               provider_request->capture_used && provider_request->capture_allowed;
    case COMPANION_S3_MODE_LOCAL_MODEL:
        return agent_result->execution == COMPANION_S3_AGENT_LOCAL &&
               !agent_request->requires_remote && !agent_request->requires_capture &&
               provider_request->provider == COMPANION_S3_PROVIDER_LOCAL_MODEL &&
               !provider_request->capture_used &&
               (provider_request->output == COMPANION_S3_PROVIDER_OUTPUT_TEXT ||
                provider_request->output == COMPANION_S3_PROVIDER_OUTPUT_DECLARED_INTENT ||
                provider_request->output == COMPANION_S3_PROVIDER_OUTPUT_ERROR);
    case COMPANION_S3_MODE_REMOTE_OBSERVATION:
        return agent_result->execution == COMPANION_S3_AGENT_REMOTE &&
               agent_request->requires_remote && agent_request->requires_capture &&
               agent_request->capture_allowed &&
               provider_request->provider == COMPANION_S3_PROVIDER_REMOTE &&
               provider_request->output == COMPANION_S3_PROVIDER_OUTPUT_VISION_EVENT &&
               provider_request->capture_used && provider_request->capture_allowed;
    case COMPANION_S3_MODE_STANDBY:
    case COMPANION_S3_MODE_COUNT:
    default:
        return false;
    }
}

companion_s3_coordinator_result_t companion_s3_service_execute(
    const companion_s3_agent_state_t *agent_state, companion_s3_scheduler_state_t *scheduler_state,
    const companion_s3_agent_request_t *agent_request, companion_s3_mode_t mode,
    companion_s3_service_t service, const companion_s3_provider_request_t *provider_request) {
    companion_s3_coordinator_result_t result;
    companion_s3_agent_result_t agent_result;
    companion_s3_scheduler_result_t scheduler_result;
    companion_s3_provider_result_t provider_result;

    if (agent_state == NULL || scheduler_state == NULL || agent_request == NULL ||
        provider_request == NULL) {
        return invalid_result(agent_request);
    }

    agent_result = companion_s3_agent_admit(agent_state, agent_request);
    result = (companion_s3_coordinator_result_t){
        .accepted = false,
        .intent = agent_result.intent,
        .execution = agent_result.execution,
        .agent_reason = agent_result.reason,
        .scheduler_reason = COMPANION_S3_SCHEDULER_INVALID_INPUT,
        .provider_reason = COMPANION_S3_PROVIDER_INVALID_INPUT,
        .provider_checked = false,
    };
    if (!agent_result.accepted) {
        return result;
    }

    if (!mode_service_matches(mode, service)) {
        result.scheduler_reason = COMPANION_S3_SCHEDULER_MODE_SERVICE_MISMATCH;
        return result;
    }
    if (!mapping_matches(&agent_result, agent_request, mode, provider_request,
                         &result.provider_reason)) {
        result.scheduler_reason = COMPANION_S3_SCHEDULER_MODE_SERVICE_MISMATCH;
        return result;
    }

    provider_result = companion_s3_provider_validate(provider_request);
    result.provider_checked = true;
    result.provider_reason = provider_result.reason;
    if (!provider_result.accepted) {
        return result;
    }

    scheduler_result = companion_s3_scheduler_select(scheduler_state, mode, service);
    result.scheduler_reason = scheduler_result.reason;
    if (!scheduler_result.accepted) {
        return result;
    }

    result.accepted = true;
    return result;
}
