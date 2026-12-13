#include "local_voice_provider.h"

#include <stddef.h>

static companion_local_voice_result_t reject(const companion_local_voice_request_t *request,
                                             companion_local_voice_reason_t reason) {
    companion_local_voice_result_t result = {0};
    result.reason = reason;
    result.decision = COMPANION_LOCAL_VOICE_DECISION_REJECT;
    result.availability = COMPANION_LOCAL_VOICE_AVAILABILITY_UNAVAILABLE;
    if (request != NULL) {
        result.request_id = request->request_id;
        result.actor_role = request->actor_role == COMPANION_LOCAL_VOICE_ACTOR_USER
                                ? COMPANION_LOCAL_VOICE_ACTOR_USER
                                : COMPANION_LOCAL_VOICE_ACTOR_UNKNOWN;
        result.monotonic_timestamp_ms = request->monotonic_timestamp_ms;
        if (request->model_loaded && request->mode == COMPANION_LOCAL_VOICE_MODE_DEGRADED) {
            result.availability = COMPANION_LOCAL_VOICE_AVAILABILITY_DEGRADED;
        } else if (request->model_loaded && (request->mode == COMPANION_LOCAL_VOICE_MODE_OFFLINE ||
                                             request->mode == COMPANION_LOCAL_VOICE_MODE_ONLINE)) {
            result.availability = COMPANION_LOCAL_VOICE_AVAILABILITY_AVAILABLE;
        }
    }
    return result;
}

static bool is_valid_resource(companion_local_voice_resource_t resource) {
    switch (resource) {
    case COMPANION_LOCAL_VOICE_RESOURCE_VOICE:
    case COMPANION_LOCAL_VOICE_RESOURCE_VISION:
    case COMPANION_LOCAL_VOICE_RESOURCE_IMAGE_UPLOAD:
        return true;
    default:
        return false;
    }
}

static bool is_valid_mode(companion_local_voice_mode_t mode) {
    switch (mode) {
    case COMPANION_LOCAL_VOICE_MODE_OFFLINE:
    case COMPANION_LOCAL_VOICE_MODE_DEGRADED:
    case COMPANION_LOCAL_VOICE_MODE_ONLINE:
        return true;
    default:
        return false;
    }
}

static bool is_valid_intent(companion_local_voice_intent_t intent) {
    switch (intent) {
    case COMPANION_LOCAL_VOICE_INTENT_LOCAL_NON_CAPTURE:
    case COMPANION_LOCAL_VOICE_INTENT_REMOTE:
    case COMPANION_LOCAL_VOICE_INTENT_CAPTURE:
    case COMPANION_LOCAL_VOICE_INTENT_LOCAL_FEEDBACK:
        return true;
    default:
        return false;
    }
}

static bool is_valid_privacy_state(companion_local_voice_privacy_state_t state) {
    switch (state) {
    case COMPANION_LOCAL_VOICE_PRIVACY_UNKNOWN:
    case COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED:
    case COMPANION_LOCAL_VOICE_PRIVACY_DISABLED:
    case COMPANION_LOCAL_VOICE_PRIVACY_EXPIRED:
    case COMPANION_LOCAL_VOICE_PRIVACY_REVOKED:
        return true;
    default:
        return false;
    }
}

static bool valid_provider(const companion_local_voice_provider_t *provider) {
    const companion_local_voice_reservation_t *reservation;

    if (provider == NULL || provider->next_token == 0U ||
        provider->instance_id != (uintptr_t)provider) {
        return false;
    }
    reservation = &provider->active_reservation;
    if (reservation->token == 0U) {
        return reservation->instance_id == 0U && reservation->owner == 0U;
    }
    return reservation->instance_id == provider->instance_id && reservation->owner != 0U &&
           is_valid_resource(reservation->resource);
}

void companion_local_voice_provider_init(companion_local_voice_provider_t *provider) {
    if (provider != NULL) {
        *provider = (companion_local_voice_provider_t){
            .active_reservation = {0},
            .next_token = 1U,
            .instance_id = (uintptr_t)provider,
        };
    }
}

