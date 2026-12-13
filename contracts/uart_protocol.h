#ifndef COMPANION_UART_PROTOCOL_H
#define COMPANION_UART_PROTOCOL_H

#include "companion_contracts.h"

#include <stddef.h>
#include <stdint.h>

#define COMPANION_UART_SYNC_0 (0xC3U)
#define COMPANION_UART_SYNC_1 (0x3CU)
#define COMPANION_UART_INTENT_PAYLOAD_SIZE (1U)
#define COMPANION_UART_INTENT_FRAME_SIZE (23U)
#define COMPANION_UART_MOVEMENT_PAYLOAD_SIZE (5U)
#define COMPANION_UART_MOVEMENT_FRAME_SIZE (27U)
#define COMPANION_UART_HEARTBEAT_FRAME_SIZE (14U)
#define COMPANION_UART_DECISION_FRAME_SIZE (20U)
#define COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE (30U)
#define COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE (20U)
#define COMPANION_UART_ASSISTANT_AFFECT_MAX_TTL_MS (5000U)
#define COMPANION_UART_AFFECT_CONTEXT_MAX_TTL_MS (60000U)
#define COMPANION_UART_AFFECT_CONTEXT_VALID (0x01U)
#define COMPANION_UART_AFFECT_CONTEXT_FRESH (0x02U)
#define COMPANION_UART_U5_TELEMETRY_PAYLOAD_SIZE (17U)
#define COMPANION_UART_U5_TELEMETRY_FRAME_SIZE (31U)
#define COMPANION_UART_OWNER_PROVISION_NAME_BYTES (32U)
#define COMPANION_UART_OWNER_PROVISION_PAYLOAD_SIZE (65U)
#define COMPANION_UART_OWNER_PROVISION_FRAME_SIZE (79U)
#define COMPANION_UART_OWNER_RESULT_PAYLOAD_SIZE (2U)
#define COMPANION_UART_OWNER_RESULT_FRAME_SIZE (16U)
#define COMPANION_UART_PIN_DIGITS (4U)
#define COMPANION_UART_PIN_CHALLENGE_BYTES (16U)
#define COMPANION_UART_PIN_VERIFY_FRAME_SIZE (34U)
#define COMPANION_UART_PIN_RESULT_FRAME_SIZE (63U)
#define COMPANION_UART_U5_TELEMETRY_ENVIRONMENT_VALID (0x0001U)
#define COMPANION_UART_U5_TELEMETRY_TOF_VALID (0x0002U)
#define COMPANION_UART_U5_TELEMETRY_IMU_VALID (0x0004U)
#define COMPANION_UART_U5_TELEMETRY_IMU_STABLE (0x0008U)
#define COMPANION_UART_U5_TELEMETRY_POWER_VALID (0x0010U)
#define COMPANION_UART_U5_TELEMETRY_SAFETY_VALID (0x0020U)
#define COMPANION_UART_U5_TELEMETRY_ESP12F_OBSERVED (0x0040U)
#define COMPANION_UART_U5_TELEMETRY_KNOWN_FLAGS (0x007fU)

typedef enum {
    COMPANION_UART_FRAME_HEARTBEAT = 1,
    COMPANION_UART_FRAME_INTENT = 2,
    COMPANION_UART_FRAME_DECISION = 3,
    COMPANION_UART_FRAME_AFFECT_CONTEXT = 4,
    COMPANION_UART_FRAME_MOVEMENT = 5,
    COMPANION_UART_FRAME_U5_TELEMETRY = 7,
    COMPANION_UART_FRAME_ASSISTANT_AFFECT = 8,
    COMPANION_UART_FRAME_OWNER_PROVISION = 9,
    COMPANION_UART_FRAME_OWNER_RESULT = 10,
    COMPANION_UART_FRAME_PIN_VERIFY = 11,
    COMPANION_UART_FRAME_PIN_RESULT = 12
} companion_uart_frame_type_t;

typedef enum {
    COMPANION_UART_MOVEMENT_STOP = 0,
    COMPANION_UART_MOVEMENT_FORWARD,
    COMPANION_UART_MOVEMENT_BACKWARD,
    COMPANION_UART_MOVEMENT_TURN_LEFT,
    COMPANION_UART_MOVEMENT_TURN_RIGHT,
    COMPANION_UART_MOVEMENT_COUNT
} companion_uart_movement_direction_t;

typedef struct {
    uint32_t sequence;
    uint32_t deadline_ms;
    uint32_t request_id;
    companion_uart_movement_direction_t direction;
    uint16_t phase_period_ms;
    uint8_t step_height_deg;
    uint8_t stride_deg;
} companion_uart_movement_frame_t;

