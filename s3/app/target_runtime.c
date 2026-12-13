#include "target_runtime.h"
#include "uart_protocol.h"

#include <stddef.h>
#include <string.h>

static void set_degraded(companion_s3_target_runtime_t *runtime,
                         companion_s3_target_reason_t reason) {
    runtime->state = COMPANION_S3_TARGET_DEGRADED;
    runtime->last_reason = reason;
}

static bool connectivity_allows_admission(companion_s3_connectivity_t connectivity) {
    return connectivity == COMPANION_S3_CONNECTIVITY_ONLINE;
}

static bool intent_requires_lan_reservation(companion_intent_t intent) {
    return intent == COMPANION_INTENT_PHOTO_REQUEST || intent == COMPANION_INTENT_SPEAK;
}

static bool lan_reservation_matches_intent(const companion_s3_target_runtime_t *runtime,
                                           companion_intent_t intent) {
    if (runtime == NULL) {
        return false;
    }
    if (intent == COMPANION_INTENT_PHOTO_REQUEST) {
        return runtime->lan.scheduler.mode == COMPANION_S3_MODE_REMOTE_OBSERVATION &&
               runtime->lan.scheduler.active_service ==
                   COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD;
    }
    if (intent == COMPANION_INTENT_SPEAK) {
        return runtime->lan.scheduler.mode == COMPANION_S3_MODE_CONVERSATION &&
               runtime->lan.scheduler.active_service == COMPANION_S3_SERVICE_VOICE_SESSION;
    }
    return false;
}

static bool lan_scheduler_state_is_valid(const companion_s3_scheduler_state_t *scheduler) {
    if (scheduler == NULL || scheduler->mode < COMPANION_S3_MODE_STANDBY ||
        scheduler->mode >= COMPANION_S3_MODE_COUNT ||
        scheduler->active_service < COMPANION_S3_SERVICE_NONE ||
        scheduler->active_service >= COMPANION_S3_SERVICE_COUNT) {
        return false;
    }
    switch (scheduler->mode) {
    case COMPANION_S3_MODE_STANDBY:
        return scheduler->active_service == COMPANION_S3_SERVICE_NONE;
    case COMPANION_S3_MODE_CONVERSATION:
        return scheduler->active_service == COMPANION_S3_SERVICE_VOICE_SESSION;
    case COMPANION_S3_MODE_VISION:
        return scheduler->active_service == COMPANION_S3_SERVICE_VISION_INFERENCE;
    case COMPANION_S3_MODE_LOCAL_MODEL:
        return scheduler->active_service == COMPANION_S3_SERVICE_LOCAL_MODEL_INFERENCE;
    case COMPANION_S3_MODE_REMOTE_OBSERVATION:
        return scheduler->active_service == COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD;
    case COMPANION_S3_MODE_COUNT:
    default:
        return false;
    }
}

static bool lan_admission_state_is_consistent(const companion_s3_target_runtime_t *runtime) {
    if (runtime == NULL) {
        return false;
    }
    if (runtime->lan.active_request_id != 0U) {
        /* An owner token is meaningful only while the scheduler holds one
         * declared LAN high-load reservation with wire-sequence provenance.
         * This also protects the STOP path, which may bypass an unrelated but
         * valid reservation. */
        return runtime->lan.last_sequence != 0U &&
               lan_scheduler_state_is_valid(&runtime->lan.scheduler) &&
               (runtime->lan.scheduler.mode == COMPANION_S3_MODE_CONVERSATION ||
                runtime->lan.scheduler.mode == COMPANION_S3_MODE_REMOTE_OBSERVATION);
    }
    return runtime->lan.last_sequence == 0U &&
           lan_scheduler_state_is_valid(&runtime->lan.scheduler) &&
           runtime->lan.scheduler.mode == COMPANION_S3_MODE_STANDBY;
}

static bool intent_frame_fields_are_admissible(const companion_uart_frame_t *frame,
                                               uint32_t request_id) {
    return frame != NULL && frame->type == COMPANION_UART_FRAME_INTENT &&
           frame->intent >= COMPANION_INTENT_STOP && frame->intent < COMPANION_INTENT_COUNT &&
           request_id != 0U && frame->request_id == request_id && frame->sequence != 0U &&
           frame->deadline_ms != 0U;
}

static bool injected_source_is_valid(companion_s3_target_intent_source_t source) {
    return source == COMPANION_S3_TARGET_INTENT_SOURCE_ONLINE_AI ||
           source == COMPANION_S3_TARGET_INTENT_SOURCE_OFFLINE_VOICE;
}

