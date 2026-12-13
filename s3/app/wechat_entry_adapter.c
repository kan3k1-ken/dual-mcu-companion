#include "wechat_entry_adapter.h"

#include <stddef.h>

static companion_s3_wechat_entry_result_t reject(companion_s3_wechat_entry_reason_t reason) {
    return (companion_s3_wechat_entry_result_t){
        .accepted = false,
        .reason = reason,
        .policy = {.accepted = false, .reason = COMPANION_S3_REMOTE_INVALID_INPUT},
        .normalized_entry = {0},
    };
}

static bool sender_is_bounded(const companion_s3_wechat_message_view_t *message) {
    if (message == NULL || message->sender == NULL || message->sender_length == 0U ||
        message->sender_length > COMPANION_S3_WECHAT_SENDER_CAPACITY) {
        return false;
    }
    for (size_t index = 0U; index < message->sender_length; ++index) {
        if (message->sender[index] == '\0') {
            return false;
        }
    }
    return true;
}

companion_s3_wechat_entry_result_t
companion_s3_wechat_entry_admit(companion_s3_remote_policy_state_t *state,
                                const companion_s3_wechat_message_view_t *message) {
    companion_s3_remote_policy_request_t request;
    companion_s3_remote_policy_result_t policy;

    if (state == NULL || message == NULL || message->session_id == 0U ||
        message->request_id == 0U) {
        return reject(COMPANION_S3_WECHAT_ENTRY_INVALID_INPUT);
    }
    if (!message->signature_verified) {
        return reject(COMPANION_S3_WECHAT_ENTRY_SIGNATURE_REQUIRED);
    }
    if (!sender_is_bounded(message)) {
        return reject(COMPANION_S3_WECHAT_ENTRY_SENDER_INVALID);
    }

    request = (companion_s3_remote_policy_request_t){
        .entry =
            {
                .channel = COMPANION_S3_REMOTE_CHANNEL_WECHAT,
                .action = message->action,
                .role = message->role,
                .authenticated = true,
                .request_id = message->request_id,
                .intent = message->intent,
                .capture_allowed = message->capture_allowed,
            },
        .now_ms = message->now_ms,
        .session_id = message->session_id,
    };
    policy = companion_s3_remote_policy_admit(state, &request);
    if (!policy.accepted) {
        return (companion_s3_wechat_entry_result_t){
            .accepted = false,
            .reason = COMPANION_S3_WECHAT_ENTRY_POLICY_REJECTED,
            .policy = policy,
            .normalized_entry = {0},
        };
    }
    return (companion_s3_wechat_entry_result_t){
        .accepted = true,
        .reason = COMPANION_S3_WECHAT_ENTRY_OK,
        .policy = policy,
        .normalized_entry = request.entry,
    };
}
