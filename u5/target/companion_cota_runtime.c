#include "companion_cota_runtime.h"
#include "u5_cota_package.h"
#include "u5_cota_snapshot.h"
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

_Static_assert(COMPANION_COTA_SNAPSHOT_PAYLOAD_BYTES == COMPANION_U5_COTA_SNAPSHOT_BYTES,
               "runtime SNAPSHOT storage must match the wire contract");
_Static_assert(COMPANION_COTA_DECISION_ID_BYTES == COMPANION_U5_COTA_HASH_BYTES,
               "runtime DECIDE digest must match the COTA hash contract");

#if defined(__GNUC__) || defined(__clang__)
#define COMPANION_COTA_RUNTIME_NOINLINE __attribute__((noinline))
#else
#define COMPANION_COTA_RUNTIME_NOINLINE
#endif

static const uint8_t k_joint_decision_domain[] = "COTA-JOINT-DECISION-V1";

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL)
        return false;
    for (size_t i = 0U; i < length; ++i)
        value |= bytes[i];
    return value != 0U;
}

static bool decision_body_shape_valid(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES]) {
    static const size_t hash_offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    if (body == NULL || memcmp(body, "CJD1", 4U) != 0 || read_le32(body + 4U) == 0U ||
        read_le32(body + 8U) <= COMPANION_U5_COTA_DATA_OFFSET ||
        read_le32(body + 8U) > COMPANION_U5_COTA_MAX_PACKAGE_BYTES) {
        return false;
    }
    for (size_t index = 0U; index < sizeof(hash_offsets) / sizeof(hash_offsets[0]); ++index) {
        if (!nonzero(body + hash_offsets[index], COMPANION_COTA_DECISION_ID_BYTES)) {
            return false;
        }
    }
    for (size_t index = 0U; index < 2U; ++index) {
        const uint32_t source = read_le32(body + 240U + 4U * index);
        const uint32_t floor = read_le32(body + 248U + 4U * index);
        const uint32_t target = read_le32(body + 256U + 4U * index);
        if (source > floor || floor >= target) {
            return false;
        }
    }
    return true;
}

static bool decision_id(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                        uint8_t digest[COMPANION_COTA_DECISION_ID_BYTES]) {
    struct tc_sha256_state_struct sha;
    return body != NULL && digest != NULL && tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, k_joint_decision_domain, sizeof(k_joint_decision_domain)) ==
               TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, body, U5_COTA_ADMIT_BODY_BYTES) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS;
}

static void admit_reset_worker(companion_cota_runtime_t *r) {
    if (r == NULL)
        return;
    if (r->admit_stream_initialized)
        companion_u5_cota_stream_abort(&r->admit_stream);
    memset(&r->admit_stream, 0, sizeof(r->admit_stream));
    memset(&r->admit_manifest, 0, sizeof(r->admit_manifest));
    memset(r->admit_chunk, 0, sizeof(r->admit_chunk));
    memset(r->admit_snapshot, 0, sizeof(r->admit_snapshot));
    r->admit_chunk_length = 0U;
    r->admit_snapshot_length = 0U;
    r->admit_offset = 0U;
    r->admit_stream_initialized = false;
    r->admit_manifest_ready = false;
    r->admit_read_pending = false;
    r->admit_snapshot_requested = false;
}

static bool admit_eligible(void *context, const u5_cota_admit_selection_t *selection) {
    companion_cota_runtime_t *r = context;
    if (r == NULL || selection == NULL || !r->admit_bound || r->admit_config.policy == NULL ||
        r->admit_config.eligible == NULL || selection->epoch != r->admit_config.policy_epoch ||
        memcmp(selection->policy, r->admit_config.policy_sha256,
               sizeof(r->admit_config.policy_sha256)) != 0)
        return false;
    return r->admit_config.eligible(r->admit_config.context, selection);
}

static u5_cota_admit_reason_t stream_rejection(companion_u5_cota_result_t result) {
    switch (result) {
    case COMPANION_U5_COTA_SOURCE_VERSION_MISMATCH:
        return U5_COTA_ADMIT_SOURCE_STATE;
    case COMPANION_U5_COTA_KEY_REJECTED:
        return U5_COTA_ADMIT_TRUST_MISMATCH;
    case COMPANION_U5_COTA_READ_FAILED:
        return U5_COTA_ADMIT_IO;
    default:
        return U5_COTA_ADMIT_PACKAGE_INVALID;
    }
}

static bool admit_step(void *context, const u5_cota_admit_selection_t *selection,
                       u5_cota_admit_progress_t *progress) {
    companion_cota_runtime_t *r = context;
    if (r == NULL || selection == NULL || progress == NULL || !r->admit_bound ||
        r->admit_config.policy == NULL || r->admit_config.workspace == NULL ||
        r->admit_config.build_body == NULL)
        return false;

    if (!r->admit_manifest_ready) {
        if (!r->admit_stream_initialized) {
            if (!companion_u5_cota_stream_init(&r->admit_stream, selection->bytes,
                                               selection->package, r->admit_config.policy,
                                               r->admit_config.workspace))
                return false;
            r->admit_stream_initialized = true;
            r->admit_offset = 0U;
            r->admit_read_pending = false;
        }

        if (r->admit_read_pending) {
            if (r->owner.reader.state == U5_COTA_READER_READY) {
                if (r->admit_chunk_length == 0U || r->admit_chunk_length > sizeof(r->admit_chunk) ||
                    !u5_cota_session_owner_read_take(&r->owner, r->admit_chunk,
                                                     sizeof(r->admit_chunk)))
                    return false;
                if (!companion_u5_cota_stream_feed(&r->admit_stream, r->admit_offset,
                                                   r->admit_chunk, r->admit_chunk_length)) {
                    progress->state = U5_COTA_ADMIT_REJECTED;
                    progress->reason = stream_rejection(r->admit_stream.result);
                    return true;
                }
                r->admit_offset += (uint32_t)r->admit_chunk_length;
                r->admit_read_pending = false;
                memset(r->admit_chunk, 0, sizeof(r->admit_chunk));
                r->admit_chunk_length = 0U;
            } else if (r->owner.reader.state == U5_COTA_READER_ERROR ||
                       r->owner.reader.state == U5_COTA_READER_FAILED) {
                return false;
            } else if (r->owner.reader.state != U5_COTA_READER_WAIT) {
                return false;
            }
        }

        progress->checked = r->admit_stream.consumed;
        if (r->admit_read_pending)
            return true;

        if (r->admit_offset < selection->bytes) {
            size_t count = selection->bytes - r->admit_offset;
            if (count > sizeof(r->admit_chunk))
                count = sizeof(r->admit_chunk);
            if (!u5_cota_session_owner_read_start(&r->owner, r->admit_offset, count,
                                                  r->admit_config.read_timeout_ms))
                return false;
            r->admit_chunk_length = count;
            r->admit_read_pending = true;
            return true;
        }

        if (!r->admit_stream.complete ||
            !companion_u5_cota_stream_take(&r->admit_stream, &r->admit_manifest))
            return false;
        r->admit_stream_initialized = false;
        r->admit_manifest_ready = true;
    }

    progress->checked = selection->bytes;
    if (!r->admit_snapshot_requested) {
        if (!u5_cota_session_owner_snapshot_start(&r->owner, selection->transaction,
                                                  r->admit_config.read_timeout_ms))
            return false;
        r->admit_snapshot_requested = true;
        return true;
    }
    if (r->owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT)
        return true;
    if (r->owner.snapshot_state == U5_COTA_SNAPSHOT_ERROR) {
        uint8_t reason = 0U;
        if (!u5_cota_session_owner_snapshot_reject_take(&r->owner, selection->transaction, &reason))
            return false;
        return false;
    }
    uint8_t session[U5_COTA_SESSION_BYTES];
    if (r->owner.snapshot_state != U5_COTA_SNAPSHOT_READY || r->peer_facts == NULL ||
        !u5_cota_session_owner_session(&r->owner, session) ||
        !u5_cota_session_owner_snapshot_take(&r->owner, selection->transaction, r->admit_snapshot,
                                             sizeof(r->admit_snapshot),
                                             &r->admit_snapshot_length) ||
        !companion_u5_cota_snapshot_publish_peer_facts(
            r->peer_facts, session, selection->transaction, r->admit_manifest.manifest_sha256,
            r->admit_snapshot, r->admit_snapshot_length, r->admit_now_ms))
        return false;

    memset(progress->body, 0, sizeof(progress->body));
    if (!r->admit_config.build_body(r->admit_config.context, selection, &r->admit_manifest,
                                    progress->body)) {
        memset(progress->body, 0, sizeof(progress->body));
        return false;
    }
    progress->reason = 0U;
    progress->state = U5_COTA_ADMIT_VERIFIED;
    return true;
}