static void clear_in_flight(companion_s3_target_runtime_t *runtime) {
    runtime->in_flight_request_id = 0U;
    runtime->in_flight_sequence = 0U;
    runtime->in_flight_source = COMPANION_S3_TARGET_INTENT_SOURCE_NONE;
}

static bool take_injected_intent(companion_s3_target_runtime_t *runtime, uint8_t *frame,
                                 size_t frame_capacity, size_t *frame_length, uint32_t *request_id,
                                 companion_s3_target_intent_source_t *source) {
    companion_s3_target_injected_intent_t *pending;

    if (runtime == NULL || frame == NULL || frame_length == NULL || request_id == NULL ||
        source == NULL || runtime->injected_count == 0U) {
        return false;
    }
    pending = &runtime->injected_intents[runtime->injected_head];
    if (pending->frame_length != COMPANION_UART_INTENT_FRAME_SIZE ||
        pending->frame_length > frame_capacity || pending->request_id == 0U ||
        !injected_source_is_valid(pending->source)) {
        return false;
    }
    (void)memcpy(frame, pending->frame, pending->frame_length);
    *frame_length = pending->frame_length;
    *request_id = pending->request_id;
    *source = pending->source;
    *pending = (companion_s3_target_injected_intent_t){0};
    runtime->injected_head =
        (uint8_t)((runtime->injected_head + 1U) % COMPANION_S3_TARGET_INJECTED_INTENT_CAPACITY);
    --runtime->injected_count;
    return true;
}

static bool drain_queued_intents(companion_s3_target_runtime_t *runtime);
static bool release_staged_lan_reservation(companion_s3_target_runtime_t *runtime);

static bool poll_u5_decision(companion_s3_target_runtime_t *runtime) {
    uint8_t frame[COMPANION_UART_DECISION_FRAME_SIZE];
    companion_uart_decision_frame_t decision;
    size_t frame_length = 0U;
    companion_s3_target_decision_read_result_t read_result;
    uint32_t request_id;

    if (runtime == NULL || runtime->config.read_decision == NULL) {
        return true;
    }
    read_result =
        runtime->config.read_decision(runtime->config.context, frame, sizeof(frame), &frame_length);
    if (read_result == COMPANION_S3_TARGET_DECISION_READ_EMPTY) {
        return true;
    }
    if (read_result != COMPANION_S3_TARGET_DECISION_READ_FRAME ||
        companion_uart_decode_decision(frame, frame_length, &decision) != COMPANION_UART_OK) {
        runtime->invalid_decision_count++;
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    request_id = runtime->in_flight_request_id;
    if (request_id == 0U || runtime->in_flight_sequence == 0U ||
        decision.request_id != request_id || decision.sequence != runtime->in_flight_sequence) {
        runtime->invalid_decision_count++;
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    companion_s3_target_decision_t application_decision = {
        .sequence = decision.sequence,
        .request_id = decision.request_id,
        .accepted = decision.accepted,
        .reason = decision.reason,
    };
    if (runtime->config.publish_decision != NULL &&
        !runtime->config.publish_decision(runtime->config.context, request_id,
                                          &application_decision)) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    runtime->last_decision = application_decision;
    runtime->has_last_decision = true;
    return companion_s3_target_runtime_complete_intent(runtime, request_id, true);
}

static bool release_lan_admission(companion_s3_target_runtime_t *runtime, uint32_t request_id) {
    if (runtime == NULL || request_id == 0U) {
        return false;
    }
    if (runtime->lan.active_request_id == 0U) {
        return true;
    }
    if (runtime->lan.active_request_id != request_id) {
        return true;
    }
    if (!companion_s3_scheduler_release(&runtime->lan.scheduler)) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED);
        return false;
    }
    runtime->lan.active_request_id = 0U;
    runtime->lan.last_sequence = 0U;
    return true;
}

static bool cancel_queued_admission(companion_s3_target_runtime_t *runtime) {
    if (runtime == NULL) {
        return false;
    }
    /* A connectivity/privacy revocation must not call take_intent while the
     * snapshot is unavailable or non-admissible. A target queue adapter that
     * owns queued reservations must cancel them without handing new work to
     * this runtime. Initialization rejects an absent boundary; retain the
     * defensive failure if the public configuration is changed later. */
    if (runtime->config.cancel_queued_intents != NULL) {
        if (!runtime->config.cancel_queued_intents(runtime->config.context)) {
            set_degraded(runtime, COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED);
            return false;
        }
    } else {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED);
        return false;
    }
    return release_staged_lan_reservation(runtime);
}

