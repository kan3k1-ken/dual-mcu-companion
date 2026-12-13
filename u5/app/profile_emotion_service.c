#include "profile_emotion_service.h"
#include "profile_name.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

static companion_u5_profile_emotion_result_t result_for(uint8_t slot, companion_role_t role,
                                                        companion_u5_profile_state_t state,
                                                        companion_u5_profile_reason_t reason,
                                                        uint32_t epoch, uint32_t now_ms,
                                                        bool accepted, bool side_effect) {
    return (companion_u5_profile_emotion_result_t){
        .accepted = accepted,
        .side_effect_performed = side_effect,
        .slot = slot,
        .role = role,
        .state = state,
        .reason = reason,
        .authorization_epoch = epoch,
        .evaluated_at_ms = now_ms,
    };
}

static companion_u5_profile_emotion_result_t rejected(companion_u5_profile_reason_t reason,
                                                      uint32_t now_ms) {
    return result_for(UINT8_MAX, COMPANION_ROLE_UNKNOWN, COMPANION_U5_PROFILE_STATE_EMPTY, reason,
                      0U, now_ms, false, false);
}

static companion_u5_profile_emotion_result_t
accepted_for(uint8_t slot, const companion_u5_profile_record_t *profile,
             companion_u5_profile_reason_t reason, uint32_t now_ms, bool side_effect) {
    return result_for(slot, profile->role,
                      profile->enabled ? COMPANION_U5_PROFILE_STATE_ENABLED
                                       : COMPANION_U5_PROFILE_STATE_DISABLED,
                      reason, profile->authorization_epoch, now_ms, true, side_effect);
}

static companion_u5_profile_emotion_result_t
rejected_for(uint8_t slot, const companion_u5_profile_record_t *profile,
             companion_u5_profile_reason_t reason, uint32_t now_ms) {
    return result_for(slot, profile->role,
                      profile->enabled ? COMPANION_U5_PROFILE_STATE_ENABLED
                                       : COMPANION_U5_PROFILE_STATE_DISABLED,
                      reason, profile->authorization_epoch, now_ms, false, false);
}