static bool admit_publish(void *context, const u5_cota_admit_selection_t *selection,
                          const uint8_t *body, size_t length) {
    companion_cota_runtime_t *r = context;
    if (r == NULL || selection == NULL || body == NULL || length != U5_COTA_ADMIT_BODY_BYTES ||
        !r->admit_bound || r->admit_config.publish == NULL)
        return false;
    return r->admit_config.publish(r->admit_config.context, selection, body, length);
}

static void admit_abort(void *context) {
    companion_cota_runtime_t *r = context;
    if (r == NULL)
        return;
    admit_reset_worker(r);
    if (r->admit_config.abort != NULL)
        r->admit_config.abort(r->admit_config.context);
}

static COMPANION_COTA_RUNTIME_NOINLINE bool reject_unbound_admit(companion_cota_runtime_t *r) {
    uint8_t error[2] = {3U, 0U};
    size_t length = 0U;
    u5_cota_frame_t frame;
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, length, &frame))
        return false;
    return u5_cota_session_owner_respond(&r->owner, r->route_request, length, 3U, error,
                                         sizeof(error));
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_snapshot(companion_cota_runtime_t *r) {
    uint8_t response[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    uint8_t error[2] = {4U, 0U};
    size_t request_length = 0U;
    size_t response_length = 0U;
    companion_u5_cota_snapshot_t snapshot;
    u5_cota_frame_t frame;
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame) ||
        frame.operation != 2U)
        return false;
    memset(&snapshot, 0, sizeof(snapshot));
    if (frame.flags != 0U || frame.payload_length != 0U) {
        error[0] = 1U;
    } else if (!r->snapshot_bound || r->snapshot_read == NULL ||
               !r->snapshot_read(r->snapshot_context, frame.transaction, r->admit_now_ms,
                                 &snapshot)) {
        error[0] = 4U;
        if (frame.transaction == 0U && r->snapshot_error_class != NULL) {
            const uint8_t classified = r->snapshot_error_class(r->snapshot_context);
            if (classified == 2U || classified == 4U) {
                error[0] = classified;
            }
        }
    } else if ((frame.transaction == 0U &&
                (snapshot.flags != (COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                                    COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                    COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT) ||
                 snapshot.active_transaction != 0U || snapshot.trial_attempts != 0U)) ||
               (frame.transaction != 0U &&
                ((snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE) == 0U ||
                 snapshot.active_transaction != frame.transaction))) {
        error[0] = 2U;
    } else if (companion_u5_cota_snapshot_encode(&snapshot, response, sizeof(response),
                                                 &response_length)) {
        return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 1U,
                                             response, response_length);
    }
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, error,
                                         sizeof(error));
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_durable_state(companion_cota_runtime_t *r) {
    uint8_t response[COMPANION_COTA_DURABLE_STATE_BYTES] = {0};
    uint8_t error[2] = {4U, 0U};
    size_t request_length = 0U;
    size_t response_length = 0U;
    u5_cota_frame_t frame;
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame) ||
        frame.operation != 17U) {
        return false;
    }
    if (frame.flags != 0U || frame.transaction != 0U || frame.payload_length != 0U) {
        error[0] = 1U;
    } else if (r->durable_state_read == NULL ||
               !r->durable_state_read(r->durable_state_context, response, sizeof(response),
                                      &response_length) ||
               response_length != sizeof(response)) {
        error[0] = 4U;
    } else {
        return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 1U,
                                             response, response_length);
    }
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, error,
                                         sizeof(error));
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_health(companion_cota_runtime_t *r) {
    uint8_t response[COMPANION_U5_COTA_HEALTH_BYTES];
    uint8_t error[2] = {4U, 0U};
    size_t request_length = 0U;
    companion_u5_cota_health_t health = {0};
    companion_u5_cota_snapshot_t snapshot = {0};
    u5_cota_frame_t frame;
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame) ||
        frame.operation != 9U) {
        return false;
    }
    if (frame.flags != 0U || frame.payload_length != 0U || frame.transaction == 0U) {
        error[0] = 1U;
    } else if (!r->health_bound || r->health_read == NULL || !r->snapshot_bound ||
               r->snapshot_read == NULL ||
               !r->snapshot_read(r->snapshot_context, frame.transaction, r->admit_now_ms,
                                 &snapshot)) {
        error[0] = 4U;
    } else if ((snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE) == 0U ||
               snapshot.active_transaction != frame.transaction ||
               !companion_u5_cota_snapshot_validate(&snapshot)) {
        error[0] = 2U;
    } else if (!r->health_read(r->health_context, frame.transaction, r->admit_now_ms, &health) ||
               !companion_u5_cota_health_validate(&health) ||
               (int32_t)(r->admit_now_ms - health.observed_at_ms) < 0 ||
               r->admit_now_ms - health.observed_at_ms >
                   COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS) {
        error[0] = 4U;
    } else if (health.security_counter != snapshot.security_counter ||
               health.rollback_floor != snapshot.rollback_floor ||
               memcmp(health.package_sha256, snapshot.active_package_sha256,
                      sizeof(health.package_sha256)) != 0 ||
               memcmp(health.image_sha256, snapshot.image_sha256, sizeof(health.image_sha256)) !=
                   0) {
        error[0] = 2U;
    } else if (companion_u5_cota_health_encode(&health, response, sizeof(response))) {
        return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 1U,
                                             response, sizeof(response));
    }
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, error,
                                         sizeof(error));
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_decide(companion_cota_runtime_t *r) {
    uint8_t digest[COMPANION_COTA_DECISION_ID_BYTES];
    uint8_t error[2] = {4U, 0U};
    size_t request_length = 0U;
    u5_cota_frame_t frame;
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame) ||
        frame.operation != 10U) {
        return false;
    }
    memset(r->route_body, 0, sizeof(r->route_body));
    if (frame.flags != 0U || frame.transaction == 0U ||
        frame.payload_length != U5_COTA_ADMIT_BODY_BYTES ||
        !decision_body_shape_valid(frame.payload)) {
        error[0] = 1U;
    } else if (read_le32(frame.payload + 4U) != frame.transaction) {
        error[0] = 2U;
    } else if (r->rollback_restricted || !r->decision_bound || r->decision_prepare == NULL ||
               !r->decision_prepare(r->decision_context, frame.transaction, r->admit_now_ms,
                                    frame.payload, r->route_body)) {
        error[0] = 4U;
    } else if (memcmp(r->route_body, frame.payload, sizeof(r->route_body)) != 0) {
        error[0] = 2U;
    } else if (decision_id(r->route_body, digest)) {
        return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 1U,
                                             digest, sizeof(digest));
    }
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, error,
                                         sizeof(error));
}