bool companion_s3_target_runtime_init(companion_s3_target_runtime_t *runtime,
                                      const companion_s3_target_runtime_config_t *config) {
    if (runtime == NULL || config == NULL || config->start_lan == NULL ||
        config->begin_stop_lan == NULL || config->stop_lan == NULL) {
        return false;
    }
    if ((config->take_intent != NULL || config->forward_intent != NULL) &&
        config->complete_intent == NULL) {
        return false;
    }
    /* A queue source and downstream U5 forwarding boundary are an atomic
     * admission contract. Accepting one without the other could consume a
     * valid S3 intent without invoking the required safety arbitration. */
    if ((config->take_intent == NULL) != (config->forward_intent == NULL)) {
        return false;
    }
    /* A U5 decision is authoritative only when the S3 runtime can publish it
     * to the originating application path. Accepting a reader without that
     * sink would silently discard an allow/reject result after the request is
     * released. */
    if ((config->read_decision == NULL) != (config->publish_decision == NULL)) {
        return false;
    }
    /* Intent admission is only safe when the runtime can refresh the
     * connectivity fact and revoke queued ownership if that fact changes.
     * Storage-only lifecycle instances do not admit or forward intents. */
    if ((config->take_intent != NULL || config->forward_intent != NULL) &&
        (config->read_connectivity == NULL || config->cancel_queued_intents == NULL)) {
        return false;
    }

    (void)memset(runtime, 0, sizeof(*runtime));
    runtime->config = *config;
    if (!companion_s3_scheduler_init(&runtime->scheduler)) {
        return false;
    }
    companion_s3_local_model_provider_init(&runtime->local_model);
    companion_local_voice_provider_init(&runtime->local_voice);
    if (!companion_s3_local_voice_runtime_adapter_init(&runtime->local_voice_runtime)) {
        return false;
    }
    companion_s3_storage_init(&runtime->storage);
    companion_s3_storage_target_adapter_init(&runtime->storage_adapter, &runtime->storage,
                                             &(const companion_s3_storage_target_backend_t){
                                                 .context = config->context,
                                                 .read_mount_facts = config->read_storage_facts,
                                                 .begin_write = config->begin_storage_write,
                                                 .write_chunk = config->write_storage_chunk,
                                                 .commit_write = config->commit_storage_write,
                                                 .abort_write = config->abort_storage_write,
                                                 .recover = config->recover_storage,
                                             });
    companion_s3_lan_http_runtime_init(&runtime->lan);
    runtime->agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
    runtime->state = COMPANION_S3_TARGET_INITIALIZED;
    runtime->last_reason = COMPANION_S3_TARGET_REASON_INITIALIZED;
    runtime->initialized = true;
    return true;
}

bool companion_s3_target_runtime_capability_snapshot(
    const companion_s3_target_runtime_t *runtime,
    companion_s3_target_capability_snapshot_t *snapshot) {
    if (runtime == NULL || snapshot == NULL || !runtime->initialized) {
        return false;
    }
    if (runtime->state < COMPANION_S3_TARGET_STOPPED ||
        runtime->state > COMPANION_S3_TARGET_DEGRADED ||
        runtime->last_reason < COMPANION_S3_TARGET_REASON_NONE ||
        runtime->last_reason > COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED ||
        runtime->agent.connectivity < COMPANION_S3_CONNECTIVITY_UNKNOWN ||
        runtime->agent.connectivity > COMPANION_S3_CONNECTIVITY_ONLINE ||
        runtime->local_model.availability < COMPANION_S3_MODEL_AVAILABILITY_UNAVAILABLE ||
        runtime->local_model.availability > COMPANION_S3_MODEL_AVAILABILITY_AVAILABLE ||
        runtime->local_voice_runtime.state < COMPANION_S3_LOCAL_VOICE_RUNTIME_IDLE ||
        runtime->local_voice_runtime.state > COMPANION_S3_LOCAL_VOICE_RUNTIME_FAULT ||
        runtime->scheduler.active_service < COMPANION_S3_SERVICE_NONE ||
        runtime->scheduler.active_service >= COMPANION_S3_SERVICE_COUNT) {
        return false;
    }
    *snapshot = (companion_s3_target_capability_snapshot_t){
        .valid = true,
        .lan_started = runtime->lan_started,
        .connectivity = runtime->agent.connectivity,
        .storage_mounted = companion_s3_storage_is_mounted(&runtime->storage),
        .storage_degraded = companion_s3_storage_is_degraded(&runtime->storage),
        .local_model_availability = runtime->local_model.availability,
        .local_voice_availability =
            runtime->local_voice_runtime.state == COMPANION_S3_LOCAL_VOICE_RUNTIME_ACTIVE
                ? COMPANION_LOCAL_VOICE_AVAILABILITY_AVAILABLE
                : COMPANION_LOCAL_VOICE_AVAILABILITY_UNAVAILABLE,
        .local_voice_state = runtime->local_voice_runtime.state,
        .high_load_reserved = runtime->scheduler.active_service != COMPANION_S3_SERVICE_NONE,
        .admission_quiesced =
            runtime->lan_stopping || runtime->state == COMPANION_S3_TARGET_STOPPED,
        .target_state = runtime->state,
        .reason = runtime->last_reason,
    };
    return true;
}