typedef enum {
    COMPANION_UART_RELATIONSHIP_NEW = 0,
    COMPANION_UART_RELATIONSHIP_KNOWN,
    COMPANION_UART_RELATIONSHIP_TRUSTED,
    COMPANION_UART_RELATIONSHIP_COUNT
} companion_uart_relationship_band_t;

typedef enum {
    COMPANION_UART_ASSISTANT_STATE_IDLE = 0,
    COMPANION_UART_ASSISTANT_STATE_LISTENING,
    COMPANION_UART_ASSISTANT_STATE_THINKING,
    COMPANION_UART_ASSISTANT_STATE_SPEAKING,
    COMPANION_UART_ASSISTANT_STATE_EMOTION,
    COMPANION_UART_ASSISTANT_STATE_COUNT
} companion_uart_assistant_state_t;

typedef enum {
    COMPANION_UART_ASSISTANT_EMOTION_NONE = 0,
    COMPANION_UART_ASSISTANT_EMOTION_NEUTRAL,
    COMPANION_UART_ASSISTANT_EMOTION_HAPPY,
    COMPANION_UART_ASSISTANT_EMOTION_LAUGHING,
    COMPANION_UART_ASSISTANT_EMOTION_FUNNY,
    COMPANION_UART_ASSISTANT_EMOTION_SAD,
    COMPANION_UART_ASSISTANT_EMOTION_ANGRY,
    COMPANION_UART_ASSISTANT_EMOTION_CRYING,
    COMPANION_UART_ASSISTANT_EMOTION_LOVING,
    COMPANION_UART_ASSISTANT_EMOTION_EMBARRASSED,
    COMPANION_UART_ASSISTANT_EMOTION_SURPRISED,
    COMPANION_UART_ASSISTANT_EMOTION_SHOCKED,
    COMPANION_UART_ASSISTANT_EMOTION_THINKING,
    COMPANION_UART_ASSISTANT_EMOTION_WINKING,
    COMPANION_UART_ASSISTANT_EMOTION_COOL,
    COMPANION_UART_ASSISTANT_EMOTION_RELAXED,
    COMPANION_UART_ASSISTANT_EMOTION_DELICIOUS,
    COMPANION_UART_ASSISTANT_EMOTION_KISSY,
    COMPANION_UART_ASSISTANT_EMOTION_CONFIDENT,
    COMPANION_UART_ASSISTANT_EMOTION_SLEEPY,
    COMPANION_UART_ASSISTANT_EMOTION_SILLY,
    COMPANION_UART_ASSISTANT_EMOTION_CONFUSED,
    COMPANION_UART_ASSISTANT_EMOTION_COUNT
} companion_uart_assistant_emotion_t;

typedef enum {
    COMPANION_UART_OK = 0,
    COMPANION_UART_INVALID_ARGUMENT,
    COMPANION_UART_INVALID_SYNC,
    COMPANION_UART_INVALID_VERSION,
    COMPANION_UART_INVALID_TYPE,
    COMPANION_UART_INVALID_LENGTH,
    COMPANION_UART_INVALID_INTENT,
    COMPANION_UART_INVALID_CRC
} companion_uart_status_t;

typedef struct {
    companion_uart_frame_type_t type;
    uint32_t sequence;
    uint32_t deadline_ms;
    uint32_t request_id;
    companion_intent_t intent;
} companion_uart_frame_t;

typedef struct {
    uint32_t sequence;
    uint32_t request_id;
    bool accepted;
    companion_reason_t reason;
} companion_uart_decision_frame_t;

/* A U5-owned, identity-free context projection for S3 dialogue/UI styling.
 * It does not carry a profile key, display name, role, raw biometric result,
 * intent, permission, or actuator authority. */
typedef struct {
    uint32_t sequence;
    uint32_t observed_at_ms;
    uint32_t ttl_ms;
    int16_t valence;
    uint16_t arousal;
    uint16_t confidence;
    companion_uart_relationship_band_t relationship_band;
    uint8_t flags;
} companion_uart_affect_context_frame_t;

/* Identity-free sensor and health projection. The sender's clock is omitted;
 * the receiver timestamps arrival on its own monotonic clock. */
typedef struct {
    uint32_t sequence;
    uint16_t valid_flags;
    int16_t temperature_centi_c;
    uint16_t humidity_centipercent;
    uint16_t tof_distance_mm;
    int16_t pitch_deg100;
    int16_t roll_deg100;
    uint16_t battery_per_mille;
    uint8_t safety_state;
    bool external_power_present;
    bool esp12f_online;
} companion_uart_u5_telemetry_frame_t;

