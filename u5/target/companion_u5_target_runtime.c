#include "companion_u5_target_runtime.h"

#include <stddef.h>
#include <limits.h>
#include <string.h>

static int8_t scale_valence(int16_t value) {
    if (value > 1000) {
        value = 1000;
    } else if (value < -1000) {
        value = -1000;
    }
    return (int8_t)((int32_t)value * 127 / 1000);
}

static int8_t scale_arousal(uint16_t value) {
    if (value > 1000U) {
        value = 1000U;
    }
    return (int8_t)((uint32_t)value * 127U / 1000U);
}

static int8_t scale_confidence(uint16_t value) {
    if (value > 1000U) {
        value = 1000U;
    }
    return (int8_t)((uint32_t)value * 127U / 1000U);
}

static companion_uart_relationship_band_t
uart_relationship_band_from_profile(companion_u5_profile_band_t band) {
    switch (band) {
    case COMPANION_U5_PROFILE_BAND_TRUSTED:
        return COMPANION_UART_RELATIONSHIP_TRUSTED;
    case COMPANION_U5_PROFILE_BAND_KNOWN:
        return COMPANION_UART_RELATIONSHIP_KNOWN;
    case COMPANION_U5_PROFILE_BAND_NEW:
    default:
        return COMPANION_UART_RELATIONSHIP_NEW;
    }
}

static companion_u5_tinyml_input_t
tinyml_input_from_observation(const companion_u5_s3_observation_event_t *event,
                              const companion_u5_profile_projection_t *profile,
                              const companion_u5_runtime_output_t *runtime) {
    companion_u5_tinyml_input_t input = {0};

    if (event == NULL) {
        return input;
    }
    if (event->kind == COMPANION_U5_S3_OBSERVATION_VOICE_AFFECT) {
        input.features[0] = scale_valence(event->valence);
        input.features[1] = scale_arousal(event->arousal);
        input.features[4] = scale_confidence(event->confidence);
    } else if (event->kind == COMPANION_U5_S3_OBSERVATION_VISION_AFFECT) {
        input.features[2] = scale_valence(event->valence);
        input.features[3] = scale_arousal(event->arousal);
        input.features[5] = scale_confidence(event->confidence);
    } else {
        input.features[0] = scale_valence(event->valence);
        input.features[1] = scale_arousal(event->arousal);
    }
    if (profile != NULL && profile->valid) {
        input.features[6] =
            (int8_t)((uint32_t)(profile->familiarity > 1000U ? 1000U : profile->familiarity) *
                     127U / 1000U);
    }
    if (runtime != NULL && runtime->environment.valid &&
        runtime->environment.condition != COMPANION_ENVIRONMENT_CONDITION_NONE) {
        input.features[7] = INT8_MAX;
    }
    return input;
}

bool companion_u5_target_runtime_init(companion_u5_target_runtime_t *runtime,
                                      companion_u5_target_read_input_fn read_input,
                                      companion_u5_target_publish_output_fn publish_output,
                                      void *context) {
    if (runtime == NULL) {
        return false;
    }

    *runtime = (companion_u5_target_runtime_t){
        .read_input = read_input,
        .publish_output = publish_output,
        .context = context,
        .initialized = true,
    };
    companion_u5_profile_emotion_init(&runtime->profile_emotion);
    return true;
}

bool companion_u5_target_runtime_bind_fault_publisher(
    companion_u5_target_runtime_t *runtime, companion_u5_runtime_fault_publisher_t *publisher) {
    if (runtime == NULL || !runtime->initialized || publisher == NULL || !publisher->initialized) {
        return false;
    }
    runtime->fault_publisher = publisher;
    return true;
}

bool companion_u5_target_runtime_bind_tinyml_model(companion_u5_target_runtime_t *runtime,
                                                   const companion_u5_tinyml_model_info_t *model) {
    if (runtime == NULL || !runtime->initialized ||
        !companion_u5_tinyml_model_runtime_eligible(model)) {
        return false;
    }
    runtime->tinyml_model = model;
    return true;
}

