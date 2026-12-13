#ifndef COMPANION_S3_AGENT_STATE_H
#define COMPANION_S3_AGENT_STATE_H

#include <stdbool.h>

#include "companion_contracts.h"

typedef enum {
    COMPANION_S3_CONNECTIVITY_UNKNOWN = 0,
    COMPANION_S3_CONNECTIVITY_OFFLINE,
    COMPANION_S3_CONNECTIVITY_DEGRADED,
    COMPANION_S3_CONNECTIVITY_ONLINE
} companion_s3_connectivity_t;

typedef enum {
    COMPANION_S3_AGENT_INVALID = 0,
    COMPANION_S3_AGENT_LOCAL,
    COMPANION_S3_AGENT_REMOTE
} companion_s3_agent_execution_t;

typedef enum {
    COMPANION_S3_AGENT_OK = 0,
    COMPANION_S3_AGENT_INVALID_INPUT,
    COMPANION_S3_AGENT_OFFLINE_FALLBACK,
    COMPANION_S3_AGENT_AUTH_REQUIRED,
    COMPANION_S3_AGENT_PRIVACY_REQUIRED
} companion_s3_agent_reason_t;

typedef struct {
    companion_s3_connectivity_t connectivity;
} companion_s3_agent_state_t;

typedef struct {
    companion_intent_t intent;
    bool requires_remote;
    bool requires_capture;
    bool authenticated;
    bool capture_allowed;
} companion_s3_agent_request_t;

typedef struct {
    bool accepted;
    companion_s3_agent_execution_t execution;
    companion_s3_agent_reason_t reason;
    companion_intent_t intent;
} companion_s3_agent_result_t;

companion_s3_agent_result_t companion_s3_agent_admit(const companion_s3_agent_state_t *state,
                                                     const companion_s3_agent_request_t *request);

#endif
