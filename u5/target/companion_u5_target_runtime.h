#ifndef COMPANION_U5_TARGET_RUNTIME_H
#define COMPANION_U5_TARGET_RUNTIME_H

#include "intent_service.h"
#include "local_info_ai.h"
#include "lvgl_ui.h"
#include "profile_emotion_persistence.h"
#include "runtime_coordinator.h"
#include "s3_observation_fusion_adapter.h"
#include "u5_tinyml_runtime.h"
#include "u5_runtime_fault_publisher.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*companion_u5_target_read_input_fn)(
    void *context, uint32_t now_ms, companion_u5_runtime_input_t *input,
    /* Complete serialized safety facts for this step. */
    companion_safety_inputs_t *safety_inputs);
typedef struct {
    companion_u5_runtime_output_t runtime;
    bool intent_present;
    companion_safety_result_t intent_result;
    uint8_t intent_decision[COMPANION_UART_DECISION_FRAME_SIZE];
    size_t intent_decision_length;
    bool observation_present;
    companion_u5_s3_fusion_result_t observation_result;
    companion_u5_profile_projection_t profile_projection;
    bool local_info_present;
    companion_u5_local_info_result_t local_info;
    bool tinyml_present;
    companion_u5_tinyml_result_t tinyml_result;
    bool affect_context_present;
    companion_uart_affect_context_frame_t affect_context;
    /* A copy of the exact decoded intent accepted during the last step. */
    bool accepted_intent_present;
    companion_uart_frame_t accepted_intent;
    bool accepted_movement_present;
    companion_uart_movement_frame_t accepted_movement;
} companion_u5_target_output_t;

typedef bool (*companion_u5_target_publish_output_fn)(void *context,
                                                      const companion_u5_target_output_t *output);

typedef struct {
    companion_u5_runtime_state_t coordinator;
    companion_u5_target_read_input_fn read_input;
    companion_u5_target_publish_output_fn publish_output;
    void *context;
    companion_u5_target_output_t last_output;
    uint8_t pending_intent[COMPANION_UART_INTENT_FRAME_SIZE];
    uint32_t pending_intent_sequence;
    uint32_t pending_intent_request_id;
    uint32_t pending_intent_deadline_ms;
    size_t pending_intent_length;
    companion_u5_s3_observation_event_t pending_observation;
    companion_u5_profile_emotion_service_t profile_emotion;
    companion_u5_profile_journal_t *profile_journal;
    companion_u5_profile_projection_t latest_profile_projection;
    companion_u5_profile_key_t latest_profile_identity;
    /* No model is active by default. Only an immutable, non-development model
     * that passed the metadata/metrics gate can be bound by the U5 owner. */
    const companion_u5_tinyml_model_info_t *tinyml_model;
    companion_u5_local_info_request_t pending_local_info;
    companion_validation_context_t validation_context;
    bool has_pending_intent;
    bool has_pending_observation;
    bool has_pending_local_info;
    bool has_latest_profile_projection;
    bool has_latest_profile_identity;
    uint32_t affect_context_sequence;
    /* Queueing refreshes policy fields but preserves its mutable replay sequence. */
    bool validation_context_initialized;
    bool initialized;
    bool has_last_output;
    bool has_accepted_intent;
    companion_uart_frame_t accepted_intent;
    bool pending_movement_present;
    companion_uart_movement_frame_t pending_movement;
    bool has_accepted_movement;
    companion_uart_movement_frame_t accepted_movement;
    bool profile_persistence_fault;
    bool owner_durable;
    companion_u5_runtime_fault_publisher_t *fault_publisher;
} companion_u5_target_runtime_t;

/*
 * Owner: the U5 application task. Adapter callbacks own all peripheral access;
 * this wrapper only serializes one input snapshot and publishes one aggregate.
 * NULL callbacks are permitted for the generated verification-only target and
 * make step return false until a reviewed adapter is supplied. No allocation,
 * blocking, or interrupt-context use is permitted. The output callback is
 * synchronous: it must copy the output before returning, and the pointer is
 * valid only for the duration of the call. A false callback result means the
 * aggregate was not published and is not recorded as last_output.
 */