bool companion_u5_target_runtime_bind_profile_journal(companion_u5_target_runtime_t *runtime,
                                                      companion_u5_profile_journal_t *journal) {
    if (runtime == NULL || !runtime->initialized || journal == NULL || !journal->initialized) {
        return false;
    }
    runtime->profile_journal = journal;
    /* An erased first-boot journal intentionally restores an empty service. */
    const bool restored = companion_u5_profile_journal_restore(journal, &runtime->profile_emotion);
    runtime->profile_persistence_fault = journal->restore_fault;
    runtime->owner_durable = restored;
    return true;
}

companion_uart_owner_result_frame_t
companion_u5_target_runtime_provision_owner(companion_u5_target_runtime_t *runtime,
                                            const companion_uart_owner_provision_frame_t *request,
                                            uint32_t now_ms) {
    companion_uart_owner_result_frame_t result = {
        .sequence = request != NULL ? request->sequence : 0U,
        .state = COMPANION_UART_OWNER_RESULT_REJECTED,
        .reason = COMPANION_UART_OWNER_REASON_INVALID,
    };
    uint8_t wire[COMPANION_UART_OWNER_PROVISION_FRAME_SIZE];
    if (runtime == NULL || !runtime->initialized ||
        companion_uart_encode_owner_provision(request, wire, sizeof(wire)) == 0U) {
        return result;
    }
    if (runtime->profile_journal == NULL || runtime->profile_journal->restore_fault) {
        result.reason = COMPANION_UART_OWNER_REASON_PERSISTENCE;
        return result;
    }
    const companion_u5_profile_record_t *owner =
        &runtime->profile_emotion.profiles[COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT];
    if (owner->occupied) {
        if (owner->role != COMPANION_ROLE_ADMINISTRATOR || !owner->enabled ||
            memcmp(owner->identity_key, request->identity_key, sizeof(owner->identity_key)) != 0) {
            result.reason = COMPANION_UART_OWNER_REASON_ADMINISTRATOR_EXISTS;
            return result;
        }
        if (owner->display_name_length != request->display_name_length ||
            memcmp(owner->display_name, request->display_name, request->display_name_length) != 0) {
            result.reason = COMPANION_UART_OWNER_REASON_CONFLICT;
            return result;
        }
    } else {
        companion_u5_profile_spec_t spec = {
            .identity = {.length = COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE},
            .display_name_length = request->display_name_length,
        };
        memcpy(spec.identity.bytes, request->identity_key, sizeof(spec.identity.bytes));
        memcpy(spec.display_name, request->display_name, request->display_name_length);
        if (!companion_u5_profile_emotion_provision_administrator(&runtime->profile_emotion, &spec,
                                                                  now_ms)
                 .accepted) {
            return result;
        }
        runtime->owner_durable = false;
    }
    if (!runtime->owner_durable) {
        if (!companion_u5_profile_journal_save(runtime->profile_journal,
                                               &runtime->profile_emotion)) {
            runtime->profile_persistence_fault = true;
            result.reason = COMPANION_UART_OWNER_REASON_PERSISTENCE;
            return result;
        }
        runtime->profile_persistence_fault = false;
        runtime->owner_durable = true;
    }
    result.state = COMPANION_UART_OWNER_RESULT_ACCEPTED;
    result.reason = COMPANION_UART_OWNER_REASON_OK;
    return result;
}

bool companion_u5_target_runtime_queue_observation(
    companion_u5_target_runtime_t *runtime, const companion_observation_frame_t *observation) {
    companion_u5_s3_observation_event_t event;

    if (runtime == NULL || !runtime->initialized || observation == NULL ||
        runtime->has_pending_observation ||
        !companion_u5_s3_observation_from_transport(observation, &event)) {
        return false;
    }
    runtime->pending_observation = event;
    runtime->has_pending_observation = true;
    return true;
}

bool companion_u5_target_runtime_queue_local_info(
    companion_u5_target_runtime_t *runtime, const companion_u5_local_info_request_t *request) {
    if (runtime == NULL || !runtime->initialized || request == NULL ||
        runtime->has_pending_local_info) {
        return false;
    }
    runtime->pending_local_info = *request;
    runtime->has_pending_local_info = true;
    return true;
}