bool companion_s3_target_runtime_maintenance_idle(const companion_s3_target_runtime_t *runtime) {
    if (runtime == NULL || !runtime->initialized || !runtime->lan_started ||
        runtime->lan_stopping || runtime->step_count == 0U ||
        runtime->config.read_connectivity == NULL ||
        runtime->config.cancel_queued_intents == NULL || runtime->in_flight_request_id != 0U ||
        runtime->in_flight_sequence != 0U ||
        runtime->in_flight_source != COMPANION_S3_TARGET_INTENT_SOURCE_NONE ||
        runtime->pending_release_request_id != 0U || runtime->injected_count != 0U ||
        runtime->lan.active_request_id != 0U || runtime->lan.last_sequence != 0U ||
        runtime->scheduler.mode != COMPANION_S3_MODE_STANDBY ||
        runtime->scheduler.active_service != COMPANION_S3_SERVICE_NONE ||
        runtime->lan.scheduler.mode != COMPANION_S3_MODE_STANDBY ||
        runtime->lan.scheduler.active_service != COMPANION_S3_SERVICE_NONE ||
        runtime->local_voice_runtime.state == COMPANION_S3_LOCAL_VOICE_RUNTIME_FAULT) {
        return false;
    }
    if (runtime->state == COMPANION_S3_TARGET_READY) {
        return runtime->agent.connectivity == COMPANION_S3_CONNECTIVITY_ONLINE &&
               (runtime->last_reason == COMPANION_S3_TARGET_REASON_TICK ||
                runtime->last_reason == COMPANION_S3_TARGET_REASON_COMPLETED);
    }
    /* update_connectivity reports this reason only after cancellation and
     * reservation release succeeded. The step still rejects LAN admission;
     * a known OFFLINE/DEGRADED network is not a local USB maintenance fault.
     * Unknown facts, transport/completion faults and retained owners refuse. */
    return runtime->state == COMPANION_S3_TARGET_DEGRADED &&
           runtime->last_reason == COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE &&
           (runtime->agent.connectivity == COMPANION_S3_CONNECTIVITY_OFFLINE ||
            runtime->agent.connectivity == COMPANION_S3_CONNECTIVITY_DEGRADED);
}

bool companion_s3_target_runtime_mount_storage(companion_s3_target_runtime_t *runtime) {
    companion_s3_storage_result_t result;

    if (runtime == NULL || !runtime->initialized) {
        return false;
    }
    result = companion_s3_storage_target_adapter_mount(&runtime->storage_adapter);
    if (!result.accepted) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    return true;
}

bool companion_s3_target_runtime_write_storage(companion_s3_target_runtime_t *runtime,
                                               const uint8_t *data, size_t length) {
    companion_s3_storage_result_t result;

    if (runtime == NULL || !runtime->initialized) {
        return false;
    }
    result = companion_s3_storage_target_adapter_write(&runtime->storage_adapter, data, length);
    if (!result.accepted && result.reason == COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED) {
        runtime->state = COMPANION_S3_TARGET_DEGRADED;
        runtime->last_reason = COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE;
    }
    return result.accepted;
}

bool companion_s3_target_runtime_submit_intent(companion_s3_target_runtime_t *runtime,
                                               companion_s3_target_intent_source_t source,
                                               const uint8_t *frame, size_t frame_length,
                                               uint32_t request_id) {
    companion_uart_frame_t decoded;
    uint8_t tail;
    uint8_t index;

    if (runtime == NULL || !runtime->initialized || !injected_source_is_valid(source) ||
        frame == NULL || frame_length != COMPANION_UART_INTENT_FRAME_SIZE || request_id == 0U ||
        companion_uart_decode_intent(frame, frame_length, &decoded) != COMPANION_UART_OK ||
        !intent_frame_fields_are_admissible(&decoded, request_id) ||
        runtime->injected_count >= COMPANION_S3_TARGET_INJECTED_INTENT_CAPACITY ||
        runtime->in_flight_request_id == request_id) {
        return false;
    }
    for (index = 0U; index < runtime->injected_count; ++index) {
        const uint8_t pending_index = (uint8_t)((runtime->injected_head + index) %
                                                COMPANION_S3_TARGET_INJECTED_INTENT_CAPACITY);
        if (runtime->injected_intents[pending_index].request_id == request_id) {
            return false;
        }
    }
    tail = (uint8_t)((runtime->injected_head + runtime->injected_count) %
                     COMPANION_S3_TARGET_INJECTED_INTENT_CAPACITY);
    runtime->injected_intents[tail] = (companion_s3_target_injected_intent_t){
        .frame_length = frame_length,
        .request_id = request_id,
        .source = source,
    };
    (void)memcpy(runtime->injected_intents[tail].frame, frame, frame_length);
    ++runtime->injected_count;
    return true;
}

