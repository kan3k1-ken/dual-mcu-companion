#include "remote_entry_policy.h"

#include <stddef.h>

static bool elapsed(uint32_t now_ms, uint32_t then_ms, uint32_t interval_ms) {
    uint32_t delta = now_ms - then_ms;
    return delta >= interval_ms && delta < COMPANION_S3_MAX_MONOTONIC_INTERVAL_MS;
}

static bool timestamp_is_current_or_after(uint32_t now_ms, uint32_t then_ms) {
    /* Equality, including a valid zero timestamp, is a current sample. */
    return (now_ms - then_ms) < COMPANION_S3_MAX_MONOTONIC_INTERVAL_MS;
}

static bool request_id_is_strictly_newer(uint32_t candidate, uint32_t previous) {
    const uint32_t delta = candidate - previous;
    return delta != 0U && delta < COMPANION_S3_MAX_MONOTONIC_INTERVAL_MS;
}

static bool wechat_request_is_replayed(const companion_s3_remote_policy_state_t *state,
                                       const companion_s3_remote_policy_request_t *request) {
    return request->entry.channel == COMPANION_S3_REMOTE_CHANNEL_WECHAT &&
           state->wechat_request_id_seen &&
           state->wechat_request_session_id == request->session_id &&
           !request_id_is_strictly_newer(request->entry.request_id, state->last_wechat_request_id);
}

static void record_accepted_wechat_request(companion_s3_remote_policy_state_t *state,
                                           const companion_s3_remote_policy_request_t *request) {
    if (request->entry.channel == COMPANION_S3_REMOTE_CHANNEL_WECHAT) {
        state->wechat_request_id_seen = true;
        state->wechat_request_session_id = request->session_id;
        state->last_wechat_request_id = request->entry.request_id;
    }
}

static companion_s3_remote_policy_result_t reject(companion_s3_remote_reason_t reason) {
    return (companion_s3_remote_policy_result_t){
        .accepted = false,
        .reason = reason,
        .normalized = {.accepted = false, .reason = reason},
    };
}

companion_s3_remote_policy_result_t
companion_s3_remote_policy_admit(companion_s3_remote_policy_state_t *state,
                                 const companion_s3_remote_policy_request_t *request) {
    companion_s3_remote_entry_result_t normalized;

    if (state == NULL || request == NULL || request->session_id == 0U || !state->authenticated ||
        state->session_id == 0U || request->session_id != state->session_id ||
        request->entry.role != state->role ||
        !timestamp_is_current_or_after(request->now_ms, state->session_started_ms)) {
        return reject(COMPANION_S3_REMOTE_AUTH_REQUIRED);
    }
    if (elapsed(request->now_ms, state->session_started_ms, COMPANION_S3_SESSION_MAX_AGE_MS)) {
        return reject(COMPANION_S3_REMOTE_AUTH_REQUIRED);
    }

    normalized = companion_s3_remote_entry_normalize(&request->entry);
    if (!normalized.accepted) {
        return (companion_s3_remote_policy_result_t){
            .accepted = false, .reason = normalized.reason, .normalized = normalized};
    }
    if (wechat_request_is_replayed(state, request)) {
        return reject(COMPANION_S3_REMOTE_AUTH_REQUIRED);
    }
    if (request->entry.action != COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO) {
        record_accepted_wechat_request(state, request);
        return (companion_s3_remote_policy_result_t){
            .accepted = true, .reason = COMPANION_S3_REMOTE_OK, .normalized = normalized};
    }
    if (request->entry.role == COMPANION_ROLE_TEMPORARY) {
        if (request->entry.channel != COMPANION_S3_REMOTE_CHANNEL_LAN_PWA ||
            !state->temporary_photo_granted || state->temporary_photo_has_been_taken) {
            return reject(COMPANION_S3_REMOTE_ROLE_REJECTED);
        }
        state->temporary_photo_has_been_taken = true;
    } else if (request->entry.role == COMPANION_ROLE_ADMINISTRATOR) {
        const bool administrator_rate_limited =
            (state->administrator_photo_has_been_taken &&
             !elapsed(request->now_ms, state->last_administrator_photo_ms,
                      COMPANION_S3_ADMINISTRATOR_PHOTO_INTERVAL_MS)) ||
            (request->entry.channel == COMPANION_S3_REMOTE_CHANNEL_WECHAT &&
             state->wechat_photo_has_been_taken &&
             !elapsed(request->now_ms, state->last_wechat_photo_ms,
                      COMPANION_S3_WECHAT_PHOTO_INTERVAL_MS));
        if (administrator_rate_limited) {
            return reject(COMPANION_S3_REMOTE_ROLE_REJECTED);
        }
        state->administrator_photo_has_been_taken = true;
        state->last_administrator_photo_ms = request->now_ms;
        if (request->entry.channel == COMPANION_S3_REMOTE_CHANNEL_WECHAT) {
            state->wechat_photo_has_been_taken = true;
            state->last_wechat_photo_ms = request->now_ms;
        }
    } else {
        /* Member and unknown roles have no current-photo permission. */
        return reject(COMPANION_S3_REMOTE_ROLE_REJECTED);
    }
    record_accepted_wechat_request(state, request);
    return (companion_s3_remote_policy_result_t){
        .accepted = true, .reason = COMPANION_S3_REMOTE_OK, .normalized = normalized};
}