companion_u5_lvgl_status_snapshot_t
companion_u5_target_runtime_status_snapshot(const companion_u5_target_output_t *output) {
    companion_u5_lvgl_status_snapshot_t status = {
        /* The status console can render a degraded snapshot even when the
         * aggregate runtime is not valid (for example before the first
         * DHT22 sample). Keep the display usable while high-load policy
         * remains fail-closed in the coordinator. */
        .valid = output != NULL && output->runtime.ui.valid && output->runtime.device.valid,
        .environment_freshness = (output != NULL && output->runtime.environment.valid)
                                     ? COMPANION_U5_LVGL_FACT_CURRENT
                                 : (output != NULL && output->runtime.ui.environment_sample_seen)
                                     ? COMPANION_U5_LVGL_FACT_STALE
                                     : COMPANION_U5_LVGL_FACT_UNKNOWN,
        .profile_relationship_freshness = COMPANION_U5_LVGL_FACT_UNKNOWN,
        .device_freshness = COMPANION_U5_LVGL_FACT_CURRENT,
        .profile_relationship = COMPANION_U5_LVGL_PROFILE_UNKNOWN,
        .s3_uart_state = output != NULL && output->runtime.s3_link.valid
                             ? output->runtime.s3_link.state
                             : COMPANION_U5_S3_LINK_UNKNOWN,
    };

    if (!status.valid) {
        return status;
    }
    if (output->profile_projection.valid) {
        status.emotion_valid = output->profile_projection.emotion_fresh;
        status.emotion_valence = output->profile_projection.valence;
        status.emotion_arousal = output->profile_projection.arousal;
        status.emotion_confidence = output->profile_projection.emotion_confidence;
        status.profile_relationship_freshness = output->profile_projection.emotion_fresh
                                                    ? COMPANION_U5_LVGL_FACT_CURRENT
                                                    : COMPANION_U5_LVGL_FACT_STALE;
        if (!output->profile_projection.enabled) {
            status.profile_relationship = COMPANION_U5_LVGL_PROFILE_ATTENTION;
        } else if (output->profile_projection.emotion_fresh) {
            status.profile_relationship = COMPANION_U5_LVGL_PROFILE_RECOGNIZED;
        } else {
            status.profile_relationship = COMPANION_U5_LVGL_PROFILE_UNRECOGNIZED;
        }
    }
    return status;
}

bool companion_u5_target_runtime_queue_intent(
    companion_u5_target_runtime_t *runtime, const uint8_t *intent_bytes, size_t intent_length,
    const companion_validation_context_t *validation_context,
    const companion_safety_inputs_t *safety_inputs) {
    companion_uart_frame_t decoded_intent;
    bool intent_decoded;

    if (runtime == NULL || !runtime->initialized || intent_bytes == NULL || intent_length == 0U ||
        intent_length > sizeof(runtime->pending_intent) || validation_context == NULL ||
        safety_inputs == NULL || runtime->has_pending_intent) {
        return false;
    }

    /* Keep malformed frames in the single pending slot so the task step can
     * publish the same bounded rejection as every other intent.  Only a
     * successfully decoded frame contributes correlation metadata; malformed
     * bytes can never be associated with a later decision. */
    intent_decoded = companion_uart_decode_intent(intent_bytes, intent_length, &decoded_intent) ==
                     COMPANION_UART_OK;

    for (size_t index = 0U; index < intent_length; ++index) {
        runtime->pending_intent[index] = intent_bytes[index];
    }
    runtime->pending_intent_length = intent_length;
    if (!runtime->validation_context_initialized) {
        runtime->validation_context = *validation_context;
        runtime->validation_context_initialized = true;
    } else {
        /* The wrapper owns replay state and preserves its mutable replay sequence. */
        uint32_t last_sequence = runtime->validation_context.last_sequence;
        runtime->validation_context = *validation_context;
        runtime->validation_context.last_sequence = last_sequence;
    }
    runtime->pending_intent_sequence = intent_decoded ? decoded_intent.sequence : 0U;
    runtime->pending_intent_request_id = intent_decoded ? decoded_intent.request_id : 0U;
    runtime->pending_intent_deadline_ms = intent_decoded ? decoded_intent.deadline_ms : 0U;
    (void)safety_inputs;
    runtime->has_pending_intent = true;
    return true;
}