bool companion_s3_target_runtime_start(companion_s3_target_runtime_t *runtime) {
    if (runtime == NULL || !runtime->initialized ||
        runtime->state != COMPANION_S3_TARGET_INITIALIZED || runtime->lan_started) {
        return false;
    }
    runtime->lan_start_attempted = true;
    if (!runtime->config.start_lan(runtime->config.context, &runtime->lan)) {
        if (runtime->config.is_lan_attached != NULL) {
            runtime->lan_start_attempted = runtime->config.is_lan_attached(runtime->config.context);
        }
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_START_REJECTED);
        return false;
    }
    runtime->lan_started = true;
    runtime->state = COMPANION_S3_TARGET_READY;
    runtime->last_reason = COMPANION_S3_TARGET_REASON_STARTED;
    return true;
}

static bool update_connectivity(companion_s3_target_runtime_t *runtime) {
    companion_s3_connectivity_t connectivity;
    const bool recovering_connectivity =
        runtime->state == COMPANION_S3_TARGET_DEGRADED &&
        runtime->last_reason == COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE;

    if (runtime->config.read_connectivity == NULL) {
        /* Do not retain an earlier ONLINE observation when the configured
         * connectivity authority disappears after initialization. */
        runtime->agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        runtime->lan.agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        if (!cancel_queued_admission(runtime)) {
            return false;
        }
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE);
        return false;
    }
    if (!runtime->config.read_connectivity(runtime->config.context, &connectivity)) {
        /* Admission must not retain a previously observed ONLINE value after
         * the current connectivity snapshot becomes unavailable. Queued
         * reservations are drained only when no request is in flight; any
         * remaining LAN-owned staged reservation is released locally. */
        runtime->agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        runtime->lan.agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        if (!cancel_queued_admission(runtime)) {
            return false;
        }
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE);
        return false;
    }
    if (!companion_s3_lan_http_runtime_set_connectivity(&runtime->lan, connectivity)) {
        runtime->agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        runtime->lan.agent.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        if (!cancel_queued_admission(runtime)) {
            return false;
        }
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE);
        return false;
    }
    runtime->agent.connectivity = connectivity;
    if (!connectivity_allows_admission(connectivity)) {
        /* A valid OFFLINE, DEGRADED, or UNKNOWN snapshot is a revocation of
         * LAN forwarding authority. Drain the one-item queue before the step
         * returns so work admitted under the previous fact set cannot be
         * forwarded after the snapshot changes. */
        if (!cancel_queued_admission(runtime)) {
            return false;
        }
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE);
        return false;
    }
    if (recovering_connectivity) {
        runtime->state = COMPANION_S3_TARGET_READY;
    }
    return true;
}

static bool reject_without_transport(companion_s3_target_runtime_t *runtime, uint32_t request_id) {
    runtime->rejected_intent_count++;
    if (request_id == 0U) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    if (runtime->config.complete_intent == NULL ||
        !runtime->config.complete_intent(runtime->config.context, request_id)) {
        runtime->pending_release_request_id = request_id;
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED);
        return false;
    }
    if (!release_lan_admission(runtime, request_id)) {
        return false;
    }
    set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
    return false;
}

/* Releases an adapter-owned reservation without interpreting downstream
 * transport status. Shutdown uses this boundary for both queued and in-flight
 * requests so a cancellation cannot be mistaken for a failed release. */
static bool release_intent_reservation(companion_s3_target_runtime_t *runtime,
                                       uint32_t request_id) {
    if (runtime == NULL || !runtime->initialized || request_id == 0U ||
        runtime->config.complete_intent == NULL ||
        !runtime->config.complete_intent(runtime->config.context, request_id)) {
        if (runtime != NULL) {
            set_degraded(runtime, COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED);
        }
        return false;
    }
    return true;
}

