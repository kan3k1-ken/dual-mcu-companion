#ifndef COMPANION_S3_LAN_HTTP_RUNTIME_H
#define COMPANION_S3_LAN_HTTP_RUNTIME_H

#include "agent_state.h"
#include "privacy_memory.h"
#include "remote_entry_policy.h"
#include "resource_scheduler.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_LAN_HTTP_SCHEMA_VERSION (1U)
#define COMPANION_S3_LAN_HTTP_BODY_CAPACITY (384U)
#define COMPANION_S3_LAN_HTTP_MAX_JSON_DEPTH (2U)
#define COMPANION_S3_LAN_HTTP_TEXT_CAPACITY (256U)

typedef enum {
    COMPANION_S3_LAN_HTTP_OK = 0,
    COMPANION_S3_LAN_HTTP_INVALID_REQUEST,
    COMPANION_S3_LAN_HTTP_AUTH_REQUIRED,
    COMPANION_S3_LAN_HTTP_PRIVACY_DISABLED,
    COMPANION_S3_LAN_HTTP_RATE_LIMITED,
    COMPANION_S3_LAN_HTTP_OFFLINE,
    COMPANION_S3_LAN_HTTP_RESOURCE_BUSY
} companion_s3_lan_http_reason_t;

typedef struct {
    uint32_t request_id;
    companion_role_t actor_role;
    companion_decision_t decision;
    uint32_t event_timestamp_ms;
} companion_s3_lan_http_audit_t;

typedef struct {
    uint32_t schema_version;
    uint32_t session_id;
    uint32_t request_id;
    companion_role_t role;
    companion_s3_remote_action_t action;
    companion_intent_t intent;
    uint16_t text_bytes;
    char text[COMPANION_S3_LAN_HTTP_TEXT_CAPACITY + 1U];
    uint32_t now_ms;
    uint32_t deadline_ms;
} companion_s3_lan_http_request_t;

typedef struct {
    bool accepted;
    companion_s3_lan_http_reason_t reason;
    companion_s3_lan_http_audit_t audit;
    uint32_t sequence;
    size_t intent_frame_length;
    /* True only when the accepted request owns a scheduler reservation that
     * must be released after downstream completion. */
    bool reservation_required;
} companion_s3_lan_http_result_t;

typedef struct {
    companion_s3_remote_policy_state_t policy;
    companion_s3_agent_state_t agent;
    companion_s3_privacy_context_t privacy;
    companion_s3_scheduler_state_t scheduler;
    uint32_t last_sequence;
    uint32_t active_request_id;
    /* Changes whenever session, connectivity, or privacy admission facts change. */
    uint32_t admission_generation;
} companion_s3_lan_http_runtime_t;

/**
 * Owner: the hardware-independent LAN request parser. Valid input is a bounded byte span for the
 * six-member schema-v1 body; the span is not required to be NUL-terminated. Return/error: true
 * only for a complete, unique, bounded request body; false for malformed, duplicate, trailing,
 * over-depth, embedded-NUL, or over-capacity input. The output is written only on success and
 * contains no session, clock, or deadline facts. The parser is iterative, uses no heap, and
 * accepts at most COMPANION_S3_LAN_HTTP_MAX_JSON_DEPTH object levels. Call context: task or
 * host-test; not an ISR. Blocking/timeout: none.
 */
bool companion_s3_lan_http_parse_body(const uint8_t *body, size_t body_length,
                                      companion_s3_lan_http_request_t *request);

/**
 * Owner: the S3 LAN HTTP adapter. The caller serializes each runtime instance. It begins in a
 * fail-closed unauthenticated, unknown-connectivity, no-privacy state. Admission generation
 * changes only when session, connectivity, or privacy facts change so a target queue can reject
 * work admitted under a revoked fact set. Call context: task or host-test; not an ISR.
 * Blocking/timeout: none.
 */
void companion_s3_lan_http_runtime_init(companion_s3_lan_http_runtime_t *runtime);