static bool key_valid(const companion_u5_profile_key_t *key) {
    return (key != NULL) && (key->length == COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
}

static bool key_equal(const companion_u5_profile_key_t *left,
                      const companion_u5_profile_key_t *right) {
    return key_valid(left) && key_valid(right) &&
           (memcmp(left->bytes, right->bytes, COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE) == 0);
}

static bool spec_valid(const companion_u5_profile_spec_t *spec) {
    if ((spec == NULL) || !key_valid(&spec->identity) || (spec->display_name_length == 0U) ||
        (spec->display_name_length > COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE)) {
        return false;
    }
    return companion_profile_name_utf8_valid(spec->display_name, spec->display_name_length);
}

static bool role_is_enrollable(companion_role_t role) {
    return (role == COMPANION_ROLE_TEMPORARY) || (role == COMPANION_ROLE_MEMBER);
}

static bool role_is_known(companion_role_t role) {
    return (role >= COMPANION_ROLE_UNKNOWN) && (role <= COMPANION_ROLE_ADMINISTRATOR);
}

static uint8_t find_slot(const companion_u5_profile_emotion_service_t *service,
                         const companion_u5_profile_key_t *key) {
    uint8_t slot;

    if ((service == NULL) || !key_valid(key)) {
        return UINT8_MAX;
    }
    for (slot = 0U; slot < COMPANION_U5_PROFILE_MAX_PROFILES; ++slot) {
        if (service->profiles[slot].occupied &&
            memcmp(service->profiles[slot].identity_key, key->bytes,
                   COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE) == 0) {
            return slot;
        }
    }
    return UINT8_MAX;
}

static uint8_t find_free_slot(const companion_u5_profile_emotion_service_t *service,
                              bool administrator) {
    uint8_t slot;
    uint8_t first_slot = administrator ? COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT
                                       : (COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT + 1U);

    for (slot = first_slot; slot < COMPANION_U5_PROFILE_MAX_PROFILES; ++slot) {
        if (!service->profiles[slot].occupied) {
            return slot;
        }
    }
    return UINT8_MAX;
}

static uint8_t find_administrator(const companion_u5_profile_emotion_service_t *service) {
    uint8_t slot;

    for (slot = 0U; slot < COMPANION_U5_PROFILE_MAX_PROFILES; ++slot) {
        if (service->profiles[slot].occupied &&
            (service->profiles[slot].role == COMPANION_ROLE_ADMINISTRATOR)) {
            return slot;
        }
    }
    return UINT8_MAX;
}

static uint8_t administrator_count(const companion_u5_profile_emotion_service_t *service) {
    uint8_t slot;
    uint8_t count = 0U;

    for (slot = 0U; slot < COMPANION_U5_PROFILE_MAX_PROFILES; ++slot) {
        if (service->profiles[slot].occupied && service->profiles[slot].enabled &&
            (service->profiles[slot].role == COMPANION_ROLE_ADMINISTRATOR)) {
            ++count;
        }
    }
    return count;
}

static bool actor_is_administrator(const companion_u5_profile_emotion_service_t *service,
                                   const companion_u5_profile_key_t *actor) {
    uint8_t slot = find_slot(service, actor);

    return (slot != UINT8_MAX) && service->profiles[slot].occupied &&
           service->profiles[slot].enabled &&
           (service->profiles[slot].role == COMPANION_ROLE_ADMINISTRATOR);
}

static uint32_t next_epoch(companion_u5_profile_emotion_service_t *service, uint8_t slot) {
    if (service->slot_epochs[slot] == UINT32_MAX) {
        service->slot_epochs[slot] = 1U;
    } else {
        ++service->slot_epochs[slot];
        if (service->slot_epochs[slot] == 0U) {
            service->slot_epochs[slot] = 1U;
        }
    }
    service->profiles[slot].authorization_epoch = service->slot_epochs[slot];
    return service->slot_epochs[slot];
}

static void clear_record(companion_u5_profile_record_t *record) {
    memset(record, 0, sizeof(*record));
    record->role = COMPANION_ROLE_UNKNOWN;
}

static void populate_record(companion_u5_profile_emotion_service_t *service, uint8_t slot,
                            const companion_u5_profile_spec_t *spec, companion_role_t role) {
    companion_u5_profile_record_t *record = &service->profiles[slot];
    bool same_identity = service->replay_identity_present[slot] &&
                         (memcmp(service->replay_identity_keys[slot], spec->identity.bytes,
                                 COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE) == 0);

    if (!same_identity) {
        memset(service->replay_ids[slot], 0, sizeof(service->replay_ids[slot]));
        service->replay_counts[slot] = 0U;
        service->replay_next[slot] = 0U;
    }
    memcpy(service->replay_identity_keys[slot], spec->identity.bytes,
           COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
    service->replay_identity_present[slot] = true;
    service->profile_state_available = true;
    memset(record, 0, sizeof(*record));
    memcpy(record->identity_key, spec->identity.bytes, COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
    memcpy(record->display_name, spec->display_name, spec->display_name_length);
    record->display_name_length = spec->display_name_length;
    record->role = role;
    record->enabled = true;
    record->occupied = true;
    record->authorization_epoch = next_epoch(service, slot);
    record->preference_flags = spec->preference_flags;
}

static companion_u5_profile_emotion_result_t
insert_profile(companion_u5_profile_emotion_service_t *service,
               const companion_u5_profile_spec_t *spec, companion_role_t role, uint32_t now_ms) {
    uint8_t slot;

    if (!spec_valid(spec)) {
        return rejected((spec == NULL) || !key_valid(&spec->identity)
                            ? COMPANION_U5_PROFILE_REASON_INVALID_KEY
                            : COMPANION_U5_PROFILE_REASON_INVALID_NAME,
                        now_ms);
    }
    if (find_slot(service, &spec->identity) != UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_DUPLICATE_IDENTITY, now_ms);
    }
    slot = find_free_slot(service, false);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_CAPACITY_EXHAUSTED, now_ms);
    }
    populate_record(service, slot, spec, role);
    return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                        true);
}

static bool observation_time_valid(const companion_u5_profile_observation_t *observation,
                                   uint32_t now_ms, companion_u5_profile_reason_t *reason) {
    uint32_t elapsed = now_ms - observation->observed_at_ms;

    if (elapsed >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        *reason = COMPANION_U5_PROFILE_REASON_AMBIGUOUS_TIME;
        return false;
    }
    if (elapsed > COMPANION_U5_PROFILE_OBSERVATION_MAX_AGE_MS) {
        *reason = COMPANION_U5_PROFILE_REASON_STALE_OBSERVATION;
        return false;
    }
    return true;
}

static bool replay_seen(const companion_u5_profile_emotion_service_t *service, uint8_t slot,
                        uint32_t observation_id) {
    uint8_t index;

    for (index = 0U; index < service->replay_counts[slot]; ++index) {
        if (service->replay_ids[slot][index] == observation_id) {
            return true;
        }
    }
    return false;
}

