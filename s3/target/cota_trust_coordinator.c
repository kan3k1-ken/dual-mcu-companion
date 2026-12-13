#include "cota_trust_coordinator.h"
#include "mbedtls/sha256.h"
#include <limits.h>
#include <string.h>

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4U; ++i) {
        p[i] = (uint8_t)(value >> (8U * i));
    }
}
static bool policy_hash(companion_cota_trust_coordinator_t *o, const companion_cota_trust_t *policy,
                        uint8_t hash[32]) {
    size_t bytes;
    return companion_cota_trust_encode(policy, o->workspace.encoded_policy,
                                       sizeof(o->workspace.encoded_policy), &bytes) &&
           mbedtls_sha256(o->workspace.encoded_policy, bytes, hash, 0) == 0;
}
static bool recovery(companion_cota_trust_coordinator_t *o) {
    o->peer.valid = false;
    o->pending = false;
    o->state = COMPANION_COTA_TRUST_COORD_RECOVERY;
    return false;
}
static bool local_matches(companion_cota_trust_coordinator_t *o,
                          companion_cota_trust_status_t *status) {
    if (!companion_cota_trust_nvs_status(o->store, status)) {
        return false;
    }
    const bool predecessor =
        status->policy_epoch == o->identity.predecessor_epoch &&
        memcmp(status->policy_sha256, o->identity.predecessor_sha256, 32U) == 0;
    const bool target = status->policy_epoch == o->identity.target_epoch &&
                        memcmp(status->policy_sha256, o->identity.target_sha256, 32U) == 0;
    if (status->phase == COMPANION_COTA_TRUST_IDLE) {
        return predecessor || target;
    }
    size_t bytes;
    return (predecessor || target) && status->target_epoch == o->identity.target_epoch &&
           memcmp(status->target_sha256, o->identity.target_sha256, 32U) == 0 &&
           memcmp(status->capsule_sha256, o->identity.capsule_sha256, 32U) == 0 &&
           companion_cota_trust_nvs_capsule(o->store, o->payload, sizeof(o->payload), &bytes) &&
           bytes == o->capsule_bytes && memcmp(o->payload, o->capsule, bytes) == 0;
}
/* Terminal recovery is valid only for the original retained APPLIED capsule.
 * A target epoch alone does not establish this transaction's durable intent. */
static bool local_terminal_matches(companion_cota_trust_coordinator_t *o,
                                   const companion_cota_trust_status_t *status) {
    size_t bytes;
    return status->phase == COMPANION_COTA_TRUST_IDLE &&
           status->policy_epoch == o->identity.target_epoch &&
           memcmp(status->policy_sha256, o->identity.target_sha256, 32U) == 0 &&
           companion_cota_trust_nvs_capsule(o->store, o->payload, sizeof(o->payload), &bytes) &&
           bytes == o->capsule_bytes && memcmp(o->payload, o->capsule, bytes) == 0;
}
static bool authorized(companion_cota_trust_coordinator_t *o, uint32_t now_ms) {
    if ((o->state == COMPANION_COTA_TRUST_COORD_INTENT ||
         o->state == COMPANION_COTA_TRUST_COORD_APPLY_LOCAL ||
         o->state == COMPANION_COTA_TRUST_COORD_FINISH_LOCAL ||
         o->state == COMPANION_COTA_TRUST_COORD_FINISH_PEER ||
         o->state == COMPANION_COTA_TRUST_COORD_APPLY_PEER) &&
        (!o->peer.valid ||
         (uint32_t)(now_ms - o->peer.received_at_ms) > COMPANION_COTA_TRUST_PEER_FRESH_MS)) {
        return false;
    }
    return o->gate(o->context, &o->identity, o->state, &o->peer);
}