static bool movement_to_intent(const companion_uart_movement_frame_t *movement,
                               companion_uart_frame_t *intent) {
    companion_intent_t kind;
    if (movement == NULL || intent == NULL) {
        return false;
    }
    switch (movement->direction) {
    case COMPANION_UART_MOVEMENT_STOP:
        kind = COMPANION_INTENT_STOP;
        break;
    case COMPANION_UART_MOVEMENT_FORWARD:
    case COMPANION_UART_MOVEMENT_BACKWARD:
        kind = COMPANION_INTENT_MOVE_LINEAR;
        break;
    case COMPANION_UART_MOVEMENT_TURN_LEFT:
    case COMPANION_UART_MOVEMENT_TURN_RIGHT:
        kind = COMPANION_INTENT_TURN;
        break;
    default:
        return false;
    }
    *intent = (companion_uart_frame_t){.type = COMPANION_UART_FRAME_INTENT,
                                       .sequence = movement->sequence,
                                       .deadline_ms = movement->deadline_ms,
                                       .request_id = movement->request_id,
                                       .intent = kind};
    return true;
}

bool companion_u5_target_runtime_queue_movement(
    companion_u5_target_runtime_t *runtime, const companion_uart_movement_frame_t *movement,
    const companion_validation_context_t *validation_context,
    const companion_safety_inputs_t *safety_inputs) {
    uint8_t bytes[COMPANION_UART_INTENT_FRAME_SIZE];
    companion_uart_frame_t intent;
    if (runtime == NULL || movement == NULL || !movement_to_intent(movement, &intent) ||
        companion_uart_encode_intent(&intent, bytes, sizeof(bytes)) == 0U ||
        !companion_u5_target_runtime_queue_intent(runtime, bytes, sizeof(bytes), validation_context,
                                                  safety_inputs)) {
        return false;
    }
    runtime->pending_movement = *movement;
    runtime->pending_movement_present = true;
    return true;
}