static void remember_replay(companion_u5_profile_emotion_service_t *service, uint8_t slot,
                            uint32_t observation_id) {
    uint8_t index = service->replay_next[slot];

    service->replay_ids[slot][index] = observation_id;
    if (service->replay_counts[slot] < COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE) {
        ++service->replay_counts[slot];
    }
    service->replay_next[slot] =
        (uint8_t)((index + 1U) % COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE);
}

static uint16_t source_weight(companion_u5_profile_source_t source) {
    switch (source) {
    case COMPANION_U5_PROFILE_SOURCE_VOICE:
        return 600U;
    case COMPANION_U5_PROFILE_SOURCE_VISION:
        return 300U;
    case COMPANION_U5_PROFILE_SOURCE_TEXT:
        return 100U;
    case COMPANION_U5_PROFILE_SOURCE_COUNT:
    default:
        return 0U;
    }
}

static bool snapshot_fresh(const companion_u5_profile_observation_snapshot_t *snapshot,
                           uint32_t now_ms) {
    uint32_t elapsed;

    if (!snapshot->present) {
        return false;
    }
    elapsed = now_ms - snapshot->observed_at_ms;
    return (elapsed < COMPANION_MAX_MONOTONIC_INTERVAL_MS) &&
           (elapsed <= COMPANION_U5_PROFILE_OBSERVATION_MAX_AGE_MS);
}

static bool timestamps_within(uint32_t left_ms, uint32_t right_ms, uint32_t window_ms) {
    uint32_t left_to_right = left_ms - right_ms;
    uint32_t right_to_left = right_ms - left_ms;

    return ((left_to_right < COMPANION_MAX_MONOTONIC_INTERVAL_MS) &&
            (left_to_right <= window_ms)) ||
           ((right_to_left < COMPANION_MAX_MONOTONIC_INTERVAL_MS) && (right_to_left <= window_ms));
}

static bool timestamp_is_newer(uint32_t candidate_ms, uint32_t current_ms) {
    uint32_t candidate_delta = candidate_ms - current_ms;

    return (candidate_delta != 0U) && (candidate_delta < COMPANION_MAX_MONOTONIC_INTERVAL_MS);
}

static bool snapshot_is_newer(const companion_u5_profile_observation_snapshot_t *candidate,
                              const companion_u5_profile_observation_snapshot_t *current) {
    return timestamp_is_newer(candidate->observed_at_ms, current->observed_at_ms);
}

static uint32_t decay_amount(uint32_t value, uint32_t elapsed_ms) {
    const uint32_t rate = COMPANION_U5_PROFILE_EMOTION_DECAY_PER_SECOND;
    uint32_t elapsed_seconds = elapsed_ms / 1000U;
    uint32_t seconds_to_zero;

    if (value == 0U) {
        return 0U;
    }
    seconds_to_zero = (value / rate) + ((value % rate) != 0U ? 1U : 0U);
    if (elapsed_seconds >= seconds_to_zero) {
        return value;
    }
    return elapsed_seconds * rate;
}

static int16_t clamp_step_i16(int16_t current, int32_t target, int16_t maximum_step) {
    int32_t difference = target - (int32_t)current;

    if (difference > maximum_step) {
        difference = maximum_step;
    } else if (difference < -(int32_t)maximum_step) {
        difference = -(int32_t)maximum_step;
    }
    return (int16_t)((int32_t)current + difference);
}

static uint16_t clamp_u16(int32_t value, uint16_t maximum) {
    if (value <= 0) {
        return 0U;
    }
    if (value >= (int32_t)maximum) {
        return maximum;
    }
    return (uint16_t)value;
}

static companion_u5_profile_band_t relationship_band(uint16_t value) {
    if (value >= 750U) {
        return COMPANION_U5_PROFILE_BAND_TRUSTED;
    }
    if (value >= 250U) {
        return COMPANION_U5_PROFILE_BAND_KNOWN;
    }
    return COMPANION_U5_PROFILE_BAND_NEW;
}

static void update_relationship(companion_u5_profile_record_t *record) {
    record->familiarity =
        clamp_u16((int32_t)record->familiarity + COMPANION_U5_PROFILE_RELATIONSHIP_STEP,
                  COMPANION_U5_PROFILE_RELATIONSHIP_MAX);
    record->trust = clamp_u16((int32_t)record->trust + COMPANION_U5_PROFILE_RELATIONSHIP_STEP,
                              COMPANION_U5_PROFILE_RELATIONSHIP_MAX);
}

