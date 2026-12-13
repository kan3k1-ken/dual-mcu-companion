#ifndef COMPANION_S3_ESPCLAW_AGENT_RUNTIME_H
#define COMPANION_S3_ESPCLAW_AGENT_RUNTIME_H

#include "espclaw_skill_dispatcher.h"
#include "espclaw_extension.h"
#include "espclaw_workflow.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_ESPCLAW_AGENT_OK = 0,
    COMPANION_S3_ESPCLAW_AGENT_INVALID_ARGUMENT,
    COMPANION_S3_ESPCLAW_AGENT_NOT_INITIALIZED,
    COMPANION_S3_ESPCLAW_AGENT_SESSION_REQUIRED,
    COMPANION_S3_ESPCLAW_AGENT_SESSION_MISMATCH,
    COMPANION_S3_ESPCLAW_AGENT_SKILL_REJECTED,
    COMPANION_S3_ESPCLAW_AGENT_HANDOFF_REJECTED,
    COMPANION_S3_ESPCLAW_AGENT_EXTENSION_OWNER_REQUIRED,
    COMPANION_S3_ESPCLAW_AGENT_EXTENSION_REJECTED
} companion_s3_espclaw_agent_reason_t;

typedef struct {
    bool accepted;
    companion_s3_espclaw_agent_reason_t reason;
    companion_s3_espclaw_skill_result_t skill;
} companion_s3_espclaw_agent_result_t;

typedef bool (*companion_s3_espclaw_agent_handoff_fn)(void *context,
                                                      const companion_s3_agent_request_t *request,
                                                      uint32_t request_id);

typedef struct {
    companion_s3_remote_policy_state_t policy;
    companion_s3_espclaw_extension_manager_t extensions;
    companion_s3_espclaw_agent_handoff_fn handoff;
    void *handoff_context;
    companion_s3_espclaw_extension_owner_fn extension_owner;
    void *extension_owner_context;
    bool initialized;
} companion_s3_espclaw_agent_runtime_t;

/* Initializes a fixed-memory Agent owner. No session is active after init. */
bool companion_s3_espclaw_agent_runtime_init(companion_s3_espclaw_agent_runtime_t *runtime,
                                             companion_s3_espclaw_agent_handoff_fn handoff,
                                             void *handoff_context);

/* Replaces the authenticated session facts; role grants remain external. */
bool companion_s3_espclaw_agent_runtime_set_session(companion_s3_espclaw_agent_runtime_t *runtime,
                                                    companion_role_t role, uint32_t session_id,
                                                    uint32_t started_ms,
                                                    bool temporary_photo_granted);

/* Closes the session and clears replay/photo state. */
void companion_s3_espclaw_agent_runtime_clear_session(
    companion_s3_espclaw_agent_runtime_t *runtime);

/* Dispatches one already normalized skill request and hands it to the owner
 * callback only after the shared remote policy accepts it. The callback must
 * forward high-level intent to the existing U5-arbitrated path. */
companion_s3_espclaw_agent_result_t
companion_s3_espclaw_agent_runtime_execute(companion_s3_espclaw_agent_runtime_t *runtime,
                                           const companion_s3_espclaw_skill_request_t *request);

/* Binds owners for non-intent high-level services (storage, UI, audio, AI,
 * network, games and OTA). The callback receives no raw pointers or hardware
 * handles and may be cleared by passing NULL. */
bool companion_s3_espclaw_agent_runtime_bind_extension_owner(
    companion_s3_espclaw_agent_runtime_t *runtime, companion_s3_espclaw_extension_owner_fn owner,
    void *owner_context);

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_agent_runtime_install_extension(
    companion_s3_espclaw_agent_runtime_t *runtime,
    const companion_s3_espclaw_extension_manifest_t *manifest);

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_agent_runtime_set_extension_enabled(
    companion_s3_espclaw_agent_runtime_t *runtime, uint32_t extension_id, bool enabled);

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_agent_runtime_revoke_extension(companion_s3_espclaw_agent_runtime_t *runtime,
                                                    uint32_t extension_id);

/* Executes one extension request in the current authenticated session. A
 * HIGH_LEVEL_INTENT request is routed through the existing U5 handoff; every
 * other capability requires the separately bound high-level service owner. */
companion_s3_espclaw_extension_result_t companion_s3_espclaw_agent_runtime_execute_extension(
    companion_s3_espclaw_agent_runtime_t *runtime,
    const companion_s3_espclaw_extension_request_t *request);

/* Executes a fixed-size declarative workflow by resubmitting every step to
 * the existing extension manager. A failure stops the sequence; completed
 * steps are reported because service owners may have already produced
 * externally visible high-level effects. */
companion_s3_espclaw_workflow_result_t companion_s3_espclaw_agent_runtime_execute_workflow(
    companion_s3_espclaw_agent_runtime_t *runtime, const companion_s3_espclaw_workflow_t *workflow);

#endif