bool companion_cota_trust_coordinator_init(companion_cota_trust_coordinator_t *o,
                                           companion_cota_trust_nvs_t *store,
                                           companion_s3_cota_session_owner_t *session,
                                           companion_cota_trust_coordinator_gate_fn gate,
                                           void *context, uint32_t timeout_ms) {
    companion_cota_trust_status_t status;
    if (o == NULL || store == NULL || session == NULL || !session->initialized || gate == NULL ||
        timeout_ms == 0U || timeout_ms > (uint32_t)INT32_MAX ||
        !companion_cota_trust_nvs_status(store, &status)) {
        return false;
    }
    memset(o, 0, sizeof(*o));
    o->store = store;
    o->session_owner = session;
    o->gate = gate;
    o->context = context;
    o->timeout_ms = timeout_ms;
    o->initialized = true;
    return true;
}

bool companion_cota_trust_coordinator_start(companion_cota_trust_coordinator_t *o,
                                            const uint8_t *capsule, size_t bytes) {
    uint8_t hash[32], current_hash[32];
    companion_cota_trust_status_t status;
    if (o == NULL || !o->initialized ||
        (o->state != COMPANION_COTA_TRUST_COORD_IDLE &&
         o->state != COMPANION_COTA_TRUST_COORD_COMPLETE &&
         o->state != COMPANION_COTA_TRUST_COORD_RECOVERY) ||
        companion_s3_cota_session_owner_state(o->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_cota_trust_nvs_status(o->store, &status)) {
        return false;
    }
    if (capsule == NULL && bytes == 0U) {
        if (!companion_cota_trust_nvs_capsule(o->store, o->payload, sizeof(o->payload), &bytes)) {
            return false;
        }
        capsule = o->payload;
    }
    if (capsule == NULL || bytes == 0U || bytes > sizeof(o->capsule) ||
        (o->capsule_bytes != 0U && o->state != COMPANION_COTA_TRUST_COORD_COMPLETE &&
         (bytes != o->capsule_bytes || memcmp(capsule, o->capsule, bytes) != 0)) ||
        mbedtls_sha256(capsule, bytes, hash, 0) != 0 ||
        !companion_cota_trust_nvs_policy(o->store, &o->current)) {
        return false;
    }
    if (status.phase != COMPANION_COTA_TRUST_IDLE &&
        memcmp(status.capsule_sha256, hash, 32U) != 0) {
        return false;
    }
    const companion_cota_trust_result_t result =
        companion_cota_trust_rotate(&o->current, capsule, bytes, &o->workspace, &o->target);
    if ((result != COMPANION_COTA_TRUST_OK && result != COMPANION_COTA_TRUST_ALREADY_APPLIED) ||
        o->target.epoch == 0U || !policy_hash(o, &o->current, current_hash)) {
        return false;
    }
    /* Wire 14/15/16 is reaffirm-only: prove the complete key set is unchanged,
     * not merely that the generic add/retire verifier accepted a signature. */
    const uint32_t target_epoch = o->target.epoch;
    o->target.epoch = o->current.epoch;
    if (!policy_hash(o, &o->target, o->identity.target_sha256) ||
        memcmp(current_hash, o->identity.target_sha256, 32U) != 0) {
        return false;
    }
    o->target.epoch = target_epoch;
    o->current.epoch = target_epoch - 1U;
    if (!policy_hash(o, &o->current, o->identity.predecessor_sha256) ||
        !policy_hash(o, &o->target, o->identity.target_sha256) ||
        !companion_s3_cota_session_owner_get_session(o->session_owner, o->session)) {
        return false;
    }
    o->identity.predecessor_epoch = target_epoch - 1U;
    o->identity.target_epoch = target_epoch;
    memcpy(o->identity.capsule_sha256, hash, sizeof(hash));
    o->identity.transaction = le32(hash) == 0U ? 1U : le32(hash);
    memmove(o->capsule, capsule, bytes);
    o->capsule_bytes = bytes;
    memset(&o->peer, 0, sizeof(o->peer));
    o->pending = false;
    o->state = COMPANION_COTA_TRUST_COORD_PREPARE;
    return true;
}

static bool send_request(companion_cota_trust_coordinator_t *o, uint32_t now_ms) {
    const bool finish = o->state == COMPANION_COTA_TRUST_COORD_FINISH_PEER;
    const uint8_t operation = finish ? COMPANION_S3_COTA_OP_TRUST_FINISH
                              : o->state == COMPANION_COTA_TRUST_COORD_PREPARE
                                  ? COMPANION_S3_COTA_OP_TRUST_PREPARE
                                  : COMPANION_S3_COTA_OP_TRUST_APPLY;
    const size_t header = finish ? 42U : 78U;
    memcpy(o->payload,
           finish                                            ? "CTF1"
           : operation == COMPANION_S3_COTA_OP_TRUST_PREPARE ? "CTP1"
                                                             : "CTA1",
           4U);
    o->payload[4] = (uint8_t)o->capsule_bytes;
    o->payload[5] = (uint8_t)(o->capsule_bytes >> 8U);
    if (finish) {
        put32(o->payload + 6U, o->identity.target_epoch);
        memcpy(o->payload + 10U, o->identity.target_sha256, 32U);
    } else {
        put32(o->payload + 6U, o->identity.predecessor_epoch);
        memcpy(o->payload + 10U, o->identity.predecessor_sha256, 32U);
        put32(o->payload + 42U, o->identity.target_epoch);
        memcpy(o->payload + 46U, o->identity.target_sha256, 32U);
    }
    memcpy(o->payload + header, o->capsule, o->capsule_bytes);
    o->sequence = o->session_owner->next_sequence;
    if (!companion_s3_cota_session_owner_request(o->session_owner, operation,
                                                 o->identity.transaction, o->payload,
                                                 header + o->capsule_bytes, o->timeout_ms)) {
        return recovery(o);
    }
    o->sent_at_ms = now_ms;
    o->pending = true;
    return true;
}

static bool receive_response(companion_cota_trust_coordinator_t *o, uint32_t now_ms) {
    size_t bytes;
    companion_s3_cota_frame_t frame;
    const uint8_t operation = o->state == COMPANION_COTA_TRUST_COORD_PREPARE      ? 14U
                              : o->state == COMPANION_COTA_TRUST_COORD_APPLY_PEER ? 15U
                                                                                  : 16U;
    if (!companion_s3_cota_session_owner_take_response(o->session_owner, o->response,
                                                       sizeof(o->response), &bytes) ||
        !companion_s3_cota_decode(o->response, bytes, &frame) || frame.operation != operation ||
        frame.transaction != o->identity.transaction || frame.sequence != o->sequence ||
        memcmp(frame.session, o->session, sizeof(o->session)) != 0) {
        companion_s3_cota_session_owner_invalidate(o->session_owner);
        return recovery(o);
    }
    o->pending = false;
    if (frame.flags == 3U && frame.payload_length == 2U && frame.payload[1] == 0U &&
        (frame.payload[0] == 1U || frame.payload[0] == 2U || frame.payload[0] == 4U)) {
        return recovery(o);
    }
    const uint8_t *p = frame.payload;
    const bool predecessor = frame.payload_length == 112U && p[4] == 1U && operation == 14U;
    if (frame.flags != 1U || frame.payload_length != 112U || memcmp(p, "CTS1", 4U) != 0 ||
        p[5] != 0U || p[6] != 0U || p[7] != 0U ||
        (operation == 14U ? (p[4] != 1U && p[4] != 2U) : p[4] != (operation == 15U ? 2U : 3U)) ||
        le32(p + 8U) != (predecessor ? o->identity.predecessor_epoch : o->identity.target_epoch) ||
        memcmp(p + 12U, predecessor ? o->identity.predecessor_sha256 : o->identity.target_sha256,
               32U) != 0 ||
        le32(p + 44U) != o->identity.target_epoch ||
        memcmp(p + 48U, o->identity.target_sha256, 32U) != 0 ||
        memcmp(p + 80U, o->identity.capsule_sha256, 32U) != 0) {
        companion_s3_cota_session_owner_invalidate(o->session_owner);
        return recovery(o);
    }
    o->peer.epoch = le32(p + 8U);
    memcpy(o->peer.sha256, p + 12U, 32U);
    o->peer.phase = p[4];
    o->peer.received_at_ms = now_ms;
    o->peer.valid = true;
    o->state = operation == 14U   ? COMPANION_COTA_TRUST_COORD_INTENT
               : operation == 15U ? COMPANION_COTA_TRUST_COORD_APPLY_LOCAL
                                  : COMPANION_COTA_TRUST_COORD_FINISH_LOCAL;
    return true;
}

bool companion_cota_trust_coordinator_poll(companion_cota_trust_coordinator_t *o, uint32_t now_ms) {
    uint8_t session[16];
    companion_cota_trust_status_t status;
    if (o == NULL || !o->initialized) {
        return false;
    }
    if (o->state == COMPANION_COTA_TRUST_COORD_IDLE ||
        o->state == COMPANION_COTA_TRUST_COORD_COMPLETE) {
        return true;
    }
    if (o->state == COMPANION_COTA_TRUST_COORD_RECOVERY) {
        return false;
    }
    if (!companion_s3_cota_session_owner_get_session(o->session_owner, session) ||
        memcmp(session, o->session, sizeof(session)) != 0 || !local_matches(o, &status)) {
        return recovery(o);
    }
    if (o->pending) {
        if ((uint32_t)(now_ms - o->sent_at_ms) > (uint32_t)INT32_MAX) {
            companion_s3_cota_session_owner_invalidate(o->session_owner);
            return recovery(o);
        }
        if (companion_s3_cota_session_owner_state(o->session_owner) !=
            COMPANION_S3_COTA_SESSION_RESPONSE_READY) {
            if (companion_s3_cota_session_owner_needs_recovery(o->session_owner)) {
                return recovery(o);
            }
            return true;
        }
        return receive_response(o, now_ms);
    }
    if (!authorized(o, now_ms)) {
        return recovery(o);
    }
    if (o->state == COMPANION_COTA_TRUST_COORD_PREPARE ||
        o->state == COMPANION_COTA_TRUST_COORD_APPLY_PEER ||
        o->state == COMPANION_COTA_TRUST_COORD_FINISH_PEER) {
        if (o->state == COMPANION_COTA_TRUST_COORD_APPLY_PEER &&
            status.phase != COMPANION_COTA_TRUST_PREPARED &&
            status.phase != COMPANION_COTA_TRUST_APPLIED && !local_terminal_matches(o, &status)) {
            return recovery(o);
        }
        if (companion_s3_cota_session_owner_state(o->session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED) {
            return true; /* A different existing owner retains its outgoing slot. */
        }
        return send_request(o, now_ms);
    }
    if (o->state == COMPANION_COTA_TRUST_COORD_INTENT) {
        if (!companion_cota_trust_nvs_prepare(o->store, o->capsule, o->capsule_bytes) ||
            !local_matches(o, &status)) {
            return recovery(o);
        }
        if (o->peer.phase == 2U && local_terminal_matches(o, &status)) {
            o->state = COMPANION_COTA_TRUST_COORD_FINISH_PEER;
        } else {
            o->state = COMPANION_COTA_TRUST_COORD_APPLY_PEER;
        }
        return true;
    }
    if (o->state == COMPANION_COTA_TRUST_COORD_APPLY_LOCAL) {
        if ((!local_terminal_matches(o, &status) &&
             !companion_cota_trust_nvs_apply(o->store, o->identity.capsule_sha256)) ||
            !local_matches(o, &status) ||
            (status.phase != COMPANION_COTA_TRUST_APPLIED && !local_terminal_matches(o, &status)) ||
            status.policy_epoch != o->identity.target_epoch ||
            memcmp(status.policy_sha256, o->identity.target_sha256, 32U) != 0) {
            return recovery(o);
        }
        o->state = COMPANION_COTA_TRUST_COORD_FINISH_PEER;
        return true;
    }
    if (o->state != COMPANION_COTA_TRUST_COORD_FINISH_LOCAL || o->peer.phase != 3U ||
        !companion_cota_trust_nvs_finish(o->store, o->identity.capsule_sha256) ||
        !local_matches(o, &status) || status.phase != COMPANION_COTA_TRUST_IDLE ||
        status.policy_epoch != o->identity.target_epoch ||
        memcmp(status.policy_sha256, o->identity.target_sha256, 32U) != 0) {
        return recovery(o);
    }
    o->state = COMPANION_COTA_TRUST_COORD_COMPLETE;
    return true;
}