/* Software privacy for the direct-connected camera. Caller serializes runtime;
 * only a current
 * administrator may update it. Microphone state is preserved. */
bool companion_s3_lan_http_parse_camera_privacy(const uint8_t *body, size_t length, bool *enabled);
bool companion_s3_lan_http_runtime_set_camera_privacy(companion_s3_lan_http_runtime_t *runtime,
                                                      uint32_t session_id, uint32_t now_ms,
                                                      bool enabled);

/**
 * Owner: the authenticated LAN session adapter. Valid input: a non-unknown declared role and a
 * nonzero server-owned session ID. Replaces a different session; refreshing the same authenticated
 * identity preserves one-shot photo consumption and channel rate-limit history while applying the
 * current grant metadata.
 * Return/error: false for invalid input. This function neither authenticates credentials nor
 * performs network I/O. Call context: task or host-test; not an ISR. Blocking/timeout: none.
 */
bool companion_s3_lan_http_runtime_set_session(companion_s3_lan_http_runtime_t *runtime,
                                               companion_role_t role, uint32_t session_id,
                                               uint32_t started_ms, bool temporary_photo_granted);

/**
 * Owner: the network-status adapter. Valid input: one declared connectivity state. Return/error:
 * false for invalid input. Call context: task or host-test; not an ISR. Blocking/timeout: none.
 */
bool companion_s3_lan_http_runtime_set_connectivity(companion_s3_lan_http_runtime_t *runtime,
                                                    companion_s3_connectivity_t connectivity);

/**
 * Owner: the physical-privacy adapter. Valid input: a non-NULL camera/microphone state and its
 * logical scopes. Return/error: false for an invalid state; unknown remains fail-closed. Call
 * context: task or host-test; not an ISR. Blocking/timeout: none.
 */
bool companion_s3_lan_http_runtime_set_privacy(companion_s3_lan_http_runtime_t *runtime,
                                               const companion_s3_privacy_context_t *privacy);

/**
 * Owner: the S3 LAN HTTP adapter. Valid input: a schema-v1 typed LAN PWA request, a current
 * server-owned session, and caller-owned output storage of at least
 * COMPANION_UART_INTENT_FRAME_SIZE bytes. Return/error: an accepted result contains one encoded
 * high-level UART intent frame; rejected input leaves runtime and output storage unchanged. The
 * result's audit actor_role is UNKNOWN until the request role matches a currently authenticated
 * server-owned session; rejected input never supplies an untrusted role as actor attribution.
 * Audit fields describe admission only, never a U5 safety decision. The accepted result marks
 * whether the request owns a photo/speech reservation; that reservation remains active until the
 * matching request ID is released. No HTTP, UART, GPIO, allocation,
 * blocking, or U5-side safety arbitration occurs. Call context: task or host-test; not an ISR.
 * Blocking/timeout: none.
 */
companion_s3_lan_http_result_t
companion_s3_lan_http_runtime_process(companion_s3_lan_http_runtime_t *runtime,
                                      const companion_s3_lan_http_request_t *request,
                                      uint8_t *intent_frame, size_t intent_frame_capacity);

/**
 * Owner: the downstream S3 service adapter. Valid input: the request ID that owns the current
 * high-load reservation. Return/error: false when no matching reservation exists; successful
 * release returns the scheduler to standby. Call context: task or host-test; not an ISR.
 * Blocking/timeout: none.
 */
bool companion_s3_lan_http_runtime_release(companion_s3_lan_http_runtime_t *runtime,
                                           uint32_t request_id);

/* Stable LAN API reason token; invalid enum values map to INVALID_REQUEST. */
const char *companion_s3_lan_http_reason_name(companion_s3_lan_http_reason_t reason);

/* Stable HTTP status token for the LAN result; invalid reasons map to 400 Bad Request. */
const char *companion_s3_lan_http_status_name(companion_s3_lan_http_reason_t reason);

#endif