bool companion_local_voice_provider_reserve(companion_local_voice_provider_t *provider,
                                            uint32_t owner,
                                            companion_local_voice_resource_t resource,
                                            companion_local_voice_reservation_t *reservation) {
    if (!valid_provider(provider) || owner == 0U || reservation == NULL ||
        !is_valid_resource(resource)) {
        return false;
    }
    if (provider->active_reservation.token != 0U) {
        if (provider->active_reservation.owner == owner &&
            provider->active_reservation.resource == resource) {
            *reservation = provider->active_reservation;
            return true;
        }
        return false;
    }
    provider->active_reservation.owner = owner;
    provider->active_reservation.instance_id = provider->instance_id;
    provider->active_reservation.resource = resource;
    provider->active_reservation.token = provider->next_token++;
    if (provider->next_token == 0U) {
        provider->next_token = 1U;
    }
    *reservation = provider->active_reservation;
    return true;
}

void companion_local_voice_provider_release(
    companion_local_voice_provider_t *provider,
    const companion_local_voice_reservation_t *reservation) {
    if (valid_provider(provider) && reservation != NULL &&
        reservation->token == provider->active_reservation.token &&
        reservation->instance_id == provider->active_reservation.instance_id &&
        reservation->owner == provider->active_reservation.owner &&
        reservation->resource == provider->active_reservation.resource) {
        provider->active_reservation = (companion_local_voice_reservation_t){0};
    }
}

companion_local_voice_result_t
companion_local_voice_provider_admit(const companion_local_voice_provider_t *provider,
                                     const companion_local_voice_request_t *request) {
    if (!valid_provider(provider) || request == NULL || request->request_id == 0U ||
        request->actor_role != COMPANION_LOCAL_VOICE_ACTOR_USER || !is_valid_mode(request->mode) ||
        !is_valid_intent(request->intent) || !is_valid_privacy_state(request->physical_privacy) ||
        !is_valid_privacy_state(request->logical_privacy)) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_INVALID_INPUT);
    }
    if (request->physical_privacy != COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED ||
        request->logical_privacy != COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_PRIVACY_REQUIRED);
    }
    if (request->intent != COMPANION_LOCAL_VOICE_INTENT_LOCAL_NON_CAPTURE &&
        request->intent != COMPANION_LOCAL_VOICE_INTENT_LOCAL_FEEDBACK) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_OFFLINE_UNSUPPORTED);
    }
    if (!request->model_loaded) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_MODEL_UNAVAILABLE);
    }
    if (request->reservation_token == 0U ||
        provider->active_reservation.token != request->reservation_token ||
        provider->active_reservation.instance_id != request->reservation_instance_id ||
        provider->active_reservation.owner != request->reservation_owner ||
        provider->active_reservation.resource != COMPANION_LOCAL_VOICE_RESOURCE_VOICE) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_RESOURCE_CONFLICT);
    }
    if (request->intent == COMPANION_LOCAL_VOICE_INTENT_LOCAL_FEEDBACK) {
        if (request->audio_duration_ms != 0U) {
            return reject(request, COMPANION_LOCAL_VOICE_REASON_AUDIO_TOO_LONG);
        }
        if (request->transcript_bytes != 0U) {
            return reject(request, COMPANION_LOCAL_VOICE_REASON_TEXT_TOO_LARGE);
        }
    } else if (request->audio_duration_ms == 0U ||
               request->audio_duration_ms > COMPANION_LOCAL_VOICE_MAX_AUDIO_MS) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_AUDIO_TOO_LONG);
    } else if (request->transcript_bytes == 0U ||
               request->transcript_bytes > COMPANION_LOCAL_VOICE_MAX_TRANSCRIPT_BYTES) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_TEXT_TOO_LARGE);
    }
    if (request->response_capacity_bytes == 0U ||
        request->response_capacity_bytes > COMPANION_LOCAL_VOICE_MAX_RESPONSE_BYTES) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_TEXT_TOO_LARGE);
    }
    if (request->turn_count == 0U || request->turn_count > COMPANION_LOCAL_VOICE_MAX_TURNS) {
        return reject(request, COMPANION_LOCAL_VOICE_REASON_TURN_LIMIT);
    }
    return (companion_local_voice_result_t){
        .accepted = true,
        .reason = COMPANION_LOCAL_VOICE_REASON_OK,
        .request_id = request->request_id,
        .actor_role = request->actor_role,
        .decision = COMPANION_LOCAL_VOICE_DECISION_ACCEPT,
        .availability = request->mode == COMPANION_LOCAL_VOICE_MODE_DEGRADED
                            ? COMPANION_LOCAL_VOICE_AVAILABILITY_DEGRADED
                            : COMPANION_LOCAL_VOICE_AVAILABILITY_AVAILABLE,
        .monotonic_timestamp_ms = request->monotonic_timestamp_ms,
    };
}