typedef struct {
    uint32_t sequence;
    uint8_t identity_key[32];
    uint8_t display_name[COMPANION_UART_OWNER_PROVISION_NAME_BYTES];
    uint8_t display_name_length;
} companion_uart_owner_provision_frame_t;

typedef enum {
    COMPANION_UART_OWNER_RESULT_ACCEPTED = 0,
    COMPANION_UART_OWNER_RESULT_REJECTED = 1
} companion_uart_owner_result_state_t;

typedef enum {
    COMPANION_UART_OWNER_REASON_OK = 0,
    COMPANION_UART_OWNER_REASON_ADMINISTRATOR_EXISTS = 1,
    COMPANION_UART_OWNER_REASON_INVALID = 2,
    COMPANION_UART_OWNER_REASON_CAPACITY = 3,
    COMPANION_UART_OWNER_REASON_PERSISTENCE = 4,
    COMPANION_UART_OWNER_REASON_CONFLICT = 5
} companion_uart_owner_result_reason_t;

typedef struct {
    uint32_t sequence;
    companion_uart_owner_result_state_t state;
    companion_uart_owner_result_reason_t reason;
} companion_uart_owner_result_frame_t;

typedef enum {
    COMPANION_UART_PIN_ACCEPTED = 0,
    COMPANION_UART_PIN_DENIED,
    COMPANION_UART_PIN_LOCKED,
    COMPANION_UART_PIN_UNAVAILABLE,
    COMPANION_UART_PIN_OWNER_REQUIRED,
    COMPANION_UART_PIN_STATUS_COUNT
} companion_uart_pin_status_t;

/* Trusted internal UART only. PIN bytes are transient and must never be logged
 * or persisted. The U5 owns challenge generation and the local profile check. */
typedef struct {
    uint32_t sequence;
    uint8_t challenge[COMPANION_UART_PIN_CHALLENGE_BYTES];
    char pin[COMPANION_UART_PIN_DIGITS];
} companion_uart_pin_verify_frame_t;

typedef struct {
    uint32_t sequence;
    uint8_t challenge[COMPANION_UART_PIN_CHALLENGE_BYTES];
    uint8_t identity_key[32];
    companion_uart_pin_status_t status;
} companion_uart_pin_result_frame_t;

size_t companion_uart_encode_pin_verify(const companion_uart_pin_verify_frame_t *request,
                                        uint8_t *bytes, size_t capacity);
companion_uart_status_t
companion_uart_decode_pin_verify(const uint8_t *bytes, size_t length,
                                 companion_uart_pin_verify_frame_t *request);
size_t companion_uart_encode_pin_result(const companion_uart_pin_result_frame_t *result,
                                        uint8_t *bytes, size_t capacity);
companion_uart_status_t companion_uart_decode_pin_result(const uint8_t *bytes, size_t length,
                                                         companion_uart_pin_result_frame_t *result);

/**
 * Owner: transport boundary; this function writes one fixed-size frame to a caller-owned buffer.
 * Valid input: an intent frame with a declared high-level intent and a buffer of at least
 * COMPANION_UART_INTENT_FRAME_SIZE bytes. Return/error: frame size on success, zero on rejection.
 * The function does not authorize the intent or change replay state. Call context: task or
 * host-test; not an ISR. Blocking/timeout: none.
 */
size_t companion_uart_encode_intent(const companion_uart_frame_t *frame, uint8_t *bytes,
                                    size_t bytes_capacity);

/**
 * Owner: transport boundary; serializes a versioned movement command with
 * bounded gait parameters. The frame is not an authorization and must still
 * pass the U5 safety boundary. Call context: task or host-test; not an ISR.
 */
size_t companion_uart_encode_movement(const companion_uart_movement_frame_t *movement,
                                      uint8_t *bytes, size_t bytes_capacity);

/**
 * Owner: transport boundary; this function writes one no-payload liveness frame. Valid input: a
 * buffer of at least COMPANION_UART_HEARTBEAT_FRAME_SIZE bytes. Return/error: frame size on
 * success, zero on rejection. A heartbeat is not an authorization and does not mutate safety
 * state; the receiving U5 task applies its own timeout policy. Call context: task or host-test;
 * not an ISR. Blocking/timeout: none.
 */
size_t companion_uart_encode_heartbeat(uint32_t sequence, uint8_t *bytes, size_t bytes_capacity);

/**
 * Owner: U5 safety boundary; this function serializes one accepted/rejected high-level decision
 * after U5 arbitration. Valid input: a declared companion reason and a buffer of at least
 * COMPANION_UART_DECISION_FRAME_SIZE bytes. Return/error: frame size on success, zero on
 * rejection. It reports a decision but cannot itself authorize an action. Call context: task or
 * host-test; not an ISR. Blocking/timeout: none.
 */
