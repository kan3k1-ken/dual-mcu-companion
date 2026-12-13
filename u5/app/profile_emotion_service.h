#ifndef COMPANION_U5_PROFILE_EMOTION_SERVICE_H
#define COMPANION_U5_PROFILE_EMOTION_SERVICE_H

#include "companion_contracts.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_PROFILE_MAX_PROFILES (8U)
#define COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT (0U)
#define COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE (32U)
#define COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE (32U)
#define COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE (16U)
#define COMPANION_U5_PROFILE_OBSERVATION_MAX_AGE_MS (300000U)
#define COMPANION_U5_PROFILE_FUSION_WINDOW_MS (30000U)
#define COMPANION_U5_PROFILE_MIN_ACCEPTANCE_CONFIDENCE (500U)
#define COMPANION_U5_PROFILE_HIGH_CONFIDENCE (800U)
#define COMPANION_U5_PROFILE_EMOTION_MAX_STEP (250U)
#define COMPANION_U5_PROFILE_EMOTION_DECAY_PER_SECOND (100U)
#define COMPANION_U5_PROFILE_RELATIONSHIP_MAX (1000U)
#define COMPANION_U5_PROFILE_RELATIONSHIP_STEP (25U)
#define COMPANION_U5_PROFILE_INTERACTION_MAX (1000U)

typedef enum {
    COMPANION_U5_PROFILE_SOURCE_VOICE = 0,
    COMPANION_U5_PROFILE_SOURCE_VISION,
    COMPANION_U5_PROFILE_SOURCE_TEXT,
    COMPANION_U5_PROFILE_SOURCE_COUNT
} companion_u5_profile_source_t;

typedef enum {
    COMPANION_U5_PROFILE_STATE_EMPTY = 0,
    COMPANION_U5_PROFILE_STATE_ENABLED,
    COMPANION_U5_PROFILE_STATE_DISABLED
} companion_u5_profile_state_t;

typedef enum {
    COMPANION_U5_PROFILE_BAND_NEW = 0,
    COMPANION_U5_PROFILE_BAND_KNOWN,
    COMPANION_U5_PROFILE_BAND_TRUSTED
} companion_u5_profile_band_t;

typedef enum {
    COMPANION_U5_PROFILE_REASON_OK = 0,
    COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT,
    COMPANION_U5_PROFILE_REASON_INVALID_KEY,
    COMPANION_U5_PROFILE_REASON_INVALID_NAME,
    COMPANION_U5_PROFILE_REASON_DUPLICATE_IDENTITY,
    COMPANION_U5_PROFILE_REASON_CAPACITY_EXHAUSTED,
    COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_EXISTS,
    COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_REQUIRED,
    COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_PROTECTED,
    COMPANION_U5_PROFILE_REASON_LAST_ADMINISTRATOR,
    COMPANION_U5_PROFILE_REASON_ELEVATED_ROLE_FORBIDDEN,
    COMPANION_U5_PROFILE_REASON_ENROLLMENT_NOT_GRANTED,
    COMPANION_U5_PROFILE_REASON_UNAUTHORIZED,
    COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY,
    COMPANION_U5_PROFILE_REASON_PROFILE_DISABLED,
    COMPANION_U5_PROFILE_REASON_INVALID_ROLE,
    COMPANION_U5_PROFILE_REASON_INVALID_SOURCE,
    COMPANION_U5_PROFILE_REASON_OUT_OF_RANGE,
    COMPANION_U5_PROFILE_REASON_LOW_CONFIDENCE,
    COMPANION_U5_PROFILE_REASON_STALE_OBSERVATION,
    COMPANION_U5_PROFILE_REASON_AMBIGUOUS_TIME,
    COMPANION_U5_PROFILE_REASON_DUPLICATE_OBSERVATION,
    COMPANION_U5_PROFILE_REASON_PROFILE_EXPIRED,
    COMPANION_U5_PROFILE_REASON_PROFILE_STATE_UNAVAILABLE,
    COMPANION_U5_PROFILE_REASON_COUNT
} companion_u5_profile_reason_t;

typedef struct {
    uint8_t bytes[COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE];
    uint8_t length;
} companion_u5_profile_key_t;

typedef struct {
    companion_u5_profile_key_t identity;
    uint8_t display_name[COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE];
    uint8_t display_name_length;
    uint32_t preference_flags;
} companion_u5_profile_spec_t;

typedef struct {
    companion_u5_profile_key_t identity;
    companion_u5_profile_source_t source;
    uint16_t confidence;
    int16_t valence;
    uint16_t arousal;
    uint32_t observed_at_ms;
    uint32_t observation_id;
} companion_u5_profile_observation_t;

typedef struct {
    bool present;
    uint32_t observed_at_ms;
    uint32_t observation_id;
    uint16_t confidence;
    int16_t valence;
    uint16_t arousal;
} companion_u5_profile_observation_snapshot_t;

typedef struct {
    bool occupied;
    uint8_t identity_key[COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE];
    uint8_t display_name[COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE];
    uint8_t display_name_length;
    companion_role_t role;
    bool enabled;
    uint32_t authorization_epoch;
    uint32_t preference_flags;
    uint16_t familiarity;
    uint16_t trust;
    uint16_t interaction_count;
    int16_t emotion_valence;
    uint16_t emotion_arousal;
    uint16_t emotion_confidence;
    uint32_t emotion_updated_at_ms;
    bool has_emotion;
    companion_u5_profile_observation_snapshot_t observations[COMPANION_U5_PROFILE_SOURCE_COUNT];
    bool voice_evidence_used;
    bool vision_evidence_used;
    bool text_evidence_used;
} companion_u5_profile_record_t;