/* A queue adapter transfers ownership of a reservation when take_intent
 * returns TAKEN. Retain its request ID until completion succeeds. */
static bool retry_pending_release(companion_s3_target_runtime_t *runtime) {
    const uint32_t request_id = runtime->pending_release_request_id;

    if (request_id == 0U) {
        return true;
    }
    if (!release_intent_reservation(runtime, request_id)) {
        return false;
    }
    if (!release_lan_admission(runtime, request_id)) {
        return false;
    }
    runtime->pending_release_request_id = 0U;
    /* A completion callback can fail transiently after ownership has moved
     * out of the queue. Once the retry proves the reservation is released,
     * restore admission only when that completion failure was the sole
     * degraded condition. Transport and connectivity failures remain closed. */
    if (runtime->state == COMPANION_S3_TARGET_DEGRADED &&
        runtime->last_reason == COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED) {
        runtime->state = COMPANION_S3_TARGET_READY;
        runtime->last_reason = COMPANION_S3_TARGET_REASON_COMPLETED;
    }
    return true;
}

static bool drain_queued_intents(companion_s3_target_runtime_t *runtime) {
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t frame_length;
    uint32_t request_id;
    if (runtime == NULL || runtime->config.take_intent == NULL) {
        return true;
    }
    if (!retry_pending_release(runtime)) {
        return false;
    }
    for (;;) {
        frame_length = 0U;
        request_id = 0U;
        const companion_s3_target_take_result_t take_result = runtime->config.take_intent(
            runtime->config.context, frame, sizeof(frame), &frame_length, &request_id);
        if (take_result == COMPANION_S3_TARGET_TAKE_BUSY && request_id == 0U &&
            frame_length == 0U) {
            runtime->last_reason = COMPANION_S3_TARGET_REASON_TRANSPORT_BUSY;
            return false;
        }
        if (take_result == COMPANION_S3_TARGET_TAKE_EMPTY) {
            /* TAKE_EMPTY must not transfer adapter ownership. A nonzero
             * request ID contradicts that contract and must be released
             * before shutdown can detach the LAN boundary. */
            if (request_id != 0U) {
                return reject_without_transport(runtime, request_id);
            }
            return true;
        }
        if (take_result != COMPANION_S3_TARGET_TAKE_TAKEN) {
            /* A target adapter may have dequeued an item and still report an
             * unlock/validation error. A nonzero ID is an ownership transfer,
             * not an empty queue; retain it if completion cannot acknowledge
             * the release yet. */
            if (request_id != 0U) {
                if (!release_intent_reservation(runtime, request_id)) {
                    runtime->pending_release_request_id = request_id;
                    return false;
                }
                if (!release_lan_admission(runtime, request_id)) {
                    runtime->pending_release_request_id = request_id;
                    return false;
                }
            }
            set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
            return false;
        }
        if (request_id == 0U || frame_length != COMPANION_UART_INTENT_FRAME_SIZE) {
            if (request_id != 0U && !release_intent_reservation(runtime, request_id)) {
                runtime->pending_release_request_id = request_id;
                return false;
            }
            if (request_id != 0U && !release_lan_admission(runtime, request_id)) {
                runtime->pending_release_request_id = request_id;
                return false;
            }
            set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
            return false;
        }
        if (!release_intent_reservation(runtime, request_id)) {
            runtime->pending_release_request_id = request_id;
            return false;
        }
        if (!release_lan_admission(runtime, request_id)) {
            runtime->pending_release_request_id = request_id;
            return false;
        }
    }
}

/* Connectivity failure closes admission and cancels a reservation that has
 * been accepted by the LAN runtime but has not entered downstream transport.
 * A matching request already in flight retains ownership until its completion
 * or stop path reports the terminal result; an unrelated staged reservation
 * is still released immediately. */
static bool release_staged_lan_reservation(companion_s3_target_runtime_t *runtime) {
    uint32_t request_id;

    if (runtime == NULL) {
        return false;
    }
    if (runtime->lan.active_request_id == 0U ||
        runtime->lan.active_request_id == runtime->in_flight_request_id) {
        return true;
    }
    request_id = runtime->lan.active_request_id;
    if (!companion_s3_lan_http_runtime_release(&runtime->lan, request_id)) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED);
        return false;
    }
    return true;
}