bool companion_u5_target_runtime_init(companion_u5_target_runtime_t *runtime,
                                      companion_u5_target_read_input_fn read_input,
                                      companion_u5_target_publish_output_fn publish_output,
                                      void *context);

/* Optional fault sink. The runtime remains usable without a sink. */
bool companion_u5_target_runtime_bind_fault_publisher(
    companion_u5_target_runtime_t *runtime, companion_u5_runtime_fault_publisher_t *publisher);

/* Binds a reviewed production model to this runtime. It performs no model I/O
 * or inference and rejects NULL, bootstrap, incomplete, or under-metric
 * metadata. Call from the U5 application owner before queued observations. */
bool companion_u5_target_runtime_bind_tinyml_model(companion_u5_target_runtime_t *runtime,
                                                   const companion_u5_tinyml_model_info_t *model);

/* Binds the U5-owned persistence adapter and restores the newest valid record.
 * An empty/erased journal is a valid first-boot state; adapter errors are
 * retained as a runtime fault and never make stale data appear current. */
bool companion_u5_target_runtime_bind_profile_journal(companion_u5_target_runtime_t *runtime,
                                                      companion_u5_profile_journal_t *journal);

/* U5 runtime-task owner. Success follows journal write and readback. An exact
 * identity/name retry is idempotent, including after acknowledgement loss. */
companion_uart_owner_result_frame_t
companion_u5_target_runtime_provision_owner(companion_u5_target_runtime_t *runtime,
                                            const companion_uart_owner_provision_frame_t *request,
                                            uint32_t now_ms);

/* Copies one bounded serialized intent and its immutable validation metadata into the runtime.
 * The safety_inputs argument is retained for API compatibility; arbitration uses the complete
 * step-time adapter snapshot supplied by companion_u5_target_read_input_fn. */
bool companion_u5_target_runtime_queue_intent(
    companion_u5_target_runtime_t *runtime, const uint8_t *intent_bytes, size_t intent_length,
    const companion_validation_context_t *validation_context,
    const companion_safety_inputs_t *safety_inputs);

bool companion_u5_target_runtime_queue_movement(
    companion_u5_target_runtime_t *runtime, const companion_uart_movement_frame_t *movement,
    const companion_validation_context_t *validation_context,
    const companion_safety_inputs_t *safety_inputs);

/* Accepts one already CRC-verified observation from the U5 UART adapter. The
 * U5 maps and revalidates transport facts before queueing it; no S3 authority
 * claim, peripheral I/O, allocation or physical action is accepted. Call only
 * from the U5 application task, not an ISR. */
bool companion_u5_target_runtime_queue_observation(
    companion_u5_target_runtime_t *runtime, const companion_observation_frame_t *observation);

/* Queues one bounded local-information request for the next U5 task step. */
bool companion_u5_target_runtime_queue_local_info(companion_u5_target_runtime_t *runtime,
                                                  const companion_u5_local_info_request_t *request);

/* Converts U5-owned profile projection into the display-neutral status fact.
 * It never exposes the identity key, name, raw biometric data or S3 claims. */
companion_u5_lvgl_status_snapshot_t
companion_u5_target_runtime_status_snapshot(const companion_u5_target_output_t *output);

/* Returns false when an adapter, coordinator, or publisher fails. A rejected intent is
 * published as intent_result and does not make the aggregate step fail. */
bool companion_u5_target_runtime_step(companion_u5_target_runtime_t *runtime, uint32_t now_ms);

/* Consume the one-step accepted intent projection. The caller owns the
 * returned copy; no transport or actuator action occurs here. */
bool companion_u5_target_runtime_take_accepted_intent(companion_u5_target_runtime_t *runtime,
                                                      companion_uart_frame_t *intent);
bool companion_u5_target_runtime_take_accepted_movement(companion_u5_target_runtime_t *runtime,
                                                        companion_uart_movement_frame_t *movement);

#endif