typedef struct {
    companion_u5_profile_record_t profiles[COMPANION_U5_PROFILE_MAX_PROFILES];
    uint32_t slot_epochs[COMPANION_U5_PROFILE_MAX_PROFILES];
    uint32_t replay_ids[COMPANION_U5_PROFILE_MAX_PROFILES]
                       [COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE];
    uint8_t replay_counts[COMPANION_U5_PROFILE_MAX_PROFILES];
    uint8_t replay_next[COMPANION_U5_PROFILE_MAX_PROFILES];
    uint8_t replay_identity_keys[COMPANION_U5_PROFILE_MAX_PROFILES]
                                [COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE];
    bool replay_identity_present[COMPANION_U5_PROFILE_MAX_PROFILES];
    bool profile_state_available;
} companion_u5_profile_emotion_service_t;

typedef struct {
    bool accepted;
    bool side_effect_performed;
    uint8_t slot;
    companion_role_t role;
    companion_u5_profile_state_t state;
    companion_u5_profile_reason_t reason;
    uint32_t authorization_epoch;
    uint32_t evaluated_at_ms;
} companion_u5_profile_emotion_result_t;

typedef struct {
    bool valid;
    companion_role_t role;
    companion_u5_profile_state_t state;
    bool enabled;
    uint32_t authorization_epoch;
    uint8_t display_name[COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE];
    uint8_t display_name_length;
    uint32_t preference_flags;
    int16_t valence;
    uint16_t arousal;
    uint16_t emotion_confidence;
    bool emotion_fresh;
    uint16_t familiarity;
    uint16_t trust;
    uint16_t interaction_count;
    companion_u5_profile_band_t familiarity_band;
    companion_u5_profile_band_t trust_band;
    bool voice_evidence_used;
    bool vision_evidence_used;
    bool text_evidence_used;
    companion_u5_profile_reason_t reason;
    bool physical_intent_available;
} companion_u5_profile_projection_t;

/**
 * Owner: the U5 profile/emotion task. Initializes caller-owned fixed storage.
 * The service performs no allocation, I/O, blocking, peripheral access, or
 * biometric processing. Call context: boot, task, or host-test; not an ISR.
 */
void companion_u5_profile_emotion_init(companion_u5_profile_emotion_service_t *service);

/**
 * Authenticated setup path for the protected owner account. Only one
 * administrator can be provisioned and the call is rejected after that.
 */
companion_u5_profile_emotion_result_t companion_u5_profile_emotion_provision_administrator(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_spec_t *spec,
    uint32_t now_ms);

/**
 * Administrator-owned member/temporary creation path. The actor must be an
 * enabled administrator; this path can never create an administrator.
 */
companion_u5_profile_emotion_result_t companion_u5_profile_emotion_create(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_key_t *actor,
    const companion_u5_profile_spec_t *spec, companion_role_t role, uint32_t now_ms);

/**
 * Device-side enrollment path. It accepts only member/temporary roles and an
 * explicit local grant; it has no administrator capability.
 */
companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_enroll(companion_u5_profile_emotion_service_t *service,
                                    const companion_u5_profile_spec_t *spec, companion_role_t role,
                                    bool local_enrollment_granted, uint32_t now_ms);

/** Update bounded display/preference fields through an administrator actor. */
companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_update(companion_u5_profile_emotion_service_t *service,
                                    const companion_u5_profile_key_t *actor,
                                    const companion_u5_profile_key_t *target,
                                    const companion_u5_profile_spec_t *spec, uint32_t now_ms);

/** Grant or revoke administrator capability for an existing profile. */
companion_u5_profile_emotion_result_t companion_u5_profile_emotion_set_role(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_key_t *actor,
    const companion_u5_profile_key_t *target, companion_role_t role, uint32_t now_ms);

/** Enable or immediately revoke a profile through an administrator actor. */
companion_u5_profile_emotion_result_t companion_u5_profile_emotion_set_enabled(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_key_t *actor,
    const companion_u5_profile_key_t *target, bool enabled, uint32_t now_ms);

/** Delete a non-administrator profile and retain its slot replay tombstone. */
companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_delete(companion_u5_profile_emotion_service_t *service,
                                    const companion_u5_profile_key_t *actor,
                                    const companion_u5_profile_key_t *target, uint32_t now_ms);

/** Admit one bounded S3 observation; rejected observations do not mutate the record. */
companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_observe(companion_u5_profile_emotion_service_t *service,
                                     const companion_u5_profile_observation_t *observation,
                                     uint32_t now_ms);

/** Record one completed local interaction with saturating relationship fields. */
companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_complete_interaction(companion_u5_profile_emotion_service_t *service,
                                                  const companion_u5_profile_key_t *target,
                                                  uint32_t now_ms);

/**
 * Build a read-only, display-neutral projection. The output contains no
 * identity key, raw media, biometric payload, or physical intent.
 */
companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_project(const companion_u5_profile_emotion_service_t *service,
                                     const companion_u5_profile_key_t *target, uint32_t now_ms,
                                     companion_u5_profile_projection_t *projection);

#endif
