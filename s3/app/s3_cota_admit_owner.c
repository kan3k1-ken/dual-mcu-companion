#include "s3_cota_admit_owner.h"

#include <string.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write32(uint8_t *bytes, uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static bool selection_valid(const companion_s3_cota_admit_selection_t *selection) {
    return selection != NULL && selection->bytes > 8192U && selection->transaction != 0U &&
           nonzero(selection->package, sizeof(selection->package)) &&
           nonzero(selection->policy, sizeof(selection->policy));
}

static void fail(companion_s3_cota_admit_owner_t *owner) {
    if (owner == NULL) {
        return;
    }
    if (owner->config.abort != NULL) {
        owner->config.abort(owner->config.context);
    }
    if (owner->rejection_reason == 0U) {
        memset(owner->selection.package, 0, sizeof(owner->selection.package));
        memset(owner->selection.policy, 0, sizeof(owner->selection.policy));
    }
    memset(owner->request, 0, sizeof(owner->request));
    memset(owner->response, 0, sizeof(owner->response));
    owner->request_length = 0U;
    owner->state = COMPANION_S3_COTA_ADMIT_RECOVERY;
}

bool companion_s3_cota_admit_owner_init(companion_s3_cota_admit_owner_t *owner,
                                        const companion_s3_cota_admit_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->session == NULL || config->select == NULL ||
        config->result == NULL || config->abort == NULL || config->timeout_ms == 0U) {
        return false;
    }
    *owner = (companion_s3_cota_admit_owner_t){
        .config = *config,
        .state = COMPANION_S3_COTA_ADMIT_IDLE,
        .initialized = true,
    };
    return true;
}

static bool request(companion_s3_cota_admit_owner_t *owner, uint8_t action, uint32_t now) {
    uint8_t payload[COMPANION_S3_COTA_ADMIT_REQUEST_BYTES] = {0};
    memcpy(payload, "CAD1", 4U);
    payload[4] = action; /* 1 selects; 2 only queries the exact selected package. */
    memcpy(payload + 8U, owner->selection.package, sizeof(owner->selection.package));
    write32(payload + 40U, owner->selection.bytes);
    write32(payload + 44U, owner->selection.epoch);
    memcpy(payload + 48U, owner->selection.policy, sizeof(owner->selection.policy));
    /* Sticky across invalidation: even a failed send can have reached U5. */
    owner->attempted = true;
    owner->action = action;
    owner->rejection_reason = 0U;
    memset(owner->rejected_session, 0, sizeof(owner->rejected_session));
    if (!companion_s3_cota_session_owner_request(owner->config.session, COMPANION_S3_COTA_OP_ADMIT,
                                                 owner->selection.transaction, payload,
                                                 sizeof(payload), owner->config.timeout_ms)) {
        fail(owner);
        return false;
    }
    owner->state = COMPANION_S3_COTA_ADMIT_WAIT_RESPONSE;
    owner->queried_ms = now;
    return true;
}

bool companion_s3_cota_admit_owner_start(companion_s3_cota_admit_owner_t *owner) {
    uint32_t now;
    if (owner == NULL || !owner->initialized || owner->state != COMPANION_S3_COTA_ADMIT_IDLE ||
        companion_s3_cota_session_owner_state(owner->config.session) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !owner->config.select(owner->config.context, &owner->selection) ||
        !selection_valid(&owner->selection)) {
        return false;
    }
    if (owner->config.session->config.clock == NULL ||
        !owner->config.session->config.clock(owner->config.session->config.context, &now)) {
        fail(owner);
        return false;
    }
    owner->started_ms = now;
    owner->checked = 0U;
    return request(owner, 1U, now);
}

bool companion_s3_cota_admit_owner_rearm_unstarted(companion_s3_cota_admit_owner_t *owner) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (owner == NULL || !owner->initialized || owner->attempted ||
        owner->state != COMPANION_S3_COTA_ADMIT_RECOVERY || owner->config.session == NULL ||
        !owner->config.session->authenticated ||
        companion_s3_cota_session_owner_state(owner->config.session) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->config.session, session)) {
        return false;
    }
    owner->state = COMPANION_S3_COTA_ADMIT_IDLE;
    return true;
}

