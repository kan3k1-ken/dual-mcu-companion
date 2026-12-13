#include "online_ai_admission.h"

#include <string.h>

#define COMPANION_S3_ONLINE_AI_DEFAULT_MAX_TOKENS 128U
#define COMPANION_S3_ONLINE_AI_TURN_LIFETIME_MS 15000U

static bool session_is_current(const companion_s3_lan_http_runtime_t *lan, uint32_t now_ms) {
    return lan != NULL && lan->policy.authenticated && lan->policy.session_id != 0U &&
           (uint32_t)(now_ms - lan->policy.session_started_ms) < COMPANION_S3_SESSION_MAX_AGE_MS;
}

static bool request_is_valid(const companion_s3_lan_http_runtime_t *lan,
                             const companion_s3_lan_http_request_t *request) {
    (void)lan;
    return request != NULL && request->schema_version == COMPANION_S3_LAN_HTTP_SCHEMA_VERSION &&
           request->request_id != 0U &&
           request->action == COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST &&
           request->intent == COMPANION_INTENT_STOP && request->text_bytes > 0U &&
           request->text_bytes < sizeof(request->text) &&
           request->text_bytes <= COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX &&
           request->text[request->text_bytes] == '\0';
}

companion_s3_online_ai_admission_reason_t companion_s3_online_ai_admit_lan_text(
    const companion_s3_lan_http_runtime_t *lan, const companion_s3_lan_http_request_t *request,
    uint32_t now_ms, companion_s3_online_ai_runtime_request_t *turn) {
    if (lan == NULL || turn == NULL || !request_is_valid(lan, request)) {
        return COMPANION_S3_ONLINE_AI_ADMISSION_INVALID_REQUEST;
    }
    if (!session_is_current(lan, now_ms) || request->session_id != lan->policy.session_id ||
        request->role != lan->policy.role) {
        return COMPANION_S3_ONLINE_AI_ADMISSION_AUTH_REQUIRED;
    }
    if (lan->agent.connectivity != COMPANION_S3_CONNECTIVITY_ONLINE) {
        return COMPANION_S3_ONLINE_AI_ADMISSION_OFFLINE;
    }
    *turn = (companion_s3_online_ai_runtime_request_t){
        .request_id = request->request_id,
        .session_id = request->session_id,
        .authenticated = true,
        .network_online = true,
        .prompt_bytes = request->text_bytes,
        .max_output_tokens = COMPANION_S3_ONLINE_AI_DEFAULT_MAX_TOKENS,
        .deadline_ms = now_ms + COMPANION_S3_ONLINE_AI_TURN_LIFETIME_MS,
    };
    (void)memcpy(turn->prompt, request->text, (size_t)request->text_bytes + 1U);
    return COMPANION_S3_ONLINE_AI_ADMISSION_OK;
}