static bool install_bind_admission(companion_cota_runtime_t *r) {
    companion_u5_cota_image_identity_t identity;
    if (r == NULL || !r->install_bound || r->install_admission_bound || !r->admit.selected_valid ||
        r->admit.progress.state != U5_COTA_ADMIT_VERIFIED || r->admit.selected.transaction == 0U ||
        r->admit_manifest.images[0].bytes == 0U ||
        r->admit_manifest.images[0].security_counter == 0U) {
        return false;
    }
    memset(&identity, 0, sizeof(identity));
    identity.image_bytes = r->admit_manifest.images[0].bytes;
    identity.security_counter = r->admit_manifest.images[0].security_counter;
    memcpy(identity.manifest_sha256, r->admit_manifest.manifest_sha256,
           sizeof(identity.manifest_sha256));
    memcpy(identity.admission_sha256, r->admit.binding, sizeof(identity.admission_sha256));
    memcpy(identity.image_sha256, r->admit_manifest.images[0].sha256,
           sizeof(identity.image_sha256));
    if (!companion_u5_cota_install_owner_bind_admission(&r->install, r->admit.selected.transaction,
                                                        &identity)) {
        return false;
    }
    r->install_admission_bound = true;
    return true;
}

/* Keep the authenticated request in the incoming replay window while the
 * independent outgoing window obtains S3's measured trial snapshot. No
 * installation side effect occurs until the local durable identity matches. */
static COMPANION_COTA_RUNTIME_NOINLINE bool install_request_waiting(companion_cota_runtime_t *r,
                                                                    const u5_cota_frame_t *frame) {
    const bool trial_request = frame->operation == 8U;
    if (r->install_admission_bound) {
        return trial_request && (r->install.state == COMPANION_U5_COTA_INSTALL_RECOVERING ||
                                 r->install.state == COMPANION_U5_COTA_INSTALL_CHECKING ||
                                 r->install.candidate_boot_pending);
    }
    companion_u5_cota_image_request_t request;
    const companion_u5_cota_install_resume_fn resume =
        trial_request ? r->install.config.resume_trial_admission
                      : r->install.config.resume_admission;
    if (!r->install_bound || r->install_faulted || r->rollback_restricted || resume == NULL ||
        !r->owner.pair_authenticated || !r->owner.incoming.authenticated || frame->flags != 0U ||
        frame->transaction == 0U ||
        !companion_u5_cota_image_request_decode(frame->payload, frame->payload_length,
                                                trial_request ? "CIT1" : "CIB1", &request) ||
        request.action != COMPANION_U5_COTA_IMAGE_ACTION_START) {
        return false;
    }
    if (!r->install_probe_pending) {
        if (r->admit.progress.state == U5_COTA_ADMIT_CHECKING) {
            return false;
        }
        if (!r->install_probe_waiting_slot) {
            r->install_probe_waiting_slot = true;
            r->install_probe_since_ms = r->admit_now_ms;
        }
        if (r->admit_now_ms - r->install_probe_since_ms >= COMPANION_COTA_SOURCE_RETRY_MS) {
            r->install_probe_waiting_slot = false;
            return false;
        }
        if (r->source_requested || r->owner.snapshot_state != U5_COTA_SNAPSHOT_IDLE ||
            r->owner.outgoing.pending) {
            return true;
        }
        r->install_probe_waiting_slot = false;
        if (!u5_cota_session_owner_snapshot_start(&r->owner, frame->transaction,
                                                  COMPANION_COTA_SOURCE_RETRY_MS)) {
            return false;
        }
        r->install_probe_pending = true;
        return true;
    }
    if (r->owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT) {
        return true;
    }
    r->install_probe_pending = false;
    if (r->owner.snapshot_state == U5_COTA_SNAPSHOT_ERROR) {
        uint8_t reason;
        (void)u5_cota_session_owner_snapshot_reject_take(&r->owner, frame->transaction, &reason);
        return false;
    }
    u5_cota_snapshot_provenance_t provenance;
    companion_u5_cota_snapshot_t peer;
    companion_u5_cota_image_identity_t identity;
    size_t length = 0U;
    if (u5_cota_session_owner_snapshot_take_provenance(&r->owner, frame->transaction,
                                                       r->admit_snapshot, sizeof(r->admit_snapshot),
                                                       &length, &provenance) &&
        memcmp(provenance.session, frame->session, sizeof(provenance.session)) == 0 &&
        r->admit_now_ms - provenance.received_at_ms <= COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS &&
        companion_u5_cota_snapshot_decode(r->admit_snapshot, length, &peer) &&
        resume(r->install.config.resume_context, frame->transaction, &peer, &identity) &&
        companion_u5_cota_image_identity_equal(&identity, &request.identity)) {
        r->install_admission_bound = trial_request
                                         ? companion_u5_cota_install_owner_bind_trial_admission(
                                               &r->install, frame->transaction, &identity)
                                         : companion_u5_cota_install_owner_bind_admission(
                                               &r->install, frame->transaction, &identity);
    }
    return trial_request && r->install_admission_bound;
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_install(companion_cota_runtime_t *r) {
    uint8_t response[COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES];
    size_t request_length = 0U;
    size_t response_length = 0U;
    uint8_t response_flags = 0U;
    u5_cota_frame_t frame;
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame)) {
        return false;
    }
    if (frame.operation < 5U || frame.operation > 8U || frame.flags != 0U || !r->install_bound ||
        !r->install_admission_bound || r->install_faulted || r->rollback_restricted) {
        uint8_t error[2] = {COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE, 0U};
        return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, error,
                                             sizeof(error));
    }
    if (!companion_u5_cota_install_owner_handle(
            &r->install, frame.operation, frame.transaction, frame.payload, frame.payload_length,
            response, sizeof(response), &response_length, &response_flags)) {
        return false;
    }
    if (!u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, response_flags,
                                       response, response_length)) {
        return false;
    }
    if (frame.operation == 8U && response_flags == 1U &&
        response_length == COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES &&
        !r->install.candidate_boot_recorded && !r->install_reset_attempted) {
        r->install_reset_pending = true;
    }
    return true;
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_rollback(companion_cota_runtime_t *r) {
    uint8_t response[COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES];
    size_t request_length = 0U;
    uint8_t state = 0U;
    u5_cota_frame_t frame;
    companion_u5_cota_image_request_t decoded;
    companion_u5_cota_image_error_t error = COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
    if (!u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame)) {
        return false;
    }
    if (frame.operation != 12U || frame.flags != 0U ||
        !companion_u5_cota_image_request_decode(frame.payload, frame.payload_length, "CIR1",
                                                &decoded)) {
        error = COMPANION_U5_COTA_IMAGE_ERROR_MALFORMED;
    } else if (r->rollback_bound && r->install_bound && !r->install_reset_pending) {
        error = r->rollback_prepare(r->rollback_context, frame.transaction, r->admit_now_ms,
                                    &decoded.identity, &state);
        if (error == 0 || error == COMPANION_U5_COTA_IMAGE_ERROR_BUSY) {
            r->rollback_restricted = true;
        }
        if (error == 0 && (state != 1U && state != 2U)) {
            error = COMPANION_U5_COTA_IMAGE_ERROR_STATE;
        }
        if (error == 0 && state == 1U && decoded.action == COMPANION_U5_COTA_IMAGE_ACTION_START &&
            r->rollback_reset_attempted) {
            error = COMPANION_U5_COTA_IMAGE_ERROR_STATE;
        }
        if (error == 0 &&
            companion_u5_cota_image_response_encode(
                "CRR1", state, 1U, 0U, decoded.identity.image_bytes, decoded.identity.image_bytes,
                decoded.identity.image_sha256, response)) {
            response[4] = state;
            response[5] = state == 1U ? 1U : 0U;
            response[6] = 3U;
            if (!u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 1U,
                                               response, sizeof(response))) {
                return false;
            }
            if (state == 1U && decoded.action == COMPANION_U5_COTA_IMAGE_ACTION_START) {
                r->rollback_identity = decoded.identity;
                r->rollback_transaction = frame.transaction;
                memcpy(r->rollback_session, frame.session, sizeof(r->rollback_session));
                r->rollback_reset_pending = true;
            }
            return true;
        }
        if (error == 0) {
            error = COMPANION_U5_COTA_IMAGE_ERROR_STATE;
        }
    }
    companion_u5_cota_image_error_encode(error, response);
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, response,
                                         2U);
}

