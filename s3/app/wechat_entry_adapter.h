#ifndef COMPANION_S3_WECHAT_ENTRY_ADAPTER_H
#define COMPANION_S3_WECHAT_ENTRY_ADAPTER_H

#include "remote_entry_policy.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_WECHAT_SENDER_CAPACITY (64U)

typedef enum {
    COMPANION_S3_WECHAT_ENTRY_OK = 0,
    COMPANION_S3_WECHAT_ENTRY_INVALID_INPUT,
    COMPANION_S3_WECHAT_ENTRY_SIGNATURE_REQUIRED,
    COMPANION_S3_WECHAT_ENTRY_SENDER_INVALID,
    COMPANION_S3_WECHAT_ENTRY_POLICY_REJECTED
} companion_s3_wechat_entry_reason_t;

/**
 * A bounded message view produced by an external authenticated WeChat
 * transport. The sender bytes remain caller-owned and are never copied or
 * treated as credentials by this firmware-side adapter.
 */
typedef struct {
    const char *sender;
    size_t sender_length;
    uint32_t session_id;
    uint32_t request_id;
    uint32_t now_ms;
    companion_role_t role;
    companion_s3_remote_action_t action;
    companion_intent_t intent;
    bool capture_allowed;
    bool signature_verified;
} companion_s3_wechat_message_view_t;

typedef struct {
    bool accepted;
    companion_s3_wechat_entry_reason_t reason;
    companion_s3_remote_policy_result_t policy;
    /* Present only on acceptance; this proves the channel cannot be changed
     * by an external caller after validation. */
    companion_s3_remote_entry_request_t normalized_entry;
} companion_s3_wechat_entry_result_t;

/**
 * Admit one already parsed WeChat message into the shared S3 remote policy.
 * Signature verification, TLS, XML/JSON parsing, credential storage and
 * sender-to-role mapping belong to the external transport. This function does
 * no I/O, allocation, identity registration, U5 arbitration or physical
 * action. Rejected validation never mutates the policy state.
 */
companion_s3_wechat_entry_result_t
companion_s3_wechat_entry_admit(companion_s3_remote_policy_state_t *state,
                                const companion_s3_wechat_message_view_t *message);

#endif
