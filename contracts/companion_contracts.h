#ifndef COMPANION_CONTRACTS_H
#define COMPANION_CONTRACTS_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_PROTOCOL_VERSION (1U)
#define COMPANION_TEMPORARY_AUTHORIZATION_MS (1800000U)
#define COMPANION_ADMINISTRATOR_PHOTO_INTERVAL_MS (300000U)
/* Timestamp and sequence comparisons are valid only within this wrap-safe interval. */
#define COMPANION_MAX_MONOTONIC_INTERVAL_MS (0x7FFFFFFFU)

typedef enum {
    COMPANION_INTENT_STOP = 0,
    COMPANION_INTENT_DANCE,
    COMPANION_INTENT_LOOK_AT,
    COMPANION_INTENT_MOVE_LINEAR,
    COMPANION_INTENT_TURN,
    COMPANION_INTENT_POSE,
    COMPANION_INTENT_SPEAK,
    COMPANION_INTENT_PHOTO_REQUEST,
    COMPANION_INTENT_STATUS_REQUEST,
    COMPANION_INTENT_HOME_REQUEST,
    COMPANION_INTENT_COUNT
} companion_intent_t;

typedef enum {
    COMPANION_PAYLOAD_NONE = 0,
    COMPANION_PAYLOAD_RAW_GPIO,
    COMPANION_PAYLOAD_RAW_PWM,
    COMPANION_PAYLOAD_JOINT_ANGLE,
    COMPANION_PAYLOAD_MOTOR_DUTY,
    COMPANION_PAYLOAD_SAFETY_DISABLE,
    COMPANION_PAYLOAD_COUNT
} companion_payload_kind_t;

typedef enum {
    COMPANION_ROLE_UNKNOWN = 0,
    COMPANION_ROLE_TEMPORARY,
    COMPANION_ROLE_MEMBER,
    COMPANION_ROLE_ADMINISTRATOR
} companion_role_t;

typedef enum {
    COMPANION_RESOURCE_GENERIC_CONVERSATION = 0,
    COMPANION_RESOURCE_CURRENT_PHOTO,
    COMPANION_RESOURCE_PERSONALIZATION,
    COMPANION_RESOURCE_CAMERA,
    COMPANION_RESOURCE_MICROPHONE
} companion_resource_t;

typedef enum { COMPANION_DECISION_ACCEPTED = 0, COMPANION_DECISION_REJECTED } companion_decision_t;

typedef enum {
    COMPANION_REASON_OK = 0,
    COMPANION_REASON_HOME_NOT_CONFIGURED,
    COMPANION_REASON_MOBILITY_NOT_INSTALLED,
    COMPANION_REASON_PRIVACY_DISABLED,
    COMPANION_REASON_AUTH_REQUIRED,
    COMPANION_REASON_SAFETY_REJECTED
} companion_reason_t;

typedef struct {
    companion_payload_kind_t kind;
} companion_payload_t;

typedef struct {
    uint32_t version;
    uint32_t sequence;
    uint32_t deadline_ms;
    uint32_t request_id;
    companion_intent_t intent;
    companion_payload_t payload;
    uint32_t crc;
} companion_request_t;

typedef struct {
    uint32_t now_ms;
    uint32_t last_sequence;
    bool mobility_installed;
    bool home_configured;
} companion_validation_context_t;

typedef struct {
    companion_role_t role;
    companion_resource_t resource;
    uint32_t request_id;
} companion_permission_request_t;

typedef struct {
    uint32_t now_ms;
    bool physical_privacy_enabled;
    bool temporary_authorization_granted;
    uint32_t temporary_granted_at_ms;
    bool temporary_photo_already_used;
    bool member_personalization_granted;
    uint32_t administrator_last_photo_at_ms;
    bool administrator_photo_has_been_taken;
} companion_permission_context_t;

typedef struct {
    uint32_t request_id;
    companion_role_t actor_role;
    uint32_t evaluated_at_ms;
} companion_decision_context_t;

typedef struct {
    uint32_t request_id;
    companion_role_t actor_role;
    companion_decision_t decision;
    uint32_t event_timestamp_ms;
} companion_audit_t;

typedef struct {
    bool accepted;
    companion_reason_t reason;
    companion_audit_t audit;
} companion_result_t;

/**
 * Owner: the protocol boundary; callers populate the crc field with this value.
 * Valid input: non-NULL request whose six covered fields are 32-bit protocol values.
 * Serialization: CRC-32/ISO-HDLC over version, sequence, deadline_ms, request_id,
 * intent, and payload.kind, in that order, as four least-significant-byte-first bytes.
 * Return/error: the CRC value, or 0 for NULL. CRC detects link corruption only; it
 * is not peer authentication and does not authorize a sender.
 * Call context: boot, task, callback, or host-test; not an ISR. Blocking/timeout: none.
 */
uint32_t companion_request_crc(const companion_request_t *request);

/**
 * Owner: STM32U5 safety boundary; only it makes the final action decision and owns the
 * mutable replay state. The owner serializes calls from tasks and callbacks.
 * Valid input: non-NULL request and context with a current now_ms and last_sequence;
 * request must use the protocol version, a fresh sequence, unexpired deadline, known
 * high-level intent, empty payload, and matching CRC. Timestamp and sequence distances
 * must be less than COMPANION_MAX_MONOTONIC_INTERVAL_MS; comparisons are wrap-safe. An
 * accepted request advances last_sequence before return; rejected requests leave it unchanged.
 * Return/error: accepted result with COMPANION_REASON_OK, or a rejected result with
 * COMPANION_REASON_SAFETY_REJECTED, COMPANION_REASON_MOBILITY_NOT_INSTALLED, or
 * COMPANION_REASON_HOME_NOT_CONFIGURED. NULL input returns SAFETY_REJECTED.
 * Call context: boot, task, callback, or host-test; not an ISR. Blocking/timeout: none.
 */
companion_result_t companion_validate_request(const companion_request_t *request,
                                              companion_validation_context_t *context);

/**
 * Owner: permission policy layer; it owns and updates the mutable context. The caller that
 * owns the context must serialize calls from tasks and callbacks before calling this function.
 * Valid input: non-NULL request and context containing the current policy state and now_ms.
 * Temporary photo access additionally requires temporary_authorization_granted; its timestamp
 * is valid at zero and is not a sentinel. An accepted current-photo authorization consumes the
 * temporary grant or records the administrator photo timestamp before this function returns.
 * Return/error: accepted result with COMPANION_REASON_OK, or rejected result with
 * COMPANION_REASON_PRIVACY_DISABLED or COMPANION_REASON_AUTH_REQUIRED. NULL input
 * returns AUTH_REQUIRED. Consumption has no rollback: call immediately before committing the
 * photo action; a later photo-action failure leaves the limit consumed to fail closed.
 * Call context: boot, task, callback, or host-test; not an ISR. Blocking/timeout: none;
 * authorization expiry and rate limits are evaluated from the supplied timestamps with
 * wrap-safe distances below COMPANION_MAX_MONOTONIC_INTERVAL_MS.
 */
companion_result_t companion_authorize(const companion_permission_request_t *request,
                                       companion_permission_context_t *context);

#endif