static bool trust_digest(const uint8_t *bytes, size_t length, uint8_t digest[32]) {
    struct tc_sha256_state_struct sha;
    return bytes != NULL && length != 0U && digest != NULL &&
           tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, bytes, length) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS;
}

static bool trust_authorized(companion_cota_runtime_t *r, const u5_cota_frame_t *frame) {
    return r->trust_config.effect_allowed != NULL && r->trust_config.peer_authenticated != NULL &&
           r->trust_config.effect_allowed(r->trust_config.context, r->admit_now_ms) &&
           r->trust_config.peer_authenticated(r->trust_config.context, frame, r->admit_now_ms);
}

bool companion_cota_runtime_trust_peer_authenticated(void *context, const u5_cota_frame_t *request,
                                                     uint32_t now_ms) {
    companion_cota_runtime_t *runtime = context;
    (void)now_ms;
    return runtime != NULL && runtime->initialized && !runtime->recovery &&
           u5_cota_session_owner_request_authenticated(&runtime->owner, request);
}

static COMPANION_COTA_RUNTIME_NOINLINE bool route_trust(companion_cota_runtime_t *r,
                                                        uint8_t operation) {
    enum {
        TRUST_REQUEST_HEADER_BYTES = 78U,
        TRUST_FINISH_HEADER_BYTES = 42U,
        TRUST_STATUS_BYTES = 112U,
        TRUST_CAPSULE_MAX_BYTES = 470U
    };
    uint8_t response[TRUST_STATUS_BYTES] = {0};
    uint8_t error[2] = {4U, 0U};
    size_t request_length = 0U;
    u5_cota_frame_t frame;
    companion_u5_cota_trust_state_t current = {0};
    companion_u5_cota_trust_snapshot_t target = {0};
    uint8_t current_hash[32], predecessor_hash[32], target_hash[32], capsule_hash[32];
    const uint8_t *capsule;
    size_t capsule_length;
    uint32_t expected_predecessor_epoch = 0U;
    uint32_t expected_target_epoch = 0U;
    uint8_t phase = 0U;
    bool already_applied = false;

    /* Finish an already-owned reverse query before evaluating the unchanged
     * maintenance gate. Do not cache a busy refusal for a valid Trust request. */
    if (r != NULL && r->source_requested) {
        r->trust_observation = 0x10U;
        return true;
    }
    if (r == NULL ||
        !u5_cota_session_owner_take(&r->owner, r->route_request, sizeof(r->route_request),
                                    &request_length) ||
        !u5_cota_session_owner_decode(&r->owner, r->route_request, request_length, &frame) ||
        frame.operation != operation) {
        return false;
    }
    r->trust_observation = 0x20U;
    if (frame.flags != 0U || frame.transaction == 0U || !r->trust_bound ||
        r->trust_config.storage == NULL || r->trust_config.effect_allowed == NULL) {
        error[0] = 1U;
        goto reject;
    }
    r->trust_observation = 0x30U;
    if (!trust_authorized(r, &frame)) {
        goto reject;
    }
    r->trust_observation = 0x40U;
    if (operation == 16U) {
        if (frame.payload_length <= TRUST_FINISH_HEADER_BYTES ||
            frame.payload_length > U5_COTA_PAYLOAD_BYTES ||
            memcmp(frame.payload, "CTF1", 4U) != 0 ||
            ((size_t)frame.payload[4] | ((size_t)frame.payload[5] << 8U)) +
                    TRUST_FINISH_HEADER_BYTES !=
                frame.payload_length) {
            error[0] = 1U;
            goto reject;
        }
        capsule_length = (size_t)frame.payload[4] | ((size_t)frame.payload[5] << 8U);
        expected_target_epoch = read_le32(frame.payload + 6U);
        capsule = frame.payload + TRUST_FINISH_HEADER_BYTES;
    } else {
        const uint8_t *expected_magic =
            operation == 14U ? (const uint8_t *)"CTP1" : (const uint8_t *)"CTA1";
        if (frame.payload_length <= TRUST_REQUEST_HEADER_BYTES ||
            frame.payload_length > U5_COTA_PAYLOAD_BYTES ||
            memcmp(frame.payload, expected_magic, 4U) != 0 ||
            ((size_t)frame.payload[4] | ((size_t)frame.payload[5] << 8U)) +
                    TRUST_REQUEST_HEADER_BYTES !=
                frame.payload_length) {
            error[0] = 1U;
            goto reject;
        }
        capsule_length = (size_t)frame.payload[4] | ((size_t)frame.payload[5] << 8U);
        expected_predecessor_epoch = read_le32(frame.payload + 6U);
        expected_target_epoch = read_le32(frame.payload + 42U);
        capsule = frame.payload + TRUST_REQUEST_HEADER_BYTES;
    }
    r->trust_observation = 0x50U;
    if (capsule_length == 0U || capsule_length > TRUST_CAPSULE_MAX_BYTES ||
        !companion_u5_cota_trust_load(r->trust_config.storage, &current) ||
        !companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &current.snapshot,
                                                 &target, &already_applied) ||
        !companion_u5_cota_trust_snapshot_hash(&current.snapshot, current_hash) ||
        !companion_u5_cota_trust_snapshot_hash(&target, target_hash) ||
        !trust_digest(capsule, capsule_length, capsule_hash)) {
        error[0] = 2U;
        goto reject;
    }
    r->trust_observation = 0x60U;
    if (target.epoch == 0U ||
        target.epoch != current.snapshot.epoch + (already_applied ? 0U : 1U) ||
        expected_target_epoch != target.epoch) {
        error[0] = 2U;
        goto reject;
    }
    r->trust_observation = 0x70U;
    if (operation == 16U) {
        if (!already_applied || current.snapshot.epoch != expected_target_epoch ||
            memcmp(frame.payload + 10U, target_hash, sizeof(target_hash)) != 0) {
            error[0] = 2U;
            goto reject;
        }
        phase = 3U;
    } else {
        companion_u5_cota_trust_snapshot_t predecessor = current.snapshot;
        if (already_applied) {
            if (predecessor.epoch == 0U) {
                error[0] = 2U;
                goto reject;
            }
            --predecessor.epoch;
            if (!companion_u5_cota_trust_snapshot_hash(&predecessor, predecessor_hash)) {
                error[0] = 2U;
                goto reject;
            }
        } else {
            memcpy(predecessor_hash, current_hash, sizeof(predecessor_hash));
        }
        if (expected_predecessor_epoch == UINT32_MAX ||
            expected_target_epoch != expected_predecessor_epoch + 1U ||
            expected_predecessor_epoch != predecessor.epoch ||
            memcmp(frame.payload + 10U, predecessor_hash, sizeof(predecessor_hash)) != 0 ||
            (already_applied && current.snapshot.epoch != expected_target_epoch) ||
            (!already_applied && current.snapshot.epoch != expected_predecessor_epoch) ||
            memcmp(frame.payload + 46U, target_hash, sizeof(target_hash)) != 0) {
            error[0] = 2U;
            goto reject;
        }
        phase = already_applied ? 2U : 1U;
        r->trust_observation = 0x80U;
        if (operation == 15U) {
            bool committed_as_retry = false;
            if (!trust_authorized(r, &frame) ||
                !companion_u5_cota_trust_commit_reaffirm(r->trust_config.storage, capsule,
                                                         capsule_length, &current,
                                                         &committed_as_retry) ||
                committed_as_retry != already_applied ||
                !companion_u5_cota_trust_snapshot_hash(&current.snapshot, current_hash) ||
                current.snapshot.epoch != expected_target_epoch ||
                memcmp(current_hash, target_hash, sizeof(target_hash)) != 0) {
                error[0] = 4U;
                goto reject;
            }
            phase = 2U;
        }
    }
    r->trust_observation = 0x90U;
    if (!trust_authorized(r, &frame)) {
        error[0] = 4U;
        goto reject;
    }

    r->trust_observation = 0xf0U | phase;
    memcpy(response, "CTS1", 4U);
    response[4] = phase;
    write_le32(response + 8U, current.snapshot.epoch);
    memcpy(response + 12U, current_hash, sizeof(current_hash));
    write_le32(response + 44U, expected_target_epoch);
    memcpy(response + 48U, target_hash, sizeof(target_hash));
    memcpy(response + 80U, capsule_hash, sizeof(capsule_hash));
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 1U, response,
                                         sizeof(response));

