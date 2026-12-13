#include "s3_cota_u5_trial_owner.h"

#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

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

static bool identity_valid(const companion_s3_cota_u5_trial_identity_t *identity) {
    return identity != NULL && identity->image_bytes != 0U &&
           identity->image_bytes <= COMPANION_S3_COTA_U5_TRIAL_MAX_IMAGE_BYTES &&
           identity->security_counter != 0U &&
           nonzero(identity->manifest_sha256, sizeof(identity->manifest_sha256)) &&
           nonzero(identity->admission_sha256, sizeof(identity->admission_sha256)) &&
           nonzero(identity->image_sha256, sizeof(identity->image_sha256));
}

static bool session_ready(const companion_s3_cota_u5_trial_owner_t *owner) {
    return owner != NULL && owner->config.session != NULL &&
           companion_s3_cota_session_owner_state(owner->config.session) ==
               COMPANION_S3_COTA_SESSION_ESTABLISHED;
}

static void enter_recovery(companion_s3_cota_u5_trial_owner_t *owner) {
    if (owner != NULL) {
        owner->state = COMPANION_S3_COTA_U5_TRIAL_RECOVERY;
        owner->response_length = 0U;
    }
}

static bool submit(companion_s3_cota_u5_trial_owner_t *owner, bool requery) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (!session_ready(owner) || owner->transaction == 0U || !owner->bound ||
        !companion_s3_cota_session_owner_get_session(owner->config.session, session)) {
        enter_recovery(owner);
        return false;
    }
    if (requery && memcmp(session, owner->request_session, sizeof(session)) == 0) {
        return false;
    }
    memset(owner->payload, 0, sizeof(owner->payload));
    memcpy(owner->payload, "CIT1", 4U);
    owner->payload[4] = 1U;
    owner->payload[5] = 1U;
    write32(owner->payload + 8U, owner->identity.image_bytes);
    write32(owner->payload + 12U, owner->identity.security_counter);
    memcpy(owner->payload + 16U, owner->identity.manifest_sha256, 32U);
    memcpy(owner->payload + 48U, owner->identity.admission_sha256, 32U);
    memcpy(owner->payload + 80U, owner->identity.image_sha256, 32U);
    if (!companion_s3_cota_session_owner_request(
            owner->config.session, COMPANION_S3_COTA_OP_TRIAL, owner->transaction, owner->payload,
            sizeof(owner->payload), owner->config.timeout_ms)) {
        if (companion_s3_cota_session_owner_needs_recovery(owner->config.session)) {
            enter_recovery(owner);
        } else {
            owner->state = COMPANION_S3_COTA_U5_TRIAL_FAULT;
        }
        return false;
    }
    memcpy(owner->request_session, session, sizeof(session));
    owner->error = 0U;
    owner->state =
        requery ? COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING : COMPANION_S3_COTA_U5_TRIAL_PENDING;
    return true;
}

bool companion_s3_cota_u5_trial_owner_init(companion_s3_cota_u5_trial_owner_t *owner,
                                           const companion_s3_cota_u5_trial_config_t *config) {
    if (owner == NULL || config == NULL || config->session == NULL || config->timeout_ms == 0U) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->config = *config;
    owner->state = COMPANION_S3_COTA_U5_TRIAL_IDLE;
    owner->initialized = true;
    return true;
}

bool companion_s3_cota_u5_trial_owner_bind(companion_s3_cota_u5_trial_owner_t *owner,
                                           uint32_t transaction,
                                           const companion_s3_cota_u5_trial_identity_t *identity) {
    if (owner == NULL || !owner->initialized || transaction == 0U || !identity_valid(identity) ||
        (owner->state != COMPANION_S3_COTA_U5_TRIAL_IDLE &&
         owner->state != COMPANION_S3_COTA_U5_TRIAL_RECOVERY)) {
        return false;
    }
    owner->transaction = transaction;
    owner->error = 0U;
    owner->identity = *identity;
    owner->response_length = 0U;
    memset(owner->request_session, 0, sizeof(owner->request_session));
    owner->bound = true;
    owner->state = COMPANION_S3_COTA_U5_TRIAL_IDLE;
    return true;
}

bool companion_s3_cota_u5_trial_owner_bind_recovery(
    companion_s3_cota_u5_trial_owner_t *owner, uint32_t transaction,
    const companion_s3_cota_u5_trial_identity_t *identity) {
    if (owner == NULL || owner->state != COMPANION_S3_COTA_U5_TRIAL_IDLE ||
        !companion_s3_cota_u5_trial_owner_bind(owner, transaction, identity)) {
        return false;
    }
    enter_recovery(owner);
    return true;
}