bool companion_u5_target_runtime_step(companion_u5_target_runtime_t *runtime, uint32_t now_ms) {
    companion_u5_runtime_input_t input;
    companion_u5_target_output_t output;
    companion_safety_inputs_t safety_inputs;
    companion_validation_context_t pending_validation_context;
    bool processed_pending_intent = false;
    size_t decision_length;

    if (runtime == NULL || !runtime->initialized || runtime->read_input == NULL ||
        runtime->publish_output == NULL) {
        return false;
    }

    input = (companion_u5_runtime_input_t){0};
    safety_inputs = (companion_safety_inputs_t){0};
    if (!runtime->read_input(runtime->context, now_ms, &input, &safety_inputs)) {
        if (runtime->fault_publisher != NULL)
            (void)companion_u5_runtime_fault_publish(
                runtime->fault_publisher, COMPANION_U5_RUNTIME_EVENT_INPUT_FAILURE, 0U, now_ms);
        return false;
    }
    input.now_ms = now_ms;

    output = (companion_u5_target_output_t){0};
    runtime->has_accepted_intent = false;
    runtime->has_accepted_movement = false;
    if (runtime->has_pending_intent) {
        companion_uart_decision_frame_t decoded_decision;

        pending_validation_context = runtime->validation_context;
        output.intent_present = true;
        output.intent_result = (companion_safety_result_t){
            .accepted = false,
            .reason = COMPANION_REASON_SAFETY_REJECTED,
            .audit = {.event_timestamp_ms = now_ms},
        };
        pending_validation_context.now_ms = now_ms;
        safety_inputs.decision.evaluated_at_ms = now_ms;
        decision_length = companion_u5_intent_service_process(
            runtime->pending_intent, runtime->pending_intent_length, &pending_validation_context,
            &safety_inputs, output.intent_decision, sizeof(output.intent_decision),
            &output.intent_result);
        if (decision_length == COMPANION_UART_DECISION_FRAME_SIZE &&
            (runtime->pending_intent_sequence != 0U || runtime->pending_intent_request_id != 0U) &&
            (companion_uart_decode_decision(output.intent_decision, decision_length,
                                            &decoded_decision) != COMPANION_UART_OK ||
             decoded_decision.sequence != runtime->pending_intent_sequence ||
             decoded_decision.request_id != runtime->pending_intent_request_id)) {
            /* Never publish a decision that cannot be associated with the
             * exact pending request. A malformed/mismatched result becomes a
             * bounded safety rejection instead of a stale acknowledgement. */
            const companion_uart_decision_frame_t rejection = {
                .sequence = runtime->pending_intent_sequence,
                .request_id = runtime->pending_intent_request_id,
                .accepted = false,
                .reason = COMPANION_REASON_SAFETY_REJECTED,
            };
            decision_length = companion_uart_encode_decision(&rejection, output.intent_decision,
                                                             sizeof(output.intent_decision));
            output.intent_result.accepted = false;
            output.intent_result.reason = COMPANION_REASON_SAFETY_REJECTED;
            output.intent_result.side_effect_allowed = false;
            output.intent_result.non_stop_action_permitted = false;
        }
        output.intent_decision_length = decision_length;
        if (decision_length != COMPANION_UART_DECISION_FRAME_SIZE) {
            output.intent_result.accepted = false;
            output.intent_result.reason = COMPANION_REASON_SAFETY_REJECTED;
            output.intent_result.side_effect_allowed = false;
            output.intent_result.non_stop_action_permitted = false;
            output.intent_result.audit.event_timestamp_ms = now_ms;
        }
        if (output.intent_result.accepted &&
            companion_uart_decode_intent(runtime->pending_intent, runtime->pending_intent_length,
                                         &runtime->accepted_intent) == COMPANION_UART_OK) {
            runtime->has_accepted_intent = true;
            output.accepted_intent_present = true;
            output.accepted_intent = runtime->accepted_intent;
            if (runtime->pending_movement_present) {
                runtime->accepted_movement = runtime->pending_movement;
                runtime->has_accepted_movement = true;
                output.accepted_movement_present = true;
                output.accepted_movement = runtime->accepted_movement;
            }
        }
        runtime->pending_movement_present = false;
        processed_pending_intent = true;
    }

    if (!companion_u5_runtime_step(&runtime->coordinator, &input, &output.runtime)) {
        if (runtime->fault_publisher != NULL)
            (void)companion_u5_runtime_fault_publish(runtime->fault_publisher,
                                                     COMPANION_U5_RUNTIME_EVENT_COORDINATOR_FAILURE,
                                                     0U, now_ms);
        return false;
    }

    if (runtime->has_pending_local_info) {
        companion_u5_local_info_request_t request = runtime->pending_local_info;
        request.environment_available = output.runtime.environment.valid;
        request.profile_available =
            runtime->has_latest_profile_projection && runtime->latest_profile_projection.valid;
        output.local_info_present = true;
        output.local_info = companion_u5_local_info_answer(&request);
        runtime->has_pending_local_info = false;
    }

    if (runtime->has_pending_observation) {
        output.observation_present = true;
        output.observation_result = companion_u5_s3_observation_fuse(
            &runtime->profile_emotion, &runtime->pending_observation, now_ms);
        if (output.observation_result.accepted) {
            runtime->latest_profile_identity = runtime->pending_observation.candidate_profile;
            runtime->has_latest_profile_identity = true;
            if (runtime->profile_journal != NULL &&
                !companion_u5_profile_journal_save(runtime->profile_journal,
                                                   &runtime->profile_emotion)) {
                /* Keep the accepted in-RAM event, but expose the fault to the
                 * owning target so it cannot be reported as durable state. */
                runtime->profile_persistence_fault = true;
                if (runtime->fault_publisher != NULL)
                    (void)companion_u5_runtime_fault_publish(
                        runtime->fault_publisher, COMPANION_U5_RUNTIME_EVENT_PERSISTENCE_FAILURE,
                        0U, now_ms);
            }
            (void)companion_u5_profile_emotion_project(
                &runtime->profile_emotion, &runtime->pending_observation.candidate_profile, now_ms,
                &output.profile_projection);
            if (output.profile_projection.valid) {
                runtime->latest_profile_projection = output.profile_projection;
                runtime->has_latest_profile_projection = true;
            }
            if (output.profile_projection.valid && output.profile_projection.emotion_fresh) {
                runtime->affect_context_sequence++;
                if (runtime->affect_context_sequence == 0U) {
                    runtime->affect_context_sequence = 1U;
                }
                output.affect_context_present = true;
                output.affect_context = (companion_uart_affect_context_frame_t){
                    .sequence = runtime->affect_context_sequence,
                    .observed_at_ms = now_ms,
                    .ttl_ms = 30000U,
                    .valence = output.profile_projection.valence,
                    .arousal = output.profile_projection.arousal,
                    .confidence = output.profile_projection.emotion_confidence,
                    .relationship_band =
                        uart_relationship_band_from_profile(output.profile_projection.trust_band),
                    .flags =
                        COMPANION_UART_AFFECT_CONTEXT_VALID | COMPANION_UART_AFFECT_CONTEXT_FRESH,
                };
            }
            if (runtime->tinyml_model != NULL &&
                companion_u5_tinyml_model_runtime_eligible(runtime->tinyml_model)) {
                companion_u5_tinyml_input_t tinyml_input = tinyml_input_from_observation(
                    &runtime->pending_observation, &output.profile_projection, &output.runtime);
                output.tinyml_present = companion_u5_tinyml_infer_with_model(
                    runtime->tinyml_model, &tinyml_input, &output.tinyml_result);
            }
        }
        /* A queued observation is an event, not a retryable command. Consume
         * it after the single bounded fusion attempt; profile replay state
         * remains the authority if a transport duplicate arrives later. */
        runtime->has_pending_observation = false;
    }
    if (runtime->has_latest_profile_identity) {
        const companion_u5_profile_emotion_result_t projection_result =
            companion_u5_profile_emotion_project(&runtime->profile_emotion,
                                                 &runtime->latest_profile_identity, now_ms,
                                                 &runtime->latest_profile_projection);
        runtime->has_latest_profile_projection = runtime->latest_profile_projection.valid;
        if (!projection_result.accepted || !runtime->has_latest_profile_projection) {
            runtime->has_latest_profile_identity = false;
        }
    }
    if (runtime->has_latest_profile_projection) {
        output.profile_projection = runtime->latest_profile_projection;
    }

    if (!runtime->publish_output(runtime->context, &output)) {
        if (runtime->fault_publisher != NULL)
            (void)companion_u5_runtime_fault_publish(
                runtime->fault_publisher, COMPANION_U5_RUNTIME_EVENT_OUTPUT_FAILURE, 0U, now_ms);
        return false;
    }

    if (processed_pending_intent) {
        runtime->validation_context = pending_validation_context;
        runtime->has_pending_intent = false;
        runtime->pending_intent_length = 0U;
        runtime->pending_intent_sequence = 0U;
        runtime->pending_intent_request_id = 0U;
        runtime->pending_intent_deadline_ms = 0U;
    }
    runtime->last_output = output;
    runtime->has_last_output = true;
    return true;
}

bool companion_u5_target_runtime_take_accepted_intent(companion_u5_target_runtime_t *runtime,
                                                      companion_uart_frame_t *intent) {
    if (runtime == NULL || intent == NULL || !runtime->initialized ||
        !runtime->has_accepted_intent) {
        return false;
    }
    *intent = runtime->accepted_intent;
    runtime->has_accepted_intent = false;
    return true;
}

bool companion_u5_target_runtime_take_accepted_movement(companion_u5_target_runtime_t *runtime,
                                                        companion_uart_movement_frame_t *movement) {
    if (runtime == NULL || movement == NULL || !runtime->initialized ||
        !runtime->has_accepted_movement) {
        return false;
    }
    *movement = runtime->accepted_movement;
    runtime->has_accepted_movement = false;
    return true;
}