reject:
    r->trust_observation |= error[0];
    return u5_cota_session_owner_respond(&r->owner, r->route_request, request_length, 3U, error,
                                         sizeof(error));
}

static bool entropy(void *context, uint8_t *out, size_t length) {
    companion_cota_runtime_t *r = context;
    if (out == NULL || length != sizeof(r->nonce) || r->nonce_used != length || r->entropy_failed)
        return false;
    memcpy(out, r->nonce, length);
    memset(r->nonce, 0, sizeof(r->nonce));
    r->nonce_used = 0U;
    r->entropy_waiting = false;
    return true;
}
bool companion_cota_runtime_application_available(const companion_cota_runtime_t *r) {
    return r != NULL && r->initialized && !r->recovery && r->owner.uart != NULL &&
           !r->owner.uart->cota_quarantined &&
           r->owner.generation == atomic_load_explicit(&r->owner.uart->rx_discontinuity_sequence,
                                                       memory_order_acquire) &&
           r->install.state == COMPANION_U5_COTA_INSTALL_IDLE && !r->install_reset_pending &&
           !r->rollback_reset_pending && r->admit.progress.state != U5_COTA_ADMIT_CHECKING;
}

bool companion_cota_runtime_queue(companion_cota_runtime_t *r, const uint8_t *wire, size_t n) {
    if (r == NULL || !r->initialized || r->recovery || wire == NULL || n == 0U ||
        n > U5_COTA_MAX_FRAME_BYTES || r->tx_count == COMPANION_COTA_TX_SLOTS)
        return false;
    unsigned slot = (r->tx_head + r->tx_count) % COMPANION_COTA_TX_SLOTS;
    memcpy(r->tx[slot].bytes, wire, n);
    r->tx[slot].length = n;
    ++r->tx_count;
    return true;
}
static bool owner_send(void *context, const uint8_t *wire, size_t n) {
    return companion_cota_runtime_queue(context, wire, n);
}
bool companion_cota_runtime_init(companion_cota_runtime_t *r, companion_u5_s3_uart_adapter_t *uart,
                                 companion_cota_rng_word_fn random_word,
                                 companion_cota_tx_start_fn start_tx, void *context) {
    if (r == NULL || uart == NULL || random_word == NULL || start_tx == NULL)
        return false;
    memset(r, 0, sizeof(*r));
    atomic_init(&r->tx_complete, false);
    atomic_init(&r->tx_fault, false);
    atomic_init(&r->tx_start_success_count, 0U);
    atomic_init(&r->tx_start_failure_count, 0U);
    atomic_init(&r->tx_complete_count, 0U);
    atomic_init(&r->tx_fault_count, 0U);
    atomic_init(&r->last_admit_rejection, 0U);
    r->random_word = random_word;
    r->start_tx = start_tx;
    r->context = context;
    r->initialized = u5_cota_session_owner_init(&r->owner, uart, entropy, owner_send, r);
    return r->initialized;
}
bool companion_cota_runtime_bind_pair_record(companion_cota_runtime_t *r,
                                             u5_cota_pair_record_read_fn read_record,
                                             void *context) {
    return r != NULL && r->initialized && !r->recovery &&
           u5_cota_session_owner_bind_pair_record(&r->owner, read_record, context);
}
bool companion_cota_runtime_bind_admit(companion_cota_runtime_t *r,
                                       const companion_cota_runtime_admit_config_t *config) {
    u5_cota_admit_config_t handler;
    if (r == NULL || !r->initialized || r->recovery || r->admit_bound || config == NULL ||
        r->peer_facts == NULL || config->policy == NULL || config->workspace == NULL ||
        !nonzero(config->policy_sha256, sizeof(config->policy_sha256)) ||
        config->deadline_ms == 0U || config->deadline_ms > INT32_MAX ||
        config->read_timeout_ms == 0U || config->read_timeout_ms > INT32_MAX ||
        config->eligible == NULL || config->build_body == NULL || config->publish == NULL ||
        config->abort == NULL)
        return false;
    r->admit_config = *config;
    handler = (u5_cota_admit_config_t){.eligible = admit_eligible,
                                       .step = admit_step,
                                       .publish = admit_publish,
                                       .abort = admit_abort,
                                       .context = r,
                                       .deadline_ms = config->deadline_ms};
    if (!u5_cota_admit_init(&r->admit, &r->owner, &handler)) {
        memset(&r->admit_config, 0, sizeof(r->admit_config));
        return false;
    }
    admit_reset_worker(r);
    r->admit_bound = true;
    return true;
}
bool companion_cota_runtime_bind_source_policy(companion_cota_runtime_t *r,
                                               companion_cota_source_ready_fn ready,
                                               companion_cota_source_prepare_fn prepare,
                                               void *context) {
    if (r == NULL || !r->initialized || r->recovery || r->admit_bound || r->source_ready != NULL ||
        r->peer_facts == NULL || ready == NULL || prepare == NULL) {
        return false;
    }
    r->source_ready = ready;
    r->source_prepare = prepare;
    r->source_context = context;
    return true;
}