bool companion_s3_cota_admit_owner_restart_durable(companion_s3_cota_admit_owner_t *owner) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint32_t now;
    if (owner == NULL || !owner->initialized || owner->config.session == NULL ||
        (owner->state != COMPANION_S3_COTA_ADMIT_IDLE &&
         owner->state != COMPANION_S3_COTA_ADMIT_RECOVERY) ||
        !owner->config.session->authenticated || owner->config.session->legacy_session ||
        companion_s3_cota_session_owner_state(owner->config.session) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->config.session, session) ||
        memcmp(session, owner->durable_retry_session, sizeof(session)) == 0 ||
        !owner->config.select(owner->config.context, &owner->selection) ||
        !selection_valid(&owner->selection) || owner->config.session->config.clock == NULL ||
        !owner->config.session->config.clock(owner->config.session->config.context, &now)) {
        return false;
    }
    /* CAD1 action 2 only reads the current U5 session's volatile worker.
     * Action 1 reopens exact verification. U5 independently rejects any
     * change to the binding and reuses the identical protected record. */
    memcpy(owner->durable_retry_session, session, sizeof(session));
    owner->started_ms = now;
    owner->checked = 0U;
    return request(owner, 1U, now);
}

bool companion_s3_cota_admit_owner_rearm_rejected(companion_s3_cota_admit_owner_t *owner,
                                                  const companion_s3_cota_admit_selection_t *bound,
                                                  bool journals_empty) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (!journals_empty || owner == NULL || !owner->initialized || !owner->attempted ||
        owner->state != COMPANION_S3_COTA_ADMIT_RECOVERY || owner->rejection_reason == 0U ||
        !nonzero(owner->rejected_session, sizeof(session)) || !selection_valid(bound) ||
        bound->transaction != owner->selection.transaction ||
        bound->bytes != owner->selection.bytes || bound->epoch != owner->selection.epoch ||
        memcmp(bound->package, owner->selection.package, sizeof(bound->package)) != 0 ||
        memcmp(bound->policy, owner->selection.policy, sizeof(bound->policy)) != 0 ||
        !owner->config.session->authenticated || owner->config.session->legacy_session ||
        companion_s3_cota_session_owner_state(owner->config.session) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(owner->config.session, session) ||
        memcmp(session, owner->rejected_session, sizeof(session)) == 0) {
        return false;
    }
    const companion_s3_cota_admit_owner_config_t config = owner->config;
    return companion_s3_cota_admit_owner_init(owner, &config);
}

static bool response_valid(const companion_s3_cota_admit_owner_t *owner,
                           const companion_s3_cota_frame_t *frame) {
    const uint8_t *payload;
    uint8_t state;
    if (owner == NULL || frame == NULL || frame->operation != COMPANION_S3_COTA_OP_ADMIT ||
        frame->flags != 1U || frame->transaction != owner->selection.transaction ||
        frame->payload == NULL || frame->payload_length != COMPANION_S3_COTA_ADMIT_RESPONSE_BYTES) {
        return false;
    }
    payload = frame->payload;
    state = payload[5];
    if (memcmp(payload, "CAR1", 4U) != 0 || payload[4] != owner->action || payload[7] != 0U ||
        memcmp(payload + 8U, owner->selection.package, sizeof(owner->selection.package)) != 0 ||
        read32(payload + 40U) != owner->selection.bytes ||
        read32(payload + 44U) != owner->selection.epoch ||
        memcmp(payload + 48U, owner->selection.policy, sizeof(owner->selection.policy)) != 0 ||
        read32(payload + 80U) > owner->selection.bytes || read32(payload + 80U) < owner->checked ||
        nonzero(payload + 84U, 4U)) {
        return false;
    }
    if (state == 3U) {
        return payload[6] >= 1U && payload[6] <= 7U && !nonzero(payload + 88U, 64U);
    }
    if (payload[6] != 0U)
        return false;
    if (state == 1U) {
        return (owner->action == 2U || read32(payload + 80U) == 0U) && !nonzero(payload + 88U, 64U);
    }
    return state == 2U && read32(payload + 80U) == owner->selection.bytes &&
           nonzero(payload + 88U, 32U) && nonzero(payload + 120U, 32U);
}