bool companion_s3_target_runtime_step(companion_s3_target_runtime_t *runtime) {
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    companion_uart_frame_t decoded_frame;
    size_t frame_length = 0U;
    uint32_t request_id = 0U;
    bool connectivity_ok;
    companion_s3_target_intent_source_t source = COMPANION_S3_TARGET_INTENT_SOURCE_NONE;

    if (runtime == NULL || !runtime->initialized || !runtime->lan_started ||
        runtime->lan_stopping ||
        (runtime->state != COMPANION_S3_TARGET_READY &&
         runtime->state != COMPANION_S3_TARGET_DEGRADED)) {
        if (runtime != NULL) {
            runtime->last_reason = COMPANION_S3_TARGET_REASON_INVALID_STATE;
        }
        return false;
    }

    runtime->step_count++;
    connectivity_ok = update_connectivity(runtime);
    if (!retry_pending_release(runtime)) {
        return false;
    }
    if (!poll_u5_decision(runtime)) {
        return false;
    }
    /* Only a fresh ONLINE snapshot may recover an admission closure caused
     * by unavailable connectivity. Other degraded reasons require their own
     * terminal completion or lifecycle recovery path before new work can
     * cross the dual-board transport boundary. */
    if (runtime->state == COMPANION_S3_TARGET_DEGRADED &&
        runtime->last_reason != COMPANION_S3_TARGET_REASON_CONNECTIVITY_UNAVAILABLE) {
        return false;
    }
    if (runtime->in_flight_request_id != 0U) {
        if (!connectivity_ok &&
            runtime->in_flight_source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN) {
            return false;
        }
        runtime->last_reason = COMPANION_S3_TARGET_REASON_TICK;
        return true;
    }
    /* LAN admission depends on a current ONLINE fact. A previously admitted
     * local voice command does not: it remains an S3-local input and still
     * crosses the same U5 safety boundary while Wi-Fi is unavailable. */
    if (!connectivity_ok && (runtime->injected_count == 0U ||
                             runtime->injected_intents[runtime->injected_head].source !=
                                 COMPANION_S3_TARGET_INTENT_SOURCE_OFFLINE_VOICE)) {
        return false;
    }
    if (runtime->injected_count == 0U && runtime->config.take_intent == NULL) {
        runtime->last_reason = COMPANION_S3_TARGET_REASON_TICK;
        return true;
    }
    companion_s3_target_take_result_t take_result;

    if (runtime->injected_count > 0U) {
        if (!take_injected_intent(runtime, frame, sizeof(frame), &frame_length, &request_id,
                                  &source)) {
            set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
            return false;
        }
        take_result = COMPANION_S3_TARGET_TAKE_TAKEN;
    } else {
        take_result = runtime->config.take_intent(runtime->config.context, frame, sizeof(frame),
                                                  &frame_length, &request_id);
        source = COMPANION_S3_TARGET_INTENT_SOURCE_LAN;
    }
    if (take_result == COMPANION_S3_TARGET_TAKE_BUSY && request_id == 0U && frame_length == 0U) {
        runtime->last_reason = COMPANION_S3_TARGET_REASON_TRANSPORT_BUSY;
        return false;
    }
    if (take_result == COMPANION_S3_TARGET_TAKE_EMPTY) {
        /* TAKE_EMPTY must not transfer a reservation. A nonzero request ID
         * contradicts that contract, so release it before failing closed. */
        if (request_id != 0U) {
            return reject_without_transport(runtime, request_id);
        }
        runtime->last_reason = COMPANION_S3_TARGET_REASON_TICK;
        return true;
    }
    if (take_result != COMPANION_S3_TARGET_TAKE_TAKEN) {
        if (request_id != 0U) {
            return reject_without_transport(runtime, request_id);
        }
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    if (request_id == 0U || frame_length != COMPANION_UART_INTENT_FRAME_SIZE ||
        companion_uart_decode_intent(frame, frame_length, &decoded_frame) != COMPANION_UART_OK ||
        !intent_frame_fields_are_admissible(&decoded_frame, request_id)) {
        return reject_without_transport(runtime, request_id);
    }
    if (source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN &&
        !lan_admission_state_is_consistent(runtime)) {
        return reject_without_transport(runtime, request_id);
    }
    /* Sequence provenance belongs only to the active LAN admission owner.
     * An unrelated reservation must not block STOP from reaching the
     * dual-board safety boundary. */
    if (source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN &&
        runtime->lan.active_request_id == request_id &&
        (runtime->lan.last_sequence == 0U ||
         decoded_frame.sequence != runtime->lan.last_sequence)) {
        return reject_without_transport(runtime, request_id);
    }
    /* The LAN runtime exposes one active admission at a time. A queued
     * request that is not that owner must be released before forwarding,
     * except for STOP. STOP has no high-load reservation and must reach the
     * dual-board safety boundary even while unrelated LAN work is reserved. */
    if (source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN && runtime->lan.active_request_id != 0U &&
        runtime->lan.active_request_id != request_id &&
        decoded_frame.intent != COMPANION_INTENT_STOP) {
        return reject_without_transport(runtime, request_id);
    }
    /* An active LAN request always denotes a reservation for a specific
     * high-load intent. It cannot authorize a different wire intent just
     * because its request ID and sequence still match. */
    if (source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN &&
        runtime->lan.active_request_id == request_id &&
        !lan_reservation_matches_intent(runtime, decoded_frame.intent)) {
        return reject_without_transport(runtime, request_id);
    }
    if (source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN &&
        intent_requires_lan_reservation(decoded_frame.intent) &&
        runtime->lan.active_request_id != request_id) {
        return reject_without_transport(runtime, request_id);
    }
    if (runtime->config.forward_intent != NULL &&
        runtime->config.forward_intent(runtime->config.context, frame, frame_length, request_id)) {
        runtime->in_flight_request_id = request_id;
        runtime->in_flight_sequence = decoded_frame.sequence;
        runtime->in_flight_source = source;
        runtime->last_reason = COMPANION_S3_TARGET_REASON_FORWARDED;
        return true;
    }
    if (source != COMPANION_S3_TARGET_INTENT_SOURCE_LAN) {
        runtime->rejected_intent_count++;
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    return reject_without_transport(runtime, request_id);
}

bool companion_s3_target_runtime_complete_intent(companion_s3_target_runtime_t *runtime,
                                                 uint32_t request_id, bool transport_succeeded) {
    if (runtime == NULL || !runtime->initialized || request_id == 0U ||
        runtime->in_flight_request_id != request_id ||
        runtime->in_flight_source == COMPANION_S3_TARGET_INTENT_SOURCE_NONE) {
        return false;
    }
    if (runtime->in_flight_source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN) {
        if (!release_intent_reservation(runtime, request_id)) {
            return false;
        }
        if (!release_lan_admission(runtime, request_id)) {
            return false;
        }
    }
    clear_in_flight(runtime);
    if (!transport_succeeded) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE);
        return false;
    }
    runtime->state = COMPANION_S3_TARGET_READY;
    runtime->last_reason = COMPANION_S3_TARGET_REASON_COMPLETED;
    return true;
}