static void calculate_emotion(const companion_u5_profile_record_t *record, uint32_t now_ms,
                              int16_t *valence, uint16_t *arousal, uint16_t *confidence,
                              bool *high_biometric) {
    int32_t valence_sum = 0;
    int32_t arousal_sum = 0;
    uint32_t weight_sum = 0U;

    const companion_u5_profile_observation_snapshot_t *voice =
        &record->observations[COMPANION_U5_PROFILE_SOURCE_VOICE];
    const companion_u5_profile_observation_snapshot_t *vision =
        &record->observations[COMPANION_U5_PROFILE_SOURCE_VISION];
    const companion_u5_profile_observation_snapshot_t *text =
        &record->observations[COMPANION_U5_PROFILE_SOURCE_TEXT];
    bool voice_fresh = snapshot_fresh(voice, now_ms);
    bool vision_fresh = snapshot_fresh(vision, now_ms);
    bool text_fresh = snapshot_fresh(text, now_ms);

    *high_biometric =
        (voice_fresh && (voice->confidence >= COMPANION_U5_PROFILE_HIGH_CONFIDENCE)) ||
        (vision_fresh && (vision->confidence >= COMPANION_U5_PROFILE_HIGH_CONFIDENCE));

    if (voice_fresh && vision_fresh &&
        timestamps_within(voice->observed_at_ms, vision->observed_at_ms,
                          COMPANION_U5_PROFILE_FUSION_WINDOW_MS)) {
        const companion_u5_profile_observation_snapshot_t *snapshots[] = {voice, vision};
        for (uint8_t source = 0U; source < 2U; ++source) {
            uint16_t weight = (uint16_t)(((uint32_t)source_weight(
                                              source == 0U ? COMPANION_U5_PROFILE_SOURCE_VOICE
                                                           : COMPANION_U5_PROFILE_SOURCE_VISION) *
                                          snapshots[source]->confidence) /
                                         1000U);
            valence_sum += (int32_t)weight * snapshots[source]->valence;
            arousal_sum += (int32_t)weight * snapshots[source]->arousal;
            weight_sum += weight;
        }
    } else if (voice_fresh || vision_fresh) {
        const companion_u5_profile_observation_snapshot_t *snapshot =
            (vision_fresh && (!voice_fresh || snapshot_is_newer(vision, voice))) ? vision : voice;
        companion_u5_profile_source_t snapshot_source = (snapshot == voice)
                                                            ? COMPANION_U5_PROFILE_SOURCE_VOICE
                                                            : COMPANION_U5_PROFILE_SOURCE_VISION;
        uint16_t weight =
            (uint16_t)(((uint32_t)source_weight(snapshot_source) * snapshot->confidence) / 1000U);
        valence_sum += (int32_t)weight * snapshot->valence;
        arousal_sum += (int32_t)weight * snapshot->arousal;
        weight_sum += weight;
    }

    if (text_fresh && !*high_biometric) {
        uint16_t weight = (uint16_t)(((uint32_t)source_weight(COMPANION_U5_PROFILE_SOURCE_TEXT) *
                                      text->confidence) /
                                     1000U);
        valence_sum += (int32_t)weight * text->valence;
        arousal_sum += (int32_t)weight * text->arousal;
        weight_sum += weight;
    }

    if (weight_sum == 0U) {
        *valence = 0;
        *arousal = 0U;
        *confidence = 0U;
        return;
    }
    *valence = (int16_t)(valence_sum / (int32_t)weight_sum);
    *arousal = clamp_u16(arousal_sum / (int32_t)weight_sum, 1000U);
    *confidence = clamp_u16((int32_t)weight_sum, 1000U);
}

static uint16_t decay_value(uint16_t value, uint32_t elapsed_ms) {
    uint32_t decay = decay_amount(value, elapsed_ms);

    if (decay >= value) {
        return 0U;
    }
    return (uint16_t)(value - decay);
}

static int16_t decay_valence(int16_t value, uint32_t elapsed_ms) {
    int32_t magnitude = value < 0 ? -(int32_t)value : (int32_t)value;
    uint32_t decay = decay_amount((uint32_t)magnitude, elapsed_ms);

    if (decay >= (uint32_t)magnitude) {
        return 0;
    }
    magnitude -= (int32_t)decay;
    return (int16_t)(value < 0 ? -magnitude : magnitude);
}

static void decay_emotion_state(companion_u5_profile_record_t *record, uint32_t now_ms) {
    uint32_t elapsed;

    if (!record->has_emotion) {
        return;
    }
    elapsed = now_ms - record->emotion_updated_at_ms;
    record->emotion_valence = decay_valence(record->emotion_valence, elapsed);
    record->emotion_arousal = decay_value(record->emotion_arousal, elapsed);
    record->emotion_confidence = decay_value(record->emotion_confidence, elapsed);
    record->emotion_updated_at_ms = now_ms;
}

