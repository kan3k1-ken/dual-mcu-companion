#include "espclaw_agent_runtime.h"

#include <stddef.h>
#include <string.h>

static companion_s3_espclaw_agent_result_t rejected(companion_s3_espclaw_agent_reason_t reason) {
    return (companion_s3_espclaw_agent_result_t){
        .accepted = false,
        .reason = reason,
        .skill = {.accepted = false, .reason = COMPANION_S3_ESPCLAW_SKILL_INVALID_INPUT},
    };
}

static companion_s3_espclaw_extension_result_t
extension_rejected(companion_s3_espclaw_extension_reason_t reason) {
    return (companion_s3_espclaw_extension_result_t){
        .accepted = false,
        .reason = reason,
    };
}

static companion_s3_espclaw_extension_owner_result_t
extension_owner_handoff(void *context, const companion_s3_espclaw_extension_token_t *token,
                        const companion_s3_espclaw_extension_service_request_t *request) {
    companion_s3_espclaw_agent_runtime_t *runtime = context;

    if (runtime == NULL || token == NULL || request == NULL || !runtime->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_FAULT;
    }
    if (request->capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT) {
        const companion_s3_agent_request_t agent_request = {
            .intent = request->intent,
            .requires_remote = false,
            .requires_capture = false,
            .authenticated = true,
            .capture_allowed = false,
        };

        return runtime->handoff(runtime->handoff_context, &agent_request, request->request_id)
                   ? COMPANION_S3_ESPCLAW_EXTENSION_OWNER_OK
                   : COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_REJECTED;
    }
    if (runtime->extension_owner == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_REJECTED;
    }
    return runtime->extension_owner(runtime->extension_owner_context, token, request);
}

bool companion_s3_espclaw_agent_runtime_init(companion_s3_espclaw_agent_runtime_t *runtime,
                                             companion_s3_espclaw_agent_handoff_fn handoff,
                                             void *handoff_context) {
    if (runtime == NULL || handoff == NULL) {
        return false;
    }
    (void)memset(runtime, 0, sizeof(*runtime));
    runtime->handoff = handoff;
    runtime->handoff_context = handoff_context;
    runtime->initialized = companion_s3_espclaw_extension_manager_init(&runtime->extensions);
    return runtime->initialized;
}

bool companion_s3_espclaw_agent_runtime_set_session(companion_s3_espclaw_agent_runtime_t *runtime,
                                                    companion_role_t role, uint32_t session_id,
                                                    uint32_t started_ms,
                                                    bool temporary_photo_granted) {
    if (runtime == NULL || !runtime->initialized || role <= COMPANION_ROLE_UNKNOWN ||
        role > COMPANION_ROLE_ADMINISTRATOR || session_id == 0U) {
        return false;
    }
    runtime->policy = (companion_s3_remote_policy_state_t){
        .authenticated = true,
        .role = role,
        .session_id = session_id,
        .session_started_ms = started_ms,
        .temporary_photo_granted = temporary_photo_granted,
    };
    return true;
}

void companion_s3_espclaw_agent_runtime_clear_session(
    companion_s3_espclaw_agent_runtime_t *runtime) {
    if (runtime == NULL) {
        return;
    }
    runtime->policy = (companion_s3_remote_policy_state_t){0};
}

companion_s3_espclaw_agent_result_t
companion_s3_espclaw_agent_runtime_execute(companion_s3_espclaw_agent_runtime_t *runtime,
                                           const companion_s3_espclaw_skill_request_t *request) {
    companion_s3_remote_policy_state_t policy_before;
    companion_s3_espclaw_skill_result_t skill;

    if (runtime == NULL || request == NULL) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_INVALID_ARGUMENT);
    }
    if (!runtime->initialized) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_NOT_INITIALIZED);
    }
    if (!runtime->policy.authenticated || runtime->policy.session_id == 0U) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_SESSION_REQUIRED);
    }
    if (request->session_id != runtime->policy.session_id ||
        request->role != runtime->policy.role) {
        return rejected(COMPANION_S3_ESPCLAW_AGENT_SESSION_MISMATCH);
    }

    policy_before = runtime->policy;
    skill = companion_s3_espclaw_skill_dispatch(&runtime->policy, request);
    if (!skill.accepted) {
        return (companion_s3_espclaw_agent_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_AGENT_SKILL_REJECTED,
            .skill = skill,
        };
    }
    if (!runtime->handoff(runtime->handoff_context, &skill.policy.normalized.agent_request,
                          request->request_id)) {
        /* A policy admission has no externally visible effect until the
         * target-owned handoff accepts it. Restore consumed one-shot and
         * replay state so a temporary queue failure cannot spend permission. */
        runtime->policy = policy_before;
        return (companion_s3_espclaw_agent_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_AGENT_HANDOFF_REJECTED,
            .skill = skill,
        };
    }
    return (companion_s3_espclaw_agent_result_t){
        .accepted = true,
        .reason = COMPANION_S3_ESPCLAW_AGENT_OK,
        .skill = skill,
    };
}