bool companion_s3_cota_u5_trial_owner_start(companion_s3_cota_u5_trial_owner_t *owner) {
    return owner != NULL && owner->initialized && owner->state == COMPANION_S3_COTA_U5_TRIAL_IDLE &&
           owner->bound && submit(owner, false);
}

bool companion_s3_cota_u5_trial_owner_requery(companion_s3_cota_u5_trial_owner_t *owner) {
    return owner != NULL && owner->initialized &&
           owner->state == COMPANION_S3_COTA_U5_TRIAL_RECOVERY && owner->bound &&
           submit(owner, true);
}

bool companion_s3_cota_u5_trial_owner_poll(companion_s3_cota_u5_trial_owner_t *owner) {
    companion_s3_cota_frame_t frame;
    size_t length = 0U;
    const uint8_t *payload;
    if (owner == NULL || !owner->initialized) {
        return false;
    }
    if (owner->state == COMPANION_S3_COTA_U5_TRIAL_IDLE ||
        owner->state == COMPANION_S3_COTA_U5_TRIAL_ARMED ||
        owner->state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_ACKED) {
        return true;
    }
    if (owner->state == COMPANION_S3_COTA_U5_TRIAL_FAULT ||
        owner->state == COMPANION_S3_COTA_U5_TRIAL_RECOVERY) {
        return false;
    }
    const bool requery = owner->state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING;
    if (!companion_s3_cota_session_owner_take_response(owner->config.session, owner->response,
                                                       sizeof(owner->response), &length)) {
        return !companion_s3_cota_session_owner_needs_recovery(owner->config.session);
    }
    owner->response_length = length;
    owner->error = 0U;
    if (!companion_s3_cota_decode(owner->response, length, &frame) ||
        frame.operation != COMPANION_S3_COTA_OP_TRIAL || frame.transaction != owner->transaction ||
        (frame.flags != 1U && frame.flags != 3U) || frame.payload == NULL) {
        owner->state = COMPANION_S3_COTA_U5_TRIAL_FAULT;
        return false;
    }
    if (frame.flags == 3U) {
        if (frame.payload_length == 2U && frame.payload[1] == 0U && frame.payload[0] >= 1U &&
            frame.payload[0] <= 12U) {
            owner->error = frame.payload[0];
            /* Install errors 3..6 represent transient prerequisites. */
            if (owner->error >= 3U && owner->error <= 6U) {
                enter_recovery(owner);
                companion_s3_cota_session_owner_invalidate(owner->config.session);
                return false;
            }
        }
        owner->state = COMPANION_S3_COTA_U5_TRIAL_FAULT;
        return false;
    }
    if (frame.payload_length != COMPANION_S3_COTA_U5_TRIAL_RESPONSE_BYTES) {
        owner->state = COMPANION_S3_COTA_U5_TRIAL_FAULT;
        return false;
    }
    payload = frame.payload;
    if (memcmp(payload, "CTR1", 4U) != 0 || payload[4] != 1U || payload[5] != 1U ||
        payload[6] != 3U || payload[7] != 0U ||
        read32(payload + 8U) != owner->identity.image_bytes ||
        read32(payload + 12U) != owner->identity.image_bytes ||
        memcmp(payload + 16U, owner->identity.image_sha256, 32U) != 0) {
        owner->state = COMPANION_S3_COTA_U5_TRIAL_FAULT;
        return false;
    }
    owner->state =
        requery ? COMPANION_S3_COTA_U5_TRIAL_REQUERY_ACKED : COMPANION_S3_COTA_U5_TRIAL_ARMED;
    return true;
}

void companion_s3_cota_u5_trial_owner_invalidate(companion_s3_cota_u5_trial_owner_t *owner) {
    if (owner != NULL && owner->initialized && owner->bound) {
        enter_recovery(owner);
    }
}

void companion_s3_cota_u5_trial_owner_reset(companion_s3_cota_u5_trial_owner_t *owner) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    memset(&owner->identity, 0, sizeof(owner->identity));
    owner->transaction = 0U;
    owner->error = 0U;
    memset(owner->request_session, 0, sizeof(owner->request_session));
    owner->response_length = 0U;
    owner->bound = false;
    owner->state = COMPANION_S3_COTA_U5_TRIAL_IDLE;
}

companion_s3_cota_u5_trial_state_t
companion_s3_cota_u5_trial_owner_state(const companion_s3_cota_u5_trial_owner_t *owner) {
    return owner == NULL || !owner->initialized ? COMPANION_S3_COTA_U5_TRIAL_RECOVERY
                                                : owner->state;
}