static COMPANION_COTA_RUNTIME_NOINLINE bool service_source_policy(companion_cota_runtime_t *r,
                                                                  uint32_t now_ms) {
    companion_u5_cota_snapshot_t peer;
    u5_cota_snapshot_provenance_t provenance;
    companion_cota_runtime_admit_config_t config;
    size_t length = 0U;
    uint8_t reason;
    if (r->admit_bound || r->source_ready == NULL || r->source_prepare == NULL) {
        return true;
    }
    uint8_t session[U5_COTA_SESSION_BYTES];
    if (!u5_cota_session_owner_session(&r->owner, session)) {
        return true;
    }
    if (!r->source_requested) {
        /* Serve a validated inbound request before starting another background
         * query. Otherwise Trust's quiet gate rejects a query we just started. */
        if ((r->owner.incoming.request_length != 0U && r->owner.incoming.response_length == 0U) ||
            r->owner.uart->frame_length != 0U || r->owner.uart->cota_length != 0U ||
            r->owner.uart->cota_pending ||
            atomic_load_explicit(&r->owner.uart->rx_write_index, memory_order_acquire) !=
                atomic_load_explicit(&r->owner.uart->rx_read_index, memory_order_acquire)) {
            return true;
        }
        if ((r->source_retry_wait &&
             now_ms - r->source_retry_at_ms < COMPANION_COTA_SOURCE_RETRY_MS) ||
            !r->source_ready(r->source_context) || r->owner.outgoing.pending ||
            r->owner.reader.state != U5_COTA_READER_IDLE ||
            r->owner.snapshot_state != U5_COTA_SNAPSHOT_IDLE) {
            return true;
        }
        if (!u5_cota_session_owner_snapshot_start(&r->owner, 0U, COMPANION_COTA_SOURCE_RETRY_MS)) {
            return false;
        }
        r->source_requested = true;
        return true;
    }
    if (r->owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT) {
        return true;
    }
    r->source_requested = false;
    r->source_retry_wait = true;
    r->source_retry_at_ms = now_ms;
    if (r->owner.snapshot_state == U5_COTA_SNAPSHOT_ERROR) {
        return u5_cota_session_owner_snapshot_reject_take(&r->owner, 0U, &reason);
    }
    if (!u5_cota_session_owner_snapshot_take_provenance(
            &r->owner, 0U, r->admit_snapshot, sizeof(r->admit_snapshot), &length, &provenance) ||
        memcmp(provenance.session, session, sizeof(provenance.session)) != 0 ||
        now_ms - provenance.received_at_ms > COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS ||
        !companion_u5_cota_snapshot_decode(r->admit_snapshot, length, &peer)) {
        return false;
    }
    memset(r->admit_snapshot, 0, sizeof(r->admit_snapshot));
    memset(&config, 0, sizeof(config));
    if (peer.flags !=
            (COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
             COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT) ||
        peer.candidate_running || peer.trial_attempts != 0U || peer.active_transaction != 0U ||
        peer.security_counter == 0U || peer.security_counter != peer.rollback_floor ||
        strcmp(peer.hardware, "ESP32-S3-N16R8") != 0) {
        return true;
    }
    if (!r->source_prepare(r->source_context, &peer, &provenance, now_ms, &config)) {
        return true;
    }
    if (companion_cota_runtime_bind_admit(r, &config))
        return true;
    if (config.release_unpersisted != NULL)
        (void)config.release_unpersisted(config.context);
    return false;
}
bool companion_cota_runtime_bind_peer_facts(companion_cota_runtime_t *r,
                                            companion_u5_cota_peer_facts_owner_t *owner) {
    if (r == NULL || !r->initialized || r->recovery || r->admit_bound || r->peer_facts != NULL ||
        owner == NULL || !owner->initialized) {
        return false;
    }
    r->peer_facts = owner;
    return true;
}
bool companion_cota_runtime_bind_snapshot(companion_cota_runtime_t *r,
                                          companion_cota_snapshot_read_fn read, void *context) {
    if (r == NULL || !r->initialized || r->recovery || r->snapshot_bound || read == NULL)
        return false;
    r->snapshot_read = read;
    r->snapshot_context = context;
    r->snapshot_bound = true;
    return true;
}

bool companion_cota_runtime_bind_snapshot_error_class(
    companion_cota_runtime_t *r, companion_cota_snapshot_error_class_fn classify) {
    if (r == NULL || !r->initialized || r->snapshot_error_class != NULL || classify == NULL) {
        return false;
    }
    r->snapshot_error_class = classify;
    return true;
}

