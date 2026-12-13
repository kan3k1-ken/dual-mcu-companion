#ifndef COMPANION_S3_REMOTE_ENTRY_ADAPTER_H
#define COMPANION_S3_REMOTE_ENTRY_ADAPTER_H

#include <stdbool.h>
#include <stdint.h>

#include "agent_state.h"

typedef enum {
    COMPANION_S3_REMOTE_CHANNEL_LAN_PWA = 0,
    COMPANION_S3_REMOTE_CHANNEL_WECHAT,
    COMPANION_S3_REMOTE_CHANNEL_XIAOZHI,
    COMPANION_S3_REMOTE_CHANNEL_COUNT
} companion_s3_remote_channel_t;

typedef enum {
    COMPANION_S3_REMOTE_ACTION_STATUS = 0,
    COMPANION_S3_REMOTE_ACTION_ENVIRONMENT,
    COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST,
    COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO,
    COMPANION_S3_REMOTE_ACTION_SPEAK,
    COMPANION_S3_REMOTE_ACTION_INTENT,
    COMPANION_S3_REMOTE_ACTION_COUNT
} companion_s3_remote_action_t;

typedef enum {
    COMPANION_S3_REMOTE_OK = 0,
    COMPANION_S3_REMOTE_INVALID_INPUT,
    COMPANION_S3_REMOTE_AUTH_REQUIRED,
    COMPANION_S3_REMOTE_ROLE_REJECTED,
    COMPANION_S3_REMOTE_PRIVACY_REQUIRED,
    COMPANION_S3_REMOTE_NEEDS_AGENT_NORMALIZATION
} companion_s3_remote_reason_t;

typedef struct {
    companion_s3_remote_channel_t channel;
    companion_s3_remote_action_t action;
    companion_role_t role;
    bool authenticated;
    uint32_t request_id;
    companion_intent_t intent;
    bool capture_allowed;
} companion_s3_remote_entry_request_t;

typedef struct {
    bool accepted;
    companion_s3_remote_reason_t reason;
    companion_s3_agent_request_t agent_request;
} companion_s3_remote_entry_result_t;

/* Owner: an authenticated remote entry adapter. The generic INTENT action
 * carries only non-capture, non-voice high-level intents; PHOTO_REQUEST and
 * SPEAK must use their dedicated policy/resource paths. Current-photo
 * normalization rejects member roles on every channel; the session-policy
 * layer still owns temporary grants and administrator rate state. This
 * function does no I/O, U5 arbitration, allocation, or blocking. */
companion_s3_remote_entry_result_t
companion_s3_remote_entry_normalize(const companion_s3_remote_entry_request_t *request);

#endif