bool companion_s3_espclaw_agent_runtime_bind_extension_owner(
    companion_s3_espclaw_agent_runtime_t *runtime, companion_s3_espclaw_extension_owner_fn owner,
    void *owner_context) {
    if (runtime == NULL || !runtime->initialized) {
        return false;
    }
    runtime->extension_owner = owner;
    runtime->extension_owner_context = owner_context;
    return true;
}

static companion_s3_espclaw_extension_session_t
extension_session(const companion_s3_espclaw_agent_runtime_t *runtime, uint32_t now_ms) {
    return (companion_s3_espclaw_extension_session_t){
        .authenticated = runtime->policy.authenticated,
        .role = runtime->policy.role,
        .session_id = runtime->policy.session_id,
        .now_ms = now_ms,
    };
}

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_agent_runtime_install_extension(
    companion_s3_espclaw_agent_runtime_t *runtime,
    const companion_s3_espclaw_extension_manifest_t *manifest) {
    companion_s3_espclaw_extension_session_t session;

    if (runtime == NULL || manifest == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!runtime->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    session = extension_session(runtime, runtime->policy.session_started_ms);
    return companion_s3_espclaw_extension_install(&runtime->extensions, manifest, &session);
}

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_agent_runtime_set_extension_enabled(
    companion_s3_espclaw_agent_runtime_t *runtime, uint32_t extension_id, bool enabled) {
    companion_s3_espclaw_extension_session_t session;

    if (runtime == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!runtime->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    session = extension_session(runtime, runtime->policy.session_started_ms);
    return companion_s3_espclaw_extension_set_enabled(&runtime->extensions, extension_id, enabled,
                                                      &session);
}

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_agent_runtime_revoke_extension(companion_s3_espclaw_agent_runtime_t *runtime,
                                                    uint32_t extension_id) {
    companion_s3_espclaw_extension_session_t session;

    if (runtime == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!runtime->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    session = extension_session(runtime, runtime->policy.session_started_ms);
    return companion_s3_espclaw_extension_revoke(&runtime->extensions, extension_id, &session);
}

companion_s3_espclaw_extension_result_t companion_s3_espclaw_agent_runtime_execute_extension(
    companion_s3_espclaw_agent_runtime_t *runtime,
    const companion_s3_espclaw_extension_request_t *request) {
    companion_s3_espclaw_extension_session_t session;

    if (runtime == NULL || request == NULL) {
        return extension_rejected(COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT);
    }
    if (!runtime->initialized) {
        return extension_rejected(COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED);
    }
    if (!runtime->policy.authenticated || runtime->policy.session_id == 0U) {
        return extension_rejected(COMPANION_S3_ESPCLAW_EXTENSION_AUTH_REQUIRED);
    }
    session = extension_session(runtime, request->now_ms);
    return companion_s3_espclaw_extension_submit(&runtime->extensions, &session, request,
                                                 extension_owner_handoff, runtime);
}

companion_s3_espclaw_workflow_result_t companion_s3_espclaw_agent_runtime_execute_workflow(
    companion_s3_espclaw_agent_runtime_t *runtime,
    const companion_s3_espclaw_workflow_t *workflow) {
    companion_s3_espclaw_workflow_result_t result = {
        .accepted = false,
        .completed_steps = 0U,
        .failed_step = 0U,
        .reason = COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT,
    };
    uint8_t index;

    if (runtime == NULL || workflow == NULL || !runtime->initialized ||
        !companion_s3_espclaw_workflow_valid(workflow)) {
        return result;
    }
    for (index = 0U; index < workflow->step_count; ++index) {
        const companion_s3_espclaw_workflow_step_t *step = &workflow->steps[index];
        companion_s3_espclaw_extension_request_t request = {
            .extension_id = workflow->extension_id,
            .request_id = step->request_id,
            .now_ms = workflow->now_ms,
            .capability = step->capability,
            .operation = step->operation,
            .payload_length = step->payload_length,
            .usage = step->usage,
            .intent = step->intent,
            .requires_u5 = step->requires_u5,
            .privacy_admitted = step->privacy_admitted,
        };
        if (step->payload_length != 0U) {
            (void)memcpy(request.payload, step->payload, step->payload_length);
        }
        const companion_s3_espclaw_extension_result_t step_result =
            companion_s3_espclaw_agent_runtime_execute_extension(runtime, &request);

        if (!step_result.accepted) {
            result.failed_step = index;
            result.reason = step_result.reason;
            return result;
        }
        ++result.completed_steps;
    }
    result.accepted = true;
    result.failed_step = 0xFFU;
    result.reason = COMPANION_S3_ESPCLAW_EXTENSION_OK;
    return result;
}