bool companion_s3_target_runtime_stop(companion_s3_target_runtime_t *runtime) {
    bool stopped;
    bool transport_cancellation = false;
    bool lan_cleanup_required;

    if (runtime == NULL || !runtime->initialized) {
        return false;
    }
    if (runtime->state == COMPANION_S3_TARGET_STOPPED) {
        return true;
    }
    lan_cleanup_required = runtime->lan_started || runtime->lan_start_attempted;
    if (lan_cleanup_required && !runtime->lan_stopping) {
        if (!runtime->config.begin_stop_lan(runtime->config.context)) {
            set_degraded(runtime, COMPANION_S3_TARGET_REASON_STOP_REJECTED);
            return false;
        }
        runtime->lan_stopping = true;
    }
    if (!retry_pending_release(runtime)) {
        return false;
    }
    if (runtime->in_flight_request_id != 0U) {
        const uint32_t request_id = runtime->in_flight_request_id;
        if (runtime->in_flight_source == COMPANION_S3_TARGET_INTENT_SOURCE_LAN) {
            if (!release_intent_reservation(runtime, request_id)) {
                return false;
            }
            if (!release_lan_admission(runtime, request_id)) {
                return false;
            }
        }
        clear_in_flight(runtime);
        transport_cancellation = true;
    }
    if (!drain_queued_intents(runtime)) {
        return false;
    }
    if (!lan_cleanup_required) {
        runtime->lan_stopping = false;
        runtime->state = COMPANION_S3_TARGET_STOPPED;
        runtime->last_reason = transport_cancellation
                                   ? COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE
                                   : COMPANION_S3_TARGET_REASON_COMPLETED;
        return true;
    }
    stopped = runtime->config.stop_lan(runtime->config.context);
    if (!stopped) {
        set_degraded(runtime, COMPANION_S3_TARGET_REASON_STOP_REJECTED);
        return false;
    }
    runtime->lan_started = false;
    runtime->lan_start_attempted = false;
    runtime->lan_stopping = false;
    runtime->state = COMPANION_S3_TARGET_STOPPED;
    runtime->last_reason = transport_cancellation ? COMPANION_S3_TARGET_REASON_TRANSPORT_UNAVAILABLE
                                                  : COMPANION_S3_TARGET_REASON_COMPLETED;
    return true;
}
