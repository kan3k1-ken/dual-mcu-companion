#include "companion_contracts.h"

#include <stddef.h>

static companion_result_t companion_result(uint32_t request_id, companion_role_t role,
                                           uint32_t now_ms, bool accepted,
                                           companion_reason_t reason) {
    companion_result_t result = {
        .accepted = accepted,
        .reason = reason,
        .audit =
            {
                .request_id = request_id,
                .actor_role = role,
                .decision = accepted ? COMPANION_DECISION_ACCEPTED : COMPANION_DECISION_REJECTED,
                .event_timestamp_ms = now_ms,
            },
    };
    return result;
}

static uint32_t companion_crc32_update(uint32_t crc, uint8_t byte) {
    uint32_t bit;

    crc ^= (uint32_t)byte;
    for (bit = 0U; bit < 8U; ++bit) {
        crc = ((crc & 1U) != 0U) ? ((crc >> 1U) ^ 0xEDB88320U) : (crc >> 1U);
    }
    return crc;
}

static uint32_t companion_crc32_u32_le(uint32_t crc, uint32_t value) {
    uint32_t byte_index;

    for (byte_index = 0U; byte_index < 4U; ++byte_index) {
        crc = companion_crc32_update(crc, (uint8_t)(value >> (byte_index * 8U)));
    }
    return crc;
}

uint32_t companion_request_crc(const companion_request_t *request) {
    uint32_t crc = UINT32_MAX;

    if (request == NULL) {
        return 0U;
    }

    crc = companion_crc32_u32_le(crc, request->version);
    crc = companion_crc32_u32_le(crc, request->sequence);
    crc = companion_crc32_u32_le(crc, request->deadline_ms);
    crc = companion_crc32_u32_le(crc, request->request_id);
    crc = companion_crc32_u32_le(crc, (uint32_t)request->intent);
    crc = companion_crc32_u32_le(crc, (uint32_t)request->payload.kind);
    return crc ^ UINT32_MAX;
}

static bool companion_has_safe_payload(const companion_request_t *request) {
    return request->payload.kind == COMPANION_PAYLOAD_NONE;
}

static bool companion_has_known_intent(const companion_request_t *request) {
    return (request->intent >= COMPANION_INTENT_STOP) && (request->intent < COMPANION_INTENT_COUNT);
}

static bool companion_is_motion_intent(companion_intent_t intent) {
    return (intent == COMPANION_INTENT_DANCE) || (intent == COMPANION_INTENT_LOOK_AT) ||
           (intent == COMPANION_INTENT_MOVE_LINEAR) || (intent == COMPANION_INTENT_TURN) ||
           (intent == COMPANION_INTENT_POSE);
}

static bool companion_timestamp_is_future_or_now(uint32_t timestamp, uint32_t now_ms) {
    return (timestamp - now_ms) < COMPANION_MAX_MONOTONIC_INTERVAL_MS;
}

static bool companion_sequence_is_newer(uint32_t sequence, uint32_t last_sequence) {
    uint32_t distance = sequence - last_sequence;

    return (distance != 0U) && (distance < COMPANION_MAX_MONOTONIC_INTERVAL_MS);
}

static bool companion_elapsed_at_least(uint32_t now_ms, uint32_t then_ms, uint32_t interval_ms) {
    uint32_t elapsed = now_ms - then_ms;

    return (elapsed >= interval_ms) && (elapsed < COMPANION_MAX_MONOTONIC_INTERVAL_MS);
}

