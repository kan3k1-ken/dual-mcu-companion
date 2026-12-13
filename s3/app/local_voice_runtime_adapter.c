#include "local_voice_runtime_adapter.h"

#include <stddef.h>
#include <string.h>

static companion_s3_local_voice_runtime_result_t
rejected(companion_s3_local_voice_runtime_reason_t reason) {
    return (companion_s3_local_voice_runtime_result_t){
        .accepted = false,
        .reason = reason,
        .admission = {.accepted = false,
                      .reason = COMPANION_LOCAL_VOICE_REASON_INVALID_INPUT,
                      .decision = COMPANION_LOCAL_VOICE_DECISION_REJECT,
                      .availability = COMPANION_LOCAL_VOICE_AVAILABILITY_UNAVAILABLE},
    };
}

static bool owns_reservation(const companion_local_voice_provider_t *provider,
                             const companion_local_voice_reservation_t *reservation) {
    return provider != NULL && reservation != NULL && reservation->token != 0U &&
           provider->active_reservation.token == reservation->token &&
           provider->active_reservation.instance_id == reservation->instance_id &&
           provider->active_reservation.owner == reservation->owner &&
           provider->active_reservation.resource == reservation->resource;
}

bool companion_s3_local_voice_runtime_adapter_init(
    companion_s3_local_voice_runtime_adapter_t *adapter) {
    if (adapter == NULL) {
        return false;
    }
    (void)memset(adapter, 0, sizeof(*adapter));
    adapter->state = COMPANION_S3_LOCAL_VOICE_RUNTIME_IDLE;
    adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_OK;
    companion_s3_offline_dialogue_init(&adapter->dialogue);
    return true;
}

companion_s3_local_voice_runtime_result_t companion_s3_local_voice_runtime_adapter_start(
    companion_s3_local_voice_runtime_adapter_t *adapter, companion_s3_scheduler_state_t *scheduler,
    companion_local_voice_provider_t *provider, const companion_local_voice_request_t *request) {
    companion_s3_scheduler_result_t scheduler_result;
    companion_local_voice_request_t admitted_request;
    companion_local_voice_result_t admission;
    companion_local_voice_reservation_t reservation;

    if (adapter == NULL || scheduler == NULL || provider == NULL || request == NULL) {
        return rejected(COMPANION_S3_LOCAL_VOICE_RUNTIME_INVALID_INPUT);
    }
    if (adapter->state != COMPANION_S3_LOCAL_VOICE_RUNTIME_IDLE) {
        return rejected(COMPANION_S3_LOCAL_VOICE_RUNTIME_INVALID_STATE);
    }

    scheduler_result = companion_s3_scheduler_select(scheduler, COMPANION_S3_MODE_CONVERSATION,
                                                     COMPANION_S3_SERVICE_VOICE_SESSION);
    if (!scheduler_result.accepted) {
        return rejected(COMPANION_S3_LOCAL_VOICE_RUNTIME_RESOURCE_BUSY);
    }
    if (!companion_local_voice_provider_reserve(
            provider, request->request_id, COMPANION_LOCAL_VOICE_RESOURCE_VOICE, &reservation)) {
        (void)companion_s3_scheduler_release(scheduler);
        return rejected(COMPANION_S3_LOCAL_VOICE_RUNTIME_RESOURCE_BUSY);
    }

    admitted_request = *request;
    admitted_request.reservation_token = reservation.token;
    admitted_request.reservation_instance_id = reservation.instance_id;
    admitted_request.reservation_owner = reservation.owner;
    admission = companion_local_voice_provider_admit(provider, &admitted_request);
    if (!admission.accepted) {
        companion_local_voice_provider_release(provider, &reservation);
        (void)companion_s3_scheduler_release(scheduler);
        return (companion_s3_local_voice_runtime_result_t){
            .accepted = false,
            .reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_ADMISSION_REJECTED,
            .admission = admission,
        };
    }

    adapter->reservation = reservation;
    adapter->state = COMPANION_S3_LOCAL_VOICE_RUNTIME_ACTIVE;
    return (companion_s3_local_voice_runtime_result_t){
        .accepted = true,
        .reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_OK,
        .admission = admission,
    };
}

bool companion_s3_local_voice_runtime_adapter_stop(
    companion_s3_local_voice_runtime_adapter_t *adapter, companion_s3_scheduler_state_t *scheduler,
    companion_local_voice_provider_t *provider) {
    if (adapter == NULL || scheduler == NULL || provider == NULL ||
        adapter->state != COMPANION_S3_LOCAL_VOICE_RUNTIME_ACTIVE) {
        return false;
    }
    if (scheduler->mode != COMPANION_S3_MODE_CONVERSATION ||
        scheduler->active_service != COMPANION_S3_SERVICE_VOICE_SESSION ||
        !owns_reservation(provider, &adapter->reservation)) {
        adapter->state = COMPANION_S3_LOCAL_VOICE_RUNTIME_FAULT;
        return false;
    }

    companion_local_voice_provider_release(provider, &adapter->reservation);
    if (provider->active_reservation.token != 0U || !companion_s3_scheduler_release(scheduler)) {
        adapter->state = COMPANION_S3_LOCAL_VOICE_RUNTIME_FAULT;
        return false;
    }
    adapter->reservation = (companion_local_voice_reservation_t){0};
    adapter->state = COMPANION_S3_LOCAL_VOICE_RUNTIME_IDLE;
    adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_OK;
    return true;
}

bool companion_s3_local_voice_runtime_adapter_handle_dialogue(
    companion_s3_local_voice_runtime_adapter_t *adapter, companion_s3_scheduler_state_t *scheduler,
    companion_local_voice_provider_t *provider,
    const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_callbacks_t *callbacks, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply) {
    companion_s3_offline_dialogue_projection_t projection;
    companion_s3_offline_dialogue_t dialogue_before;

    if (adapter == NULL || scheduler == NULL || provider == NULL || semantic == NULL ||
        callbacks == NULL || callbacks->query_context == NULL || callbacks->submit_tts == NULL ||
        reply == NULL || adapter->state != COMPANION_S3_LOCAL_VOICE_RUNTIME_ACTIVE) {
        if (adapter != NULL) {
            adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_INVALID_INPUT;
        }
        return false;
    }
    if (!callbacks->query_context(callbacks->context, &projection)) {
        if (!companion_s3_local_voice_runtime_adapter_stop(adapter, scheduler, provider)) {
            adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_STOP_REJECTED;
            return false;
        }
        adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_CONTEXT_UNAVAILABLE;
        return false;
    }

    dialogue_before = adapter->dialogue;
    if (!companion_s3_offline_dialogue_handle(&adapter->dialogue, semantic, &projection, now_ms,
                                              reply)) {
        if (!companion_s3_local_voice_runtime_adapter_stop(adapter, scheduler, provider)) {
            adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_STOP_REJECTED;
            return false;
        }
        adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_DIALOGUE_REJECTED;
        return false;
    }
    if (!callbacks->submit_tts(callbacks->context, reply)) {
        adapter->dialogue = dialogue_before;
        if (!companion_s3_local_voice_runtime_adapter_stop(adapter, scheduler, provider)) {
            adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_STOP_REJECTED;
            return false;
        }
        adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_TTS_REJECTED;
        return false;
    }
    if (!companion_s3_local_voice_runtime_adapter_stop(adapter, scheduler, provider)) {
        adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_STOP_REJECTED;
        return false;
    }
    adapter->last_reason = COMPANION_S3_LOCAL_VOICE_RUNTIME_OK;
    return true;
}