size_t companion_uart_encode_decision(const companion_uart_decision_frame_t *decision,
                                      uint8_t *bytes, size_t bytes_capacity);

/* Owner: U5 AI runtime. Serializes a fixed, identity-free affect context
 * projection. The caller retains all authorization and physical-control
 * responsibility; S3 may use the result only for dialogue/UI style. */
size_t companion_uart_encode_affect_context(const companion_uart_affect_context_frame_t *context,
                                            uint8_t *bytes, size_t bytes_capacity);

/**
 * Owner: transport boundary; this function decodes one fixed-size heartbeat frame. Valid input:
 * a complete heartbeat frame and output sequence pointer. Return/error: a stable framing status;
 * a valid heartbeat proves only transport liveness, never command authority. Call context: task
 * or host-test; not an ISR. Blocking/timeout: none.
 */
companion_uart_status_t companion_uart_decode_heartbeat(const uint8_t *bytes, size_t bytes_length,
                                                        uint32_t *sequence);

/**
 * Owner: transport boundary; this function decodes exactly one fixed-size intent frame.
 * Valid input: a complete buffer and a non-NULL output frame. Return/error: a stable framing
 * status; an accepted frame is not yet authorized and must be passed to the U5 contract layer.
 * Call context: task or host-test; not an ISR. Blocking/timeout: none.
 */
companion_uart_status_t companion_uart_decode_intent(const uint8_t *bytes, size_t bytes_length,
                                                     companion_uart_frame_t *frame);

/** Owner: transport boundary; decodes one complete movement command frame. */
companion_uart_status_t companion_uart_decode_movement(const uint8_t *bytes, size_t bytes_length,
                                                       companion_uart_movement_frame_t *movement);

/**
 * Owner: S3 transport boundary; this function decodes exactly one fixed-size U5 decision frame.
 * Valid input: a complete buffer and a non-NULL output frame. Return/error: a stable framing
 * status; the decoded decision reports U5's result and cannot itself command an actuator. Call
 * context: task or host-test; not an ISR. Blocking/timeout: none.
 */
companion_uart_status_t companion_uart_decode_decision(const uint8_t *bytes, size_t bytes_length,
                                                       companion_uart_decision_frame_t *decision);

/* Owner: S3 AI runtime. Decodes exactly one U5 affect-context frame. A valid
 * frame is advisory dialogue/UI metadata only and cannot authenticate a user,
 * grant a role, or authorize a physical action. */
companion_uart_status_t
companion_uart_decode_affect_context(const uint8_t *bytes, size_t bytes_length,
                                     companion_uart_affect_context_frame_t *context);

/* A transient assistant display state. It carries no member identity, profile
 * affect, transcript, or action authority. The receiver starts the TTL on
 * arrival so clocks on the two boards do not need to be synchronized. */
typedef struct {
    uint32_t sequence;
    uint32_t ttl_ms;
    companion_uart_assistant_state_t state;
    companion_uart_assistant_emotion_t emotion;
} companion_uart_assistant_affect_frame_t;

size_t companion_uart_encode_assistant_affect(const companion_uart_assistant_affect_frame_t *affect,
                                              uint8_t *bytes, size_t bytes_capacity);
companion_uart_status_t
companion_uart_decode_assistant_affect(const uint8_t *bytes, size_t bytes_length,
                                       companion_uart_assistant_affect_frame_t *affect);

/* U5 telemetry is informational only and grants no intent or actuator
 * authority. */
size_t companion_uart_encode_u5_telemetry(const companion_uart_u5_telemetry_frame_t *telemetry,
                                          uint8_t *bytes, size_t bytes_capacity);
companion_uart_status_t
companion_uart_decode_u5_telemetry(const uint8_t *bytes, size_t bytes_length,
                                   companion_uart_u5_telemetry_frame_t *telemetry);

/* One bounded first-owner request. PINs, pairing proofs, roles and authority
 * claims are deliberately absent; the U5 always creates the administrator. */
size_t companion_uart_encode_owner_provision(const companion_uart_owner_provision_frame_t *request,
                                             uint8_t *bytes, size_t bytes_capacity);
companion_uart_status_t
companion_uart_decode_owner_provision(const uint8_t *bytes, size_t bytes_length,
                                      companion_uart_owner_provision_frame_t *request);
size_t companion_uart_encode_owner_result(const companion_uart_owner_result_frame_t *result,
                                          uint8_t *bytes, size_t bytes_capacity);
companion_uart_status_t
companion_uart_decode_owner_result(const uint8_t *bytes, size_t bytes_length,
                                   companion_uart_owner_result_frame_t *result);

#endif