companion_result_t companion_validate_request(const companion_request_t *request,
                                              companion_validation_context_t *context) {
    if ((request == NULL) || (context == NULL)) {
        return companion_result(0U, COMPANION_ROLE_UNKNOWN, 0U, false,
                                COMPANION_REASON_SAFETY_REJECTED);
    }
    if ((request->version != COMPANION_PROTOCOL_VERSION) ||
        !companion_sequence_is_newer(request->sequence, context->last_sequence) ||
        !companion_timestamp_is_future_or_now(request->deadline_ms, context->now_ms) ||
        !companion_has_known_intent(request) || !companion_has_safe_payload(request) ||
        (request->crc != companion_request_crc(request))) {
        return companion_result(request->request_id, COMPANION_ROLE_UNKNOWN, context->now_ms, false,
                                COMPANION_REASON_SAFETY_REJECTED);
    }
    if (companion_is_motion_intent(request->intent) && !context->mobility_installed) {
        return companion_result(request->request_id, COMPANION_ROLE_UNKNOWN, context->now_ms, false,
                                COMPANION_REASON_MOBILITY_NOT_INSTALLED);
    }
    if ((request->intent == COMPANION_INTENT_HOME_REQUEST) && !context->home_configured) {
        return companion_result(request->request_id, COMPANION_ROLE_UNKNOWN, context->now_ms, false,
                                COMPANION_REASON_HOME_NOT_CONFIGURED);
    }
    context->last_sequence = request->sequence;
    return companion_result(request->request_id, COMPANION_ROLE_UNKNOWN, context->now_ms, true,
                            COMPANION_REASON_OK);
}

static bool
companion_temporary_authorization_active(const companion_permission_context_t *context) {
    return (context->now_ms - context->temporary_granted_at_ms) <
           COMPANION_TEMPORARY_AUTHORIZATION_MS;
}

static bool companion_administrator_photo_allowed(const companion_permission_context_t *context) {
    return !context->administrator_photo_has_been_taken ||
           companion_elapsed_at_least(context->now_ms, context->administrator_last_photo_at_ms,
                                      COMPANION_ADMINISTRATOR_PHOTO_INTERVAL_MS);
}

static bool companion_requires_physical_privacy(companion_resource_t resource) {
    return (resource == COMPANION_RESOURCE_CURRENT_PHOTO) ||
           (resource == COMPANION_RESOURCE_CAMERA) || (resource == COMPANION_RESOURCE_MICROPHONE);
}

companion_result_t companion_authorize(const companion_permission_request_t *request,
                                       companion_permission_context_t *context) {
    if ((request == NULL) || (context == NULL)) {
        return companion_result(0U, COMPANION_ROLE_UNKNOWN, 0U, false,
                                COMPANION_REASON_AUTH_REQUIRED);
    }
    if (companion_requires_physical_privacy(request->resource) &&
        !context->physical_privacy_enabled) {
        return companion_result(request->request_id, request->role, context->now_ms, false,
                                COMPANION_REASON_PRIVACY_DISABLED);
    }
    if ((request->role == COMPANION_ROLE_UNKNOWN) &&
        (request->resource == COMPANION_RESOURCE_GENERIC_CONVERSATION)) {
        return companion_result(request->request_id, request->role, context->now_ms, true,
                                COMPANION_REASON_OK);
    }
    if ((request->role == COMPANION_ROLE_TEMPORARY) &&
        (request->resource == COMPANION_RESOURCE_CURRENT_PHOTO) &&
        context->temporary_authorization_granted &&
        companion_temporary_authorization_active(context) &&
        !context->temporary_photo_already_used) {
        context->temporary_photo_already_used = true;
        return companion_result(request->request_id, request->role, context->now_ms, true,
                                COMPANION_REASON_OK);
    }
    if ((request->role == COMPANION_ROLE_MEMBER) &&
        (request->resource == COMPANION_RESOURCE_PERSONALIZATION) &&
        context->member_personalization_granted) {
        return companion_result(request->request_id, request->role, context->now_ms, true,
                                COMPANION_REASON_OK);
    }
    if ((request->role == COMPANION_ROLE_ADMINISTRATOR) &&
        (request->resource == COMPANION_RESOURCE_CURRENT_PHOTO) &&
        companion_administrator_photo_allowed(context)) {
        context->administrator_photo_has_been_taken = true;
        context->administrator_last_photo_at_ms = context->now_ms;
        return companion_result(request->request_id, request->role, context->now_ms, true,
                                COMPANION_REASON_OK);
    }
    return companion_result(request->request_id, request->role, context->now_ms, false,
                            COMPANION_REASON_AUTH_REQUIRED);
}
