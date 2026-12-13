#ifndef COMPANION_U5_LOCAL_INFO_AI_H
#define COMPANION_U5_LOCAL_INFO_AI_H

#include <stdbool.h>
#include <stdint.h>

#include "companion_contracts.h"

#define COMPANION_U5_LOCAL_MAX_TEXT_BYTES (256U)

typedef enum {
    COMPANION_U5_LOCAL_INFO_STATUS = 0,
    COMPANION_U5_LOCAL_INFO_ENVIRONMENT,
    COMPANION_U5_LOCAL_INFO_PROFILE,
    COMPANION_U5_LOCAL_INFO_COMMAND,
    COMPANION_U5_LOCAL_INFO_COUNT
} companion_u5_local_info_kind_t;

typedef enum {
    COMPANION_U5_LOCAL_REPLY_STATUS = 0,
    COMPANION_U5_LOCAL_REPLY_ENVIRONMENT,
    COMPANION_U5_LOCAL_REPLY_PROFILE,
    COMPANION_U5_LOCAL_REPLY_COMMAND,
    COMPANION_U5_LOCAL_REPLY_COUNT
} companion_u5_local_reply_t;

typedef enum {
    COMPANION_U5_LOCAL_REASON_OK = 0,
    COMPANION_U5_LOCAL_REASON_INVALID_INPUT,
    COMPANION_U5_LOCAL_REASON_AUTH_REQUIRED,
    COMPANION_U5_LOCAL_REASON_DATA_UNAVAILABLE,
    COMPANION_U5_LOCAL_REASON_INPUT_TOO_LARGE
} companion_u5_local_reason_t;

typedef struct {
    companion_u5_local_info_kind_t kind;
    companion_role_t role;
    bool authenticated;
    bool profile_available;
    bool environment_available;
    uint32_t text_bytes;
} companion_u5_local_info_request_t;

typedef struct {
    bool accepted;
    companion_u5_local_reason_t reason;
    companion_u5_local_reply_t reply;
    companion_intent_t intent;
} companion_u5_local_info_result_t;

/**
 * Owner: U5 local-information task. This deterministic, bounded adapter owns no
 * mutable state and performs no I/O, allocation, network access, or direct
 * hardware action.
 * Valid input: request is non-NULL; kind is STATUS through COMMAND; role is
 * UNKNOWN through ADMINISTRATOR; and text_bytes is in the inclusive range zero
 * through COMPANION_U5_LOCAL_MAX_TEXT_BYTES. ENVIRONMENT requires
 * environment_available. PROFILE requires profile_available, authenticated,
 * and a MEMBER or ADMINISTRATOR role. NULL, out-of-range kind or role, and a
 * text length above the maximum are rejected.
 * Return/error: accepted is true only when reason is OK, reply identifies the
 * accepted kind, and intent is STATUS_REQUEST. Rejected results identify the
 * rejection reason, use STATUS as a safe reply, and use STOP as the intent.
 * Rejection reasons distinguish invalid input, oversized input, missing
 * authentication, and unavailable requested data.
 * Call context: U5 local-information task or host test only; not an ISR.
 * Blocking/timeout: none.
 */
companion_u5_local_info_result_t
companion_u5_local_info_answer(const companion_u5_local_info_request_t *request);

#endif