bool companion_cota_runtime_bind_durable_state(companion_cota_runtime_t *r,
                                               companion_cota_durable_state_read_fn read_state,
                                               void *context) {
    if (r == NULL || !r->initialized || r->recovery || r->durable_state_read != NULL ||
        read_state == NULL || context == NULL) {
        return false;
    }
    r->durable_state_read = read_state;
    r->durable_state_context = context;
    return true;
}
bool companion_cota_runtime_bind_health(companion_cota_runtime_t *r,
                                        companion_cota_health_read_fn read, void *context) {
    if (r == NULL || !r->initialized || r->recovery || r->health_bound || read == NULL) {
        return false;
    }
    r->health_read = read;
    r->health_context = context;
    r->health_bound = true;
    return true;
}
bool companion_cota_runtime_bind_decision(companion_cota_runtime_t *r,
                                          companion_cota_decision_prepare_fn prepare,
                                          void *context) {
    if (r == NULL || !r->initialized || r->recovery || r->decision_bound ||
        r->owner.state != U5_COTA_OWNER_ACTIVE || prepare == NULL) {
        return false;
    }
    r->decision_prepare = prepare;
    r->decision_context = context;
    r->decision_bound = true;
    return true;
}
bool companion_cota_runtime_bind_install(companion_cota_runtime_t *r,
                                         const companion_u5_cota_install_owner_config_t *config) {
    if (r == NULL || !r->initialized || r->recovery || r->install_bound || config == NULL ||
        !companion_u5_cota_install_owner_init(&r->install, config)) {
        return false;
    }
    r->install_bound = true;
    return true;
}
bool companion_cota_runtime_bind_rollback(companion_cota_runtime_t *r,
                                          companion_cota_rollback_prepare_fn prepare,
                                          void *context) {
    if (r == NULL || !r->initialized || r->recovery || r->rollback_bound || !r->install_bound ||
        prepare == NULL) {
        return false;
    }
    r->rollback_prepare = prepare;
    r->rollback_context = context;
    r->rollback_bound = true;
    return true;
}
bool companion_cota_runtime_bind_trust(companion_cota_runtime_t *r,
                                       const companion_cota_runtime_trust_config_t *config) {
    if (r == NULL || !r->initialized || r->recovery || r->trust_bound || config == NULL ||
        config->storage == NULL || config->storage->read == NULL ||
        config->storage->erase == NULL || config->storage->program == NULL ||
        config->effect_allowed == NULL) {
        return false;
    }
    r->trust_config = *config;
    r->trust_bound = true;
    return true;
}
void companion_cota_runtime_tx_complete(companion_cota_runtime_t *r) {
    if (r != NULL) {
        atomic_fetch_add_explicit(&r->tx_complete_count, 1U, memory_order_relaxed);
        atomic_store_explicit(&r->tx_complete, true, memory_order_release);
    }
}
void companion_cota_runtime_tx_fault(companion_cota_runtime_t *r) {
    if (r != NULL) {
        atomic_fetch_add_explicit(&r->tx_fault_count, 1U, memory_order_relaxed);
        atomic_store_explicit(&r->tx_fault, true, memory_order_release);
    }
}
void companion_cota_runtime_invalidate(companion_cota_runtime_t *r) {
    if (r == NULL || !r->initialized || r->recovery)
        return;
    if (r->admit_bound && r->admit.initialized)
        u5_cota_admit_invalidate(&r->admit);
    else
        u5_cota_session_owner_invalidate(&r->owner);
    if (r->admit_bound && r->admit_config.release_unpersisted != NULL &&
        r->admit_config.release_unpersisted(r->admit_config.context)) {
        memset(&r->admit, 0, sizeof(r->admit));
        memset(&r->admit_config, 0, sizeof(r->admit_config));
        r->admit_bound = false;
    }
    companion_u5_s3_uart_adapter_suspend_cota(r->owner.uart);
    admit_reset_worker(r);
    r->install_admission_bound = false;
    r->install_probe_pending = false;
    r->install_reset_pending = false;
    r->install_probe_waiting_slot = false;
    r->rollback_reset_pending = false;
    r->rollback_transaction = 0U;
    memset(&r->rollback_identity, 0, sizeof(r->rollback_identity));
    memset(r->rollback_session, 0, sizeof(r->rollback_session));
    r->source_requested = false;
    r->source_retry_wait = false;
    r->decision_bound = false;
    r->decision_prepare = NULL;
    r->decision_context = NULL;
    if (r->install_bound) {
        companion_u5_cota_install_owner_suspend(&r->install);
    }
    memset(r->nonce, 0, sizeof(r->nonce));
    r->nonce_used = 0U;
    r->entropy_waiting = false;
    r->partial_active = false;
    r->recovery = true;
    /* Retain TX storage until caller has stopped the physical transmitter. */
}
bool companion_cota_runtime_recovered(companion_cota_runtime_t *r) {
    if (r == NULL || !r->initialized || !r->recovery)
        return false;
    if (!r->entropy_failed && !u5_cota_session_owner_rearm(&r->owner))
        return false;
    r->tx_active = false;
    r->tx_head = r->tx_count = 0U;
    atomic_store_explicit(&r->tx_complete, false, memory_order_release);
    atomic_store_explicit(&r->tx_fault, false, memory_order_release);
    admit_reset_worker(r);
    r->recovery = false;
    return true;
}
static bool service_entropy(companion_cota_runtime_t *r, uint32_t now_ms) {
    if (r->nonce_used == sizeof(r->nonce))
        return true;
    if (!r->entropy_waiting) {
        r->entropy_waiting = true;
        r->entropy_started_ms = now_ms;
    }
    /* Four ready-register probes maximum; no wait for peripheral readiness. */
    for (unsigned i = 0U; i < 4U && r->nonce_used < sizeof(r->nonce); ++i) {
        uint32_t word = 0U;
        companion_cota_rng_result_t result = r->random_word(r->context, &word);
        if (result == COMPANION_COTA_RNG_FAILED) {
            r->entropy_failed = true;
            break;
        }
        if (result == COMPANION_COTA_RNG_WAIT)
            break;
        for (unsigned j = 0U; j < 4U; ++j)
            r->nonce[r->nonce_used++] = (uint8_t)(word >> (8U * j));
    }
    if (r->nonce_used != sizeof(r->nonce) &&
        now_ms - r->entropy_started_ms >= COMPANION_COTA_PARTIAL_TIMEOUT_MS)
        r->entropy_failed = true;
    return !r->entropy_failed;
}
static void service_tx(companion_cota_runtime_t *r, uint32_t now_ms) {
    if (atomic_exchange_explicit(&r->tx_fault, false, memory_order_acq_rel)) {
        companion_cota_runtime_invalidate(r);
        return;
    }
    if (r->tx_active && atomic_exchange_explicit(&r->tx_complete, false, memory_order_acq_rel)) {
        r->tx_active = false;
        r->tx_head = (r->tx_head + 1U) % COMPANION_COTA_TX_SLOTS;
        --r->tx_count;
    }
    if (r->tx_active && now_ms - r->tx_started_ms >= COMPANION_COTA_TX_TIMEOUT_MS) {
        companion_cota_runtime_invalidate(r);
        return;
    }
    if (!r->tx_active && r->tx_count != 0U) {
        atomic_store_explicit(&r->tx_complete, false, memory_order_release);
        r->tx_active = true;
        r->tx_started_ms = now_ms;
        companion_cota_tx_slot_t *slot = &r->tx[r->tx_head];
        if (!r->start_tx(r->context, slot->bytes, slot->length)) {
            atomic_fetch_add_explicit(&r->tx_start_failure_count, 1U, memory_order_relaxed);
            companion_cota_runtime_invalidate(r);
            return;
        }
        atomic_fetch_add_explicit(&r->tx_start_success_count, 1U, memory_order_relaxed);
    }
}
bool companion_cota_runtime_drain_tx(companion_cota_runtime_t *r, uint32_t now_ms) {
    if (r == NULL || !r->initialized)
        return false;
    /* Keep the ordinary RX-generation guard before any existing queued send. */
    if (!r->recovery &&
        ((uint32_t)atomic_load_explicit(&r->owner.uart->rx_discontinuity_sequence,
                                        memory_order_acquire) != r->owner.generation ||
         r->owner.uart->cota_quarantined || r->owner.state == U5_COTA_OWNER_RECOVERY))
        companion_cota_runtime_invalidate(r);
    if (!r->recovery)
        service_tx(r, now_ms);
    return !r->tx_active && r->tx_count == 0U;
}

static bool partial_read_reply_within_attempt(const companion_cota_runtime_t *r, uint32_t now_ms) {
    const u5_cota_tx_window_t *tx = &r->owner.outgoing;
    const uint8_t *header = r->owner.uart->cota_frame;
    const size_t identity_offset = 8U;
    if (r->owner.reader.state != U5_COTA_READER_WAIT || !tx->authenticated || !tx->pending ||
        tx->attempts == 0U || tx->request_length < U5_COTA_HEADER_BYTES ||
        r->owner.uart->cota_length < U5_COTA_HEADER_BYTES) {
        return false;
    }
    const size_t payload_bytes = (size_t)header[6] | ((size_t)header[7] << 8U);
    /* A split READ response may finish within its current request attempt.
     * A resend changes sent_ms and cannot extend the deadline of old bytes.
     * Header matching only defers recovery. Full CRC and authentication still
     * run before the reader can consume any data. */
    return header[4] == 4U && header[5] == 1U && payload_bytes == r->owner.reader.count &&
           memcmp(header, tx->request, 5U) == 0 &&
           memcmp(header + identity_offset, tx->request + identity_offset,
                  U5_COTA_HEADER_BYTES - identity_offset) == 0 &&
           r->partial_started_ms - tx->sent_ms < tx->timeout_ms &&
           now_ms - tx->sent_ms < tx->timeout_ms;
}