void companion_u5_profile_emotion_init(companion_u5_profile_emotion_service_t *service) {
    if (service != NULL) {
        memset(service, 0, sizeof(*service));
    }
}

companion_u5_profile_emotion_result_t companion_u5_profile_emotion_provision_administrator(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_spec_t *spec,
    uint32_t now_ms) {
    uint8_t slot;

    if ((service == NULL) || (spec == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (find_administrator(service) != UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_EXISTS, now_ms);
    }
    if (!key_valid(&spec->identity)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (!spec_valid(spec)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_NAME, now_ms);
    }
    if (find_slot(service, &spec->identity) != UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_DUPLICATE_IDENTITY, now_ms);
    }
    slot = find_free_slot(service, true);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_CAPACITY_EXHAUSTED, now_ms);
    }
    populate_record(service, slot, spec, COMPANION_ROLE_ADMINISTRATOR);
    return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                        true);
}

companion_u5_profile_emotion_result_t companion_u5_profile_emotion_create(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_key_t *actor,
    const companion_u5_profile_spec_t *spec, companion_role_t role, uint32_t now_ms) {
    if ((service == NULL) || (actor == NULL) || (spec == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(actor)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (!actor_is_administrator(service, actor)) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNAUTHORIZED, now_ms);
    }
    if (!role_is_enrollable(role)) {
        return rejected(role == COMPANION_ROLE_ADMINISTRATOR
                            ? COMPANION_U5_PROFILE_REASON_ELEVATED_ROLE_FORBIDDEN
                            : COMPANION_U5_PROFILE_REASON_INVALID_ROLE,
                        now_ms);
    }
    return insert_profile(service, spec, role, now_ms);
}

companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_enroll(companion_u5_profile_emotion_service_t *service,
                                    const companion_u5_profile_spec_t *spec, companion_role_t role,
                                    bool local_enrollment_granted, uint32_t now_ms) {
    if ((service == NULL) || (spec == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (role == COMPANION_ROLE_ADMINISTRATOR) {
        return rejected(COMPANION_U5_PROFILE_REASON_ELEVATED_ROLE_FORBIDDEN, now_ms);
    }
    if (!role_is_enrollable(role)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_ROLE, now_ms);
    }
    if (!local_enrollment_granted) {
        return rejected(COMPANION_U5_PROFILE_REASON_ENROLLMENT_NOT_GRANTED, now_ms);
    }
    return insert_profile(service, spec, role, now_ms);
}

companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_update(companion_u5_profile_emotion_service_t *service,
                                    const companion_u5_profile_key_t *actor,
                                    const companion_u5_profile_key_t *target,
                                    const companion_u5_profile_spec_t *spec, uint32_t now_ms) {
    uint8_t slot;

    if ((service == NULL) || (actor == NULL) || (target == NULL) || (spec == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(actor) || !key_valid(target)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (!actor_is_administrator(service, actor)) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNAUTHORIZED, now_ms);
    }
    if (!spec_valid(spec) || !key_equal(target, &spec->identity)) {
        return rejected(!key_valid(&spec->identity) ? COMPANION_U5_PROFILE_REASON_INVALID_KEY
                                                    : COMPANION_U5_PROFILE_REASON_INVALID_NAME,
                        now_ms);
    }
    slot = find_slot(service, target);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY, now_ms);
    }
    memset(service->profiles[slot].display_name, 0, sizeof(service->profiles[slot].display_name));
    memcpy(service->profiles[slot].display_name, spec->display_name, spec->display_name_length);
    service->profiles[slot].display_name_length = spec->display_name_length;
    service->profiles[slot].preference_flags = spec->preference_flags;
    return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                        true);
}