bool companion_s3_cota_admit_owner_poll(companion_s3_cota_admit_owner_t *owner) {
    size_t length = 0U;
    companion_s3_cota_frame_t frame;
    const uint8_t *payload;
    if (owner == NULL || !owner->initialized || owner->state == COMPANION_S3_COTA_ADMIT_RECOVERY) {
        return false;
    }
    if (owner->state == COMPANION_S3_COTA_ADMIT_IDLE ||
        owner->state == COMPANION_S3_COTA_ADMIT_VERIFIED) {
        return true;
    }
    uint32_t now;
    if (companion_s3_cota_session_owner_needs_recovery(owner->config.session) ||
        owner->config.session->config.clock == NULL ||
        !owner->config.session->config.clock(owner->config.session->config.context, &now) ||
        (uint32_t)(now - owner->started_ms) >= COMPANION_S3_COTA_ADMIT_DEADLINE_MS) {
        fail(owner);
        return false;
    }
    if (owner->state == COMPANION_S3_COTA_ADMIT_CHECKING) {
        if ((uint32_t)(now - owner->queried_ms) < COMPANION_S3_COTA_ADMIT_QUERY_MS ||
            companion_s3_cota_session_owner_state(owner->config.session) !=
                COMPANION_S3_COTA_SESSION_ESTABLISHED) {
            return true;
        }
        return request(owner, 2U, now);
    }
    if (!companion_s3_cota_session_owner_take_response(owner->config.session, owner->response,
                                                       sizeof(owner->response), &length)) {
        return companion_s3_cota_session_owner_state(owner->config.session) !=
               COMPANION_S3_COTA_SESSION_RECOVERY;
    }
    if (!companion_s3_cota_decode(owner->response, length, &frame) ||
        !response_valid(owner, &frame)) {
        fail(owner);
        return false;
    }
    payload = frame.payload;
    if (payload[5] == 3U) {
        owner->rejection_reason = payload[6];
        owner->checked = read32(payload + 80U);
        if (owner->config.session->authenticated && !owner->config.session->legacy_session)
            memcpy(owner->rejected_session, frame.session, sizeof(owner->rejected_session));
        fail(owner);
        return false;
    }
    if (!owner->config.result(owner->config.context, &owner->selection, payload + 88U,
                              payload + 120U, read32(payload + 80U), payload[5])) {
        fail(owner);
        return false;
    }
    owner->checked = read32(payload + 80U);
    owner->state =
        payload[5] == 2U ? COMPANION_S3_COTA_ADMIT_VERIFIED : COMPANION_S3_COTA_ADMIT_CHECKING;
    return true;
}

void companion_s3_cota_admit_owner_invalidate(companion_s3_cota_admit_owner_t *owner) {
    if (owner != NULL && owner->initialized && owner->state != COMPANION_S3_COTA_ADMIT_RECOVERY) {
        fail(owner);
    }
}

companion_s3_cota_admit_state_t
companion_s3_cota_admit_owner_state(const companion_s3_cota_admit_owner_t *owner) {
    return owner == NULL || !owner->initialized ? COMPANION_S3_COTA_ADMIT_RECOVERY : owner->state;
}

bool companion_s3_cota_admit_owner_active(const companion_s3_cota_admit_owner_t *owner) {
    const companion_s3_cota_admit_state_t state = companion_s3_cota_admit_owner_state(owner);
    return state == COMPANION_S3_COTA_ADMIT_WAIT_RESPONSE ||
           state == COMPANION_S3_COTA_ADMIT_CHECKING;
}
