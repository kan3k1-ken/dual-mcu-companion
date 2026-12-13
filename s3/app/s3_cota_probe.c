#include "s3_cota_probe.h"
#include <limits.h>
#include <string.h>
static companion_s3_cota_probe_result_t fail(companion_s3_cota_probe_t *p,
                                             companion_s3_cota_session_owner_t *owner) {
    companion_s3_cota_session_owner_invalidate(owner);
    *p = (companion_s3_cota_probe_t){0};
    return COMPANION_S3_COTA_PROBE_RECOVERY;
}
companion_s3_cota_probe_result_t
companion_s3_cota_probe_poll(companion_s3_cota_probe_t *p, companion_s3_cota_session_owner_t *owner,
                             bool allow_new) {
    uint8_t session[16];
    uint32_t now;
    if (p == NULL || owner == NULL || !owner->initialized)
        return COMPANION_S3_COTA_PROBE_IDLE;
    if (!companion_s3_cota_session_owner_get_session(owner, session)) {
        *p = (companion_s3_cota_probe_t){0};
        return COMPANION_S3_COTA_PROBE_IDLE;
    }
    if (!owner->config.clock(owner->config.context, &now))
        return fail(p, owner);
    if (!p->armed || memcmp(p->session, session, sizeof(session)) != 0) {
        *p = (companion_s3_cota_probe_t){.armed = true, .since_ms = now, .observed_ms = now};
        memcpy(p->session, session, sizeof(session));
    }
    if (now - p->observed_ms > (uint32_t)INT32_MAX)
        return fail(p, owner);
    p->observed_ms = now;
    if (p->pending) {
        if (owner->state == COMPANION_S3_COTA_SESSION_WAIT_OPERATION)
            return COMPANION_S3_COTA_PROBE_IDLE;
        if (owner->state != COMPANION_S3_COTA_SESSION_RESPONSE_READY)
            return fail(p, owner);
        /* V2 adds a 16-byte authentication tag to the four-byte probe reply.
         * The session owner has already authenticated the exact response. */
        uint8_t wire[COMPANION_S3_COTA_HEADER_BYTES + 4U + S3_COTA_PAIR_TAG_BYTES + 4U];
        const size_t expected_length =
            owner->authenticated ? sizeof(wire) : sizeof(wire) - S3_COTA_PAIR_TAG_BYTES;
        size_t n = 0;
        companion_s3_cota_frame_t frame;
        /* Verify ownership before taking: a business response is never stolen. */
        if (!companion_s3_cota_decode(owner->response, owner->response_length, &frame) ||
            frame.operation != COMPANION_S3_COTA_OP_SESSION_PROBE || frame.flags != 1U ||
            frame.transaction != 0U || frame.sequence != p->sequence ||
            memcmp(frame.session, p->session, sizeof(p->session)) != 0 ||
            frame.payload_length != 4U || memcmp(frame.payload, "CPR1", 4U) != 0 ||
            !companion_s3_cota_session_owner_take_response(owner, wire, sizeof(wire), &n) ||
            n != expected_length)
            return fail(p, owner);
        bool first = !p->verified;
        p->verified = true;
        p->pending = false;
        p->since_ms = now;
        return first ? COMPANION_S3_COTA_PROBE_VERIFIED : COMPANION_S3_COTA_PROBE_IDLE;
    }
    /* A free wire slot can still belong to an active business workflow. */
    if (!allow_new || now - p->since_ms < 1000U ||
        owner->state != COMPANION_S3_COTA_SESSION_ESTABLISHED)
        return COMPANION_S3_COTA_PROBE_IDLE;
    static const uint8_t payload[] = {'C', 'P', 'Q', '1'};
    p->sequence = owner->next_sequence;
    if (!companion_s3_cota_session_owner_request(owner, COMPANION_S3_COTA_OP_SESSION_PROBE, 0U,
                                                 payload, sizeof(payload), 1000U))
        return fail(p, owner);
    p->pending = true;
    return COMPANION_S3_COTA_PROBE_SENT;
}