companion_u5_profile_emotion_result_t companion_u5_profile_emotion_set_role(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_key_t *actor,
    const companion_u5_profile_key_t *target, companion_role_t role, uint32_t now_ms) {
    uint8_t slot;

    if ((service == NULL) || (actor == NULL) || (target == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(actor) || !key_valid(target)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (!actor_is_administrator(service, actor)) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNAUTHORIZED, now_ms);
    }
    if (!role_is_known(role) || (role == COMPANION_ROLE_UNKNOWN)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_ROLE, now_ms);
    }
    slot = find_slot(service, target);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY, now_ms);
    }
    if ((role == COMPANION_ROLE_ADMINISTRATOR) &&
        (service->profiles[slot].role != COMPANION_ROLE_MEMBER) &&
        (service->profiles[slot].role != COMPANION_ROLE_ADMINISTRATOR)) {
        return rejected(COMPANION_U5_PROFILE_REASON_ELEVATED_ROLE_FORBIDDEN, now_ms);
    }
    if ((slot == COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT) &&
        (role != COMPANION_ROLE_ADMINISTRATOR)) {
        return rejected_for(slot, &service->profiles[slot],
                            COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_PROTECTED, now_ms);
    }
    if ((service->profiles[slot].role == COMPANION_ROLE_ADMINISTRATOR) &&
        (role != COMPANION_ROLE_ADMINISTRATOR) &&
        (administrator_count(service) <= (service->profiles[slot].enabled ? 1U : 0U))) {
        return rejected_for(slot, &service->profiles[slot],
                            COMPANION_U5_PROFILE_REASON_LAST_ADMINISTRATOR, now_ms);
    }
    if (service->profiles[slot].role == role) {
        return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                            false);
    }
    service->profiles[slot].role = role;
    (void)next_epoch(service, slot);
    return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                        true);
}

companion_u5_profile_emotion_result_t companion_u5_profile_emotion_set_enabled(
    companion_u5_profile_emotion_service_t *service, const companion_u5_profile_key_t *actor,
    const companion_u5_profile_key_t *target, bool enabled, uint32_t now_ms) {
    uint8_t slot;

    if ((service == NULL) || (actor == NULL) || (target == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(actor) || !key_valid(target)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (!actor_is_administrator(service, actor)) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNAUTHORIZED, now_ms);
    }
    slot = find_slot(service, target);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY, now_ms);
    }
    if (!enabled && (service->profiles[slot].role == COMPANION_ROLE_ADMINISTRATOR) &&
        service->profiles[slot].enabled) {
        if (administrator_count(service) <= 1U) {
            return rejected_for(slot, &service->profiles[slot],
                                COMPANION_U5_PROFILE_REASON_LAST_ADMINISTRATOR, now_ms);
        }
        if (slot == COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT) {
            return rejected_for(slot, &service->profiles[slot],
                                COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_PROTECTED, now_ms);
        }
    }
    if (service->profiles[slot].enabled == enabled) {
        return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                            false);
    }
    service->profiles[slot].enabled = enabled;
    (void)next_epoch(service, slot);
    return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                        true);
}

companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_delete(companion_u5_profile_emotion_service_t *service,
                                    const companion_u5_profile_key_t *actor,
                                    const companion_u5_profile_key_t *target, uint32_t now_ms) {
    uint8_t slot;

    if ((service == NULL) || (actor == NULL) || (target == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(actor) || !key_valid(target)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (!actor_is_administrator(service, actor)) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNAUTHORIZED, now_ms);
    }
    slot = find_slot(service, target);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY, now_ms);
    }
    if (service->profiles[slot].role == COMPANION_ROLE_ADMINISTRATOR) {
        return rejected_for(slot, &service->profiles[slot],
                            COMPANION_U5_PROFILE_REASON_ADMINISTRATOR_PROTECTED, now_ms);
    }
    memcpy(service->replay_identity_keys[slot], service->profiles[slot].identity_key,
           COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
    service->replay_identity_present[slot] = true;
    clear_record(&service->profiles[slot]);
    (void)next_epoch(service, slot);
    return result_for(slot, COMPANION_ROLE_UNKNOWN, COMPANION_U5_PROFILE_STATE_EMPTY,
                      COMPANION_U5_PROFILE_REASON_OK, service->profiles[slot].authorization_epoch,
                      now_ms, true, true);
}

companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_observe(companion_u5_profile_emotion_service_t *service,
                                     const companion_u5_profile_observation_t *observation,
                                     uint32_t now_ms) {
    companion_u5_profile_record_t *record;
    companion_u5_profile_reason_t time_reason = COMPANION_U5_PROFILE_REASON_OK;
    uint8_t slot;
    int16_t aggregate_valence;
    uint16_t aggregate_arousal;
    uint16_t aggregate_confidence;
    bool high_biometric;

    if ((service == NULL) || (observation == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(&observation->identity)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    if (((int)observation->source < 0) ||
        ((int)observation->source >= COMPANION_U5_PROFILE_SOURCE_COUNT)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_SOURCE, now_ms);
    }
    if (observation->confidence < COMPANION_U5_PROFILE_MIN_ACCEPTANCE_CONFIDENCE ||
        observation->confidence > 1000U || observation->valence < -1000 ||
        observation->valence > 1000 || observation->arousal > 1000U) {
        return rejected(observation->confidence < COMPANION_U5_PROFILE_MIN_ACCEPTANCE_CONFIDENCE
                            ? COMPANION_U5_PROFILE_REASON_LOW_CONFIDENCE
                            : COMPANION_U5_PROFILE_REASON_OUT_OF_RANGE,
                        now_ms);
    }
    if (!observation_time_valid(observation, now_ms, &time_reason)) {
        return rejected(time_reason, now_ms);
    }
    slot = find_slot(service, &observation->identity);
    if (slot == UINT8_MAX) {
        return rejected(service->profile_state_available
                            ? COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY
                            : COMPANION_U5_PROFILE_REASON_PROFILE_STATE_UNAVAILABLE,
                        now_ms);
    }
    record = &service->profiles[slot];
    if (!record->enabled) {
        return rejected_for(slot, record, COMPANION_U5_PROFILE_REASON_PROFILE_DISABLED, now_ms);
    }
    if (replay_seen(service, slot, observation->observation_id)) {
        return rejected_for(slot, record, COMPANION_U5_PROFILE_REASON_DUPLICATE_OBSERVATION,
                            now_ms);
    }
    if (record->observations[observation->source].present &&
        !timestamp_is_newer(observation->observed_at_ms,
                            record->observations[observation->source].observed_at_ms)) {
        return rejected_for(slot, record, COMPANION_U5_PROFILE_REASON_STALE_OBSERVATION, now_ms);
    }
    if (record->has_emotion &&
        ((now_ms - record->emotion_updated_at_ms) >= COMPANION_MAX_MONOTONIC_INTERVAL_MS)) {
        return rejected_for(slot, record, COMPANION_U5_PROFILE_REASON_AMBIGUOUS_TIME, now_ms);
    }

    record->observations[observation->source] = (companion_u5_profile_observation_snapshot_t){
        .present = true,
        .observed_at_ms = observation->observed_at_ms,
        .observation_id = observation->observation_id,
        .confidence = observation->confidence,
        .valence = observation->valence,
        .arousal = observation->arousal,
    };
    remember_replay(service, slot, observation->observation_id);
    if (observation->source == COMPANION_U5_PROFILE_SOURCE_VOICE) {
        record->voice_evidence_used = true;
    } else if (observation->source == COMPANION_U5_PROFILE_SOURCE_VISION) {
        record->vision_evidence_used = true;
    } else {
        record->text_evidence_used = true;
    }

    calculate_emotion(record, now_ms, &aggregate_valence, &aggregate_arousal, &aggregate_confidence,
                      &high_biometric);
    if (!((observation->source == COMPANION_U5_PROFILE_SOURCE_TEXT) && high_biometric)) {
        decay_emotion_state(record, now_ms);
        record->emotion_valence = clamp_step_i16(record->emotion_valence, aggregate_valence,
                                                 COMPANION_U5_PROFILE_EMOTION_MAX_STEP);
        record->emotion_arousal =
            clamp_u16((int32_t)record->emotion_arousal +
                          clamp_step_i16((int16_t)record->emotion_arousal, aggregate_arousal,
                                         COMPANION_U5_PROFILE_EMOTION_MAX_STEP) -
                          (int32_t)record->emotion_arousal,
                      1000U);
        record->emotion_confidence = aggregate_confidence;
        record->emotion_updated_at_ms = now_ms;
        record->has_emotion = true;
    }
    if (observation->confidence >= COMPANION_U5_PROFILE_HIGH_CONFIDENCE) {
        update_relationship(record);
    }
    return accepted_for(slot, record, COMPANION_U5_PROFILE_REASON_OK, now_ms, true);
}

companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_complete_interaction(companion_u5_profile_emotion_service_t *service,
                                                  const companion_u5_profile_key_t *target,
                                                  uint32_t now_ms) {
    uint8_t slot;

    if ((service == NULL) || (target == NULL)) {
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(target)) {
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    slot = find_slot(service, target);
    if (slot == UINT8_MAX) {
        return rejected(COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY, now_ms);
    }
    if (!service->profiles[slot].enabled) {
        return rejected_for(slot, &service->profiles[slot],
                            COMPANION_U5_PROFILE_REASON_PROFILE_DISABLED, now_ms);
    }
    if (service->profiles[slot].has_emotion &&
        ((now_ms - service->profiles[slot].emotion_updated_at_ms) >=
         COMPANION_MAX_MONOTONIC_INTERVAL_MS)) {
        return rejected_for(slot, &service->profiles[slot],
                            COMPANION_U5_PROFILE_REASON_AMBIGUOUS_TIME, now_ms);
    }
    if (service->profiles[slot].interaction_count < COMPANION_U5_PROFILE_INTERACTION_MAX) {
        ++service->profiles[slot].interaction_count;
        update_relationship(&service->profiles[slot]);
        return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                            true);
    }
    return accepted_for(slot, &service->profiles[slot], COMPANION_U5_PROFILE_REASON_OK, now_ms,
                        false);
}

companion_u5_profile_emotion_result_t
companion_u5_profile_emotion_project(const companion_u5_profile_emotion_service_t *service,
                                     const companion_u5_profile_key_t *target, uint32_t now_ms,
                                     companion_u5_profile_projection_t *projection) {
    const companion_u5_profile_record_t *record;
    uint8_t slot;
    uint32_t elapsed = 0U;

    if ((service == NULL) || (target == NULL) || (projection == NULL)) {
        if (projection != NULL) {
            memset(projection, 0, sizeof(*projection));
            projection->role = COMPANION_ROLE_UNKNOWN;
            projection->state = COMPANION_U5_PROFILE_STATE_EMPTY;
            projection->reason = COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT;
        }
        return rejected(COMPANION_U5_PROFILE_REASON_NULL_ARGUMENT, now_ms);
    }
    if (!key_valid(target)) {
        memset(projection, 0, sizeof(*projection));
        projection->role = COMPANION_ROLE_UNKNOWN;
        projection->state = COMPANION_U5_PROFILE_STATE_EMPTY;
        projection->reason = COMPANION_U5_PROFILE_REASON_INVALID_KEY;
        return rejected(COMPANION_U5_PROFILE_REASON_INVALID_KEY, now_ms);
    }
    memset(projection, 0, sizeof(*projection));
    projection->role = COMPANION_ROLE_UNKNOWN;
    projection->state = COMPANION_U5_PROFILE_STATE_EMPTY;
    projection->reason = COMPANION_U5_PROFILE_REASON_OK;
    projection->physical_intent_available = false;
    slot = find_slot(service, target);
    if (slot == UINT8_MAX) {
        projection->reason = service->profile_state_available
                                 ? COMPANION_U5_PROFILE_REASON_UNKNOWN_IDENTITY
                                 : COMPANION_U5_PROFILE_REASON_PROFILE_STATE_UNAVAILABLE;
        return rejected(projection->reason, now_ms);
    }
    record = &service->profiles[slot];
    projection->valid = true;
    projection->role = record->role;
    projection->state =
        record->enabled ? COMPANION_U5_PROFILE_STATE_ENABLED : COMPANION_U5_PROFILE_STATE_DISABLED;
    projection->enabled = record->enabled;
    projection->authorization_epoch = record->authorization_epoch;
    memcpy(projection->display_name, record->display_name, COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE);
    projection->display_name_length = record->display_name_length;
    projection->preference_flags = record->preference_flags;
    projection->familiarity = record->familiarity;
    projection->trust = record->trust;
    projection->interaction_count = record->interaction_count;
    projection->familiarity_band = relationship_band(record->familiarity);
    projection->trust_band = relationship_band(record->trust);
    projection->voice_evidence_used = record->voice_evidence_used;
    projection->vision_evidence_used = record->vision_evidence_used;
    projection->text_evidence_used = record->text_evidence_used;

    if (!record->has_emotion) {
        return accepted_for(slot, record, COMPANION_U5_PROFILE_REASON_OK, now_ms, false);
    }
    elapsed = now_ms - record->emotion_updated_at_ms;
    if (elapsed >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        projection->valence = 0;
        projection->arousal = 0U;
        projection->emotion_confidence = 0U;
        projection->emotion_fresh = false;
        projection->reason = COMPANION_U5_PROFILE_REASON_AMBIGUOUS_TIME;
        return accepted_for(slot, record, COMPANION_U5_PROFILE_REASON_AMBIGUOUS_TIME, now_ms,
                            false);
    }
    if (elapsed > COMPANION_U5_PROFILE_OBSERVATION_MAX_AGE_MS) {
        projection->valence = 0;
        projection->arousal = 0U;
        projection->emotion_confidence = 0U;
        projection->emotion_fresh = false;
        projection->reason = COMPANION_U5_PROFILE_REASON_PROFILE_EXPIRED;
        return accepted_for(slot, record, COMPANION_U5_PROFILE_REASON_PROFILE_EXPIRED, now_ms,
                            false);
    }
    projection->valence = decay_valence(record->emotion_valence, elapsed);
    projection->arousal = decay_value(record->emotion_arousal, elapsed);
    projection->emotion_confidence = decay_value(record->emotion_confidence, elapsed);
    projection->emotion_fresh = true;
    return accepted_for(slot, record, COMPANION_U5_PROFILE_REASON_OK, now_ms, false);
}