void companion_cota_runtime_poll(companion_cota_runtime_t *r, uint32_t now_ms) {
    if (r == NULL || !r->initialized || r->recovery)
        return;
    r->admit_now_ms = now_ms;
    /* Observe RX loss before starting ANY queued reply. A stale response must
     * never enter the transmitter after its session generation was revoked. */
    const uint32_t generation = (uint32_t)atomic_load_explicit(
        &r->owner.uart->rx_discontinuity_sequence, memory_order_acquire);
    const uint32_t rx_activity =
        (uint32_t)atomic_load_explicit(&r->owner.uart->rx_activity_sequence, memory_order_acquire);
    if ((!r->entropy_failed &&
         (generation != r->owner.generation || r->owner.uart->cota_quarantined ||
          r->owner.state == U5_COTA_OWNER_RECOVERY)) ||
        (r->entropy_failed && r->owner.uart->cota_quarantined)) {
        companion_cota_runtime_invalidate(r);
        return;
    }
    service_tx(r, now_ms);
    if (r->recovery)
        return;
    const bool receive_drained =
        r->owner.uart->frame_length == 0U && r->owner.uart->cota_length == 0U &&
        !r->owner.uart->cota_pending &&
        atomic_load_explicit(&r->owner.uart->rx_write_index, memory_order_acquire) ==
            atomic_load_explicit(&r->owner.uart->rx_read_index, memory_order_acquire);
    if (r->install_reset_pending && !r->tx_active && r->tx_count == 0U && receive_drained) {
        if (!r->install_reset_attempted && !r->rollback_restricted && r->install_admission_bound &&
            r->install.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED &&
            r->install.config.stable_power(r->install.config.context) &&
            r->install.config.safety_ok(r->install.config.context) &&
            r->install.config.trial_reset_ready != NULL &&
            r->install.config.trial_reset_ready(r->install.config.context) &&
            generation == (uint32_t)atomic_load_explicit(&r->owner.uart->rx_discontinuity_sequence,
                                                         memory_order_acquire) &&
            rx_activity == (uint32_t)atomic_load_explicit(&r->owner.uart->rx_activity_sequence,
                                                          memory_order_acquire)) {
            r->install_reset_pending = false;
            r->install_reset_attempted = true;
            r->install.config.request_reset(r->install.config.context);
            return;
        }
    }
    if (r->rollback_reset_pending && !r->tx_active && r->tx_count == 0U && receive_drained) {
        uint8_t state = 0U;
        uint8_t session[U5_COTA_SESSION_BYTES];
        if (r->rollback_reset_attempted || !r->rollback_bound ||
            !u5_cota_session_owner_session(&r->owner, session) ||
            memcmp(r->rollback_session, session, sizeof(r->rollback_session)) != 0) {
            r->rollback_reset_pending = false;
        } else {
            const companion_u5_cota_image_error_t error =
                r->rollback_prepare(r->rollback_context, r->rollback_transaction, now_ms,
                                    &r->rollback_identity, &state);
            if (error == COMPANION_U5_COTA_IMAGE_ERROR_NONE && state == 1U) {
                if (generation ==
                        (uint32_t)atomic_load_explicit(&r->owner.uart->rx_discontinuity_sequence,
                                                       memory_order_acquire) &&
                    rx_activity ==
                        (uint32_t)atomic_load_explicit(&r->owner.uart->rx_activity_sequence,
                                                       memory_order_acquire)) {
                    r->rollback_reset_pending = false;
                    r->rollback_reset_attempted = true;
                    r->install.config.request_reset(r->install.config.context);
                    return;
                }
            } else if (error != COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE &&
                       error != COMPANION_U5_COTA_IMAGE_ERROR_BUSY &&
                       error != COMPANION_U5_COTA_IMAGE_ERROR_POWER &&
                       error != COMPANION_U5_COTA_IMAGE_ERROR_SAFETY) {
                r->rollback_reset_pending = false;
            }
        }
    }
    if (r->entropy_failed) {
        /* RNG failed permanently: legacy frames remain available after the
         * explicit physical recovery. COTA stays disabled until next boot. */
        (void)companion_u5_s3_uart_adapter_drain(r->owner.uart, now_ms, 1024U);
        return;
    }
    if (!service_entropy(r, now_ms)) {
        companion_cota_runtime_invalidate(r);
        return;
    }
    /* Delay a first HELLO until a complete fresh hardware nonce is available. */
    if (r->owner.state != U5_COTA_OWNER_HELLO || r->nonce_used == sizeof(r->nonce)) {
        if (!u5_cota_session_owner_poll(&r->owner, now_ms)) {
            companion_cota_runtime_invalidate(r);
            return;
        }
    }
    bool partial = r->owner.uart->cota_length != 0U;
    if (!partial) {
        r->partial_active = false;
    } else if (!r->partial_active) {
        r->partial_active = true;
        r->partial_started_ms = now_ms;
    } else if (now_ms - r->partial_started_ms >= COMPANION_COTA_PARTIAL_TIMEOUT_MS &&
               !partial_read_reply_within_attempt(r, now_ms)) {
        companion_cota_runtime_invalidate(r);
        return;
    }
    if (r->owner.state == U5_COTA_OWNER_ACTIVE) {
        if (!service_source_policy(r, now_ms)) {
            companion_cota_runtime_invalidate(r);
            return;
        }
        if (r->install_bound && !r->owner.pair_record_bound && !r->owner.pair_authenticated &&
            !r->install_admission_bound && !r->install_faulted && !r->rollback_restricted &&
            r->admit.progress.state == U5_COTA_ADMIT_VERIFIED && !install_bind_admission(r)) {
            r->install_faulted = true;
            r->install_admission_bound = false;
            r->install_reset_pending = false;
            companion_u5_cota_install_owner_suspend(&r->install);
        } else if (r->install_bound && r->install_admission_bound && !r->install_faulted &&
                   !r->rollback_restricted && !companion_u5_cota_install_owner_poll(&r->install)) {
            r->install_faulted = true;
            r->install_admission_bound = false;
            r->install_reset_pending = false;
            companion_u5_cota_install_owner_suspend(&r->install);
        }
        if (!r->recovery && r->owner.incoming.request_length != 0U &&
            r->owner.incoming.response_length == 0U) {
            u5_cota_frame_t frame;
            if (!u5_cota_session_owner_decode(&r->owner, r->owner.incoming.request,
                                              r->owner.incoming.request_length, &frame)) {
                companion_cota_runtime_invalidate(r);
            } else if (frame.operation == 2U) {
                if (!route_snapshot(r)) {
                    companion_cota_runtime_invalidate(r);
                }
            } else if (frame.operation == 17U) {
                if (!route_durable_state(r)) {
                    companion_cota_runtime_invalidate(r);
                }
            } else if (frame.operation == 9U) {
                if (!route_health(r)) {
                    companion_cota_runtime_invalidate(r);
                }
            } else if (frame.operation == 10U) {
                if (!route_decide(r)) {
                    companion_cota_runtime_invalidate(r);
                }
            } else if (frame.operation == 12U) {
                if (!route_rollback(r)) {
                    companion_cota_runtime_invalidate(r);
                }
            } else if (frame.operation >= 14U && frame.operation <= 16U) {
                if (!route_trust(r, frame.operation)) {
                    companion_cota_runtime_invalidate(r);
                }
            } else if (frame.operation >= 5U && frame.operation <= 8U) {
                if ((frame.operation == 5U || frame.operation == 8U) &&
                    install_request_waiting(r, &frame)) {
                    return;
                }
                if (!route_install(r)) {
                    companion_cota_runtime_invalidate(r);
                }
            }
        }
        if (r->recovery) {
            return;
        }
        /* A bound admission worker requires the authenticated session. During
         * a fresh HELLO/PAIR_AUTH, leave queued handshake replies with the
         * session owner instead of revoking them as stale admission work. */
        if (r->owner.pair_record_bound && !r->owner.pair_authenticated) {
            return;
        }
        if (r->admit_bound && !r->rollback_restricted) {
            if (!u5_cota_admit_poll(&r->admit, now_ms)) {
                companion_cota_runtime_invalidate(r);
            } else if (r->admit.progress.state == U5_COTA_ADMIT_REJECTED) {
                atomic_store_explicit(&r->last_admit_rejection, r->admit.progress.reason,
                                      memory_order_relaxed);
            }
        } else if (r->owner.incoming.request_length != 0U && r->owner.incoming.request[4] == 3U &&
                   r->owner.incoming.response_length == 0U && !reject_unbound_admit(r)) {
            companion_cota_runtime_invalidate(r);
        }
    }
}
