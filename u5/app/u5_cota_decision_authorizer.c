#include "u5_cota_decision_authorizer.h"

#include <limits.h>
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

static const uint8_t k_decision_domain[] = "COTA-JOINT-DECISION-V1";

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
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

static bool fresh(uint32_t now_ms, uint32_t observed_at_ms, uint32_t maximum_age_ms) {
    const uint32_t age = now_ms - observed_at_ms;
    return now_ms != 0U && observed_at_ms != 0U && age <= (uint32_t)INT32_MAX &&
           age <= maximum_age_ms;
}

bool companion_u5_cota_decision_id(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                   uint8_t digest[32]) {
    struct tc_sha256_state_struct sha;
    return body != NULL && digest != NULL && tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, k_decision_domain, sizeof(k_decision_domain)) ==
               TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, body, U5_COTA_ADMIT_BODY_BYTES) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS;
}

static void clear_observation(companion_u5_cota_decision_authorizer_t *owner) {
    memset(owner->body, 0, sizeof(owner->body));
    memset(owner->decision_sha256, 0, sizeof(owner->decision_sha256));
    memset(owner->session, 0, sizeof(owner->session));
    owner->healthy_since_ms = 0U;
    owner->last_healthy_ms = 0U;
    owner->last_outbound_sequence = 0U;
    owner->last_peer_snapshot_sequence = 0U;
    owner->last_peer_received_at_ms = 0U;
    owner->decide_requested_at_ms = 0U;
    owner->outbound_sequence_at_decide = 0U;
    owner->peer_decision_received_at_ms = 0U;
    owner->active = false;
    owner->decide_requested = false;
    owner->peer_decision_proven = false;
}

bool companion_u5_cota_decision_authorizer_init(
    companion_u5_cota_decision_authorizer_t *owner,
    const companion_u5_cota_admission_storage_t *storage,
    companion_u5_cota_decision_evidence_read_fn read_evidence, void *evidence_context) {
    if (owner == NULL || storage == NULL || storage->read == NULL || storage->erase == NULL ||
        storage->program == NULL || read_evidence == NULL) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->storage = *storage;
    owner->read_evidence = read_evidence;
    owner->evidence_context = evidence_context;
    owner->initialized = true;
    return true;
}

void companion_u5_cota_decision_authorizer_invalidate(
    companion_u5_cota_decision_authorizer_t *owner) {
    if (owner != NULL) {
        clear_observation(owner);
    }
}

static bool candidate_matches(const companion_u5_cota_snapshot_t *snapshot,
                              const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                              const uint8_t decision_sha256[32], bool peer) {
    const uint16_t required =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE | COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    const size_t image_offset = peer ? 208U : 176U;
    const size_t floor_offset = peer ? 252U : 248U;
    const size_t counter_offset = peer ? 260U : 256U;
    const char *hardware = peer ? "ESP32-S3-N16R8" : "STM32U575";
    return snapshot != NULL && companion_u5_cota_snapshot_validate(snapshot) &&
           (snapshot->flags & required) == required &&
           (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U &&
           snapshot->candidate_running && snapshot->active_transaction == read32(body + 4U) &&
           snapshot->security_counter == read32(body + counter_offset) &&
           snapshot->rollback_floor == read32(body + floor_offset) &&
           snapshot->trust_epoch == read32(body + 76U) &&
           strcmp(snapshot->hardware, hardware) == 0 &&
           memcmp(snapshot->image_sha256, body + image_offset, 32U) == 0 &&
           memcmp(snapshot->trust_sha256, body + 80U, 32U) == 0 &&
           memcmp(snapshot->active_package_sha256, body + 12U, 32U) == 0 &&
           ((snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) == 0U ||
            memcmp(snapshot->durable_decision_sha256, decision_sha256, 32U) == 0);
}

static bool health_matches(const companion_u5_cota_health_t *health,
                           const companion_u5_cota_snapshot_t *local, uint32_t now_ms) {
    return health != NULL && companion_u5_cota_health_validate(health) &&
           health->valid_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK &&
           health->healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK &&
           fresh(now_ms, health->observed_at_ms, COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS) &&
           health->security_counter == local->security_counter &&
           health->rollback_floor == local->rollback_floor &&
           memcmp(health->package_sha256, local->active_package_sha256, 32U) == 0 &&
           memcmp(health->image_sha256, local->image_sha256, 32U) == 0;
}

static bool observe(companion_u5_cota_decision_authorizer_t *owner,
                    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                    const companion_u5_cota_decision_evidence_t *evidence, uint32_t now_ms) {
    if (owner == NULL || !owner->initialized || body == NULL || evidence == NULL) {
        return false;
    }
    if (!companion_u5_cota_admission_body_validate(body) || now_ms == 0U ||
        !nonzero(evidence->session, sizeof(evidence->session)) ||
        !evidence->peer_response_matched || !evidence->physical_binding_verified ||
        !evidence->release_security_verified ||
        !companion_u5_cota_decision_write_permitted(evidence) ||
        evidence->peer_snapshot_sequence == 0U ||
        evidence->peer_snapshot_sequence > evidence->outbound_sequence ||
        !fresh(now_ms, evidence->peer_received_at_ms, COMPANION_U5_COTA_DECISION_PEER_FRESH_MS)) {
        clear_observation(owner);
        return false;
    }
    if (!owner->active || memcmp(owner->body, body, sizeof(owner->body)) != 0 ||
        memcmp(owner->session, evidence->session, sizeof(owner->session)) != 0) {
        clear_observation(owner);
        if (!companion_u5_cota_decision_id(body, owner->decision_sha256)) {
            clear_observation(owner);
            return false;
        }
        memcpy(owner->body, body, sizeof(owner->body));
        memcpy(owner->session, evidence->session, sizeof(owner->session));
        owner->active = true;
        owner->healthy_since_ms = now_ms;
    } else if (evidence->outbound_sequence < owner->last_outbound_sequence ||
               evidence->peer_snapshot_sequence < owner->last_peer_snapshot_sequence ||
               (evidence->peer_snapshot_sequence == owner->last_peer_snapshot_sequence &&
                evidence->peer_received_at_ms != owner->last_peer_received_at_ms) ||
               (owner->last_peer_received_at_ms != 0U &&
                evidence->peer_snapshot_sequence > owner->last_peer_snapshot_sequence &&
                evidence->peer_received_at_ms - owner->last_peer_received_at_ms >
                    (uint32_t)INT32_MAX)) {
        clear_observation(owner);
        return false;
    }
    if (evidence->local_snapshot == NULL || evidence->local_snapshot->observed_timestamp_ms == 0U ||
        evidence->local_snapshot->observed_timestamp_ms > UINT32_MAX ||
        !fresh(now_ms, (uint32_t)evidence->local_snapshot->observed_timestamp_ms,
               COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS) ||
        !candidate_matches(evidence->local_snapshot, body, owner->decision_sha256, false) ||
        !candidate_matches(evidence->peer_snapshot, body, owner->decision_sha256, true) ||
        !health_matches(evidence->local_health, evidence->local_snapshot, now_ms)) {
        clear_observation(owner);
        return false;
    }
    if (owner->last_healthy_ms != 0U) {
        const uint32_t elapsed = now_ms - owner->last_healthy_ms;
        if (elapsed > (uint32_t)INT32_MAX || elapsed > COMPANION_U5_COTA_DECISION_MAX_GAP_MS) {
            clear_observation(owner);
            if (!companion_u5_cota_decision_id(body, owner->decision_sha256)) {
                return false;
            }
            memcpy(owner->body, body, sizeof(owner->body));
            memcpy(owner->session, evidence->session, sizeof(owner->session));
            owner->active = true;
            owner->healthy_since_ms = now_ms;
        }
    }
    owner->last_healthy_ms = now_ms;
    owner->last_outbound_sequence = evidence->outbound_sequence;
    owner->last_peer_snapshot_sequence = evidence->peer_snapshot_sequence;
    owner->last_peer_received_at_ms = evidence->peer_received_at_ms;
    if (owner->decide_requested) {
        const uint32_t after_decide = evidence->peer_received_at_ms - owner->decide_requested_at_ms;
        owner->peer_decision_proven =
            (evidence->peer_snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) !=
                0U &&
            evidence->peer_snapshot_sequence > owner->outbound_sequence_at_decide &&
            after_decide <= (uint32_t)INT32_MAX;
        owner->peer_decision_received_at_ms =
            owner->peer_decision_proven ? evidence->peer_received_at_ms : 0U;
    }
    return true;
}

bool companion_u5_cota_decision_authorizer_sample(companion_u5_cota_decision_authorizer_t *owner,
                                                  uint32_t now_ms) {
    companion_u5_cota_decision_evidence_t evidence = {0};
    if (owner == NULL || !owner->initialized || now_ms == 0U ||
        companion_u5_cota_admission_load(&owner->storage, &owner->scratch_admission) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !owner->scratch_admission.peripheral_baseline_valid ||
        owner->scratch_admission.peripheral_baseline_mask == 0U ||
        !owner->read_evidence(owner->evidence_context, read32(owner->scratch_admission.body + 4U),
                              now_ms, &evidence) ||
        !observe(owner, owner->scratch_admission.body, &evidence, now_ms)) {
        if (owner != NULL) {
            clear_observation(owner);
        }
        return false;
    }
    return true;
}

static bool ready(const companion_u5_cota_decision_authorizer_t *owner,
                  const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t now_ms) {
    const uint32_t window = now_ms - owner->healthy_since_ms;
    return owner->active && owner->decide_requested && owner->peer_decision_proven &&
           memcmp(owner->body, body, sizeof(owner->body)) == 0 && window <= (uint32_t)INT32_MAX &&
           window >= COMPANION_U5_COTA_DECISION_HEALTH_WINDOW_MS &&
           fresh(now_ms, owner->last_healthy_ms, COMPANION_U5_COTA_DECISION_MAX_GAP_MS) &&
           fresh(now_ms, owner->peer_decision_received_at_ms,
                 COMPANION_U5_COTA_DECISION_PEER_FRESH_MS);
}

typedef struct {
    const companion_u5_cota_decision_authorizer_t *owner;
    uint32_t now_ms;
    bool invoked;
} journal_authority_t;

static bool authorize_journal(void *context, const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                              const companion_u5_cota_admission_state_t *current) {
    journal_authority_t *authority = context;
    if (authority == NULL || authority->invoked || authority->owner == NULL) {
        return false;
    }
    authority->invoked = true;
    return current != NULL && current->initialized && current->peripheral_baseline_valid &&
           current->peripheral_baseline_mask != 0U &&
           memcmp(current->body, body, sizeof(current->body)) == 0 &&
           ready(authority->owner, body, authority->now_ms);
}

bool companion_u5_cota_decision_authorizer_prepare(
    void *context, uint32_t transaction, uint32_t now_ms,
    const uint8_t proposed[U5_COTA_ADMIT_BODY_BYTES],
    uint8_t durable_readback[U5_COTA_ADMIT_BODY_BYTES]) {
    companion_u5_cota_decision_authorizer_t *owner = context;
    journal_authority_t authority = {.owner = owner, .now_ms = now_ms};
    if (durable_readback != NULL) {
        memset(durable_readback, 0, U5_COTA_ADMIT_BODY_BYTES);
    }
    if (owner == NULL || !owner->initialized || proposed == NULL || durable_readback == NULL ||
        transaction == 0U || read32(proposed + 4U) != transaction ||
        !companion_u5_cota_decision_authorizer_sample(owner, now_ms) ||
        memcmp(owner->body, proposed, sizeof(owner->body)) != 0) {
        if (owner != NULL) {
            clear_observation(owner);
        }
        return false;
    }
    if (!owner->decide_requested) {
        owner->decide_requested = true;
        owner->decide_requested_at_ms = now_ms;
        owner->outbound_sequence_at_decide = owner->last_outbound_sequence;
        return false;
    }
    if (!ready(owner, proposed, now_ms) ||
        !companion_u5_cota_admission_write_decision(&owner->storage, proposed, authorize_journal,
                                                    &authority, &owner->scratch_admission) ||
        !authority.invoked ||
        companion_u5_cota_admission_load(&owner->storage, &owner->scratch_admission) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !owner->scratch_admission.decision_present ||
        memcmp(owner->scratch_admission.body, proposed, U5_COTA_ADMIT_BODY_BYTES) != 0) {
        return false;
    }
    memcpy(durable_readback, owner->scratch_admission.body, U5_COTA_ADMIT_BODY_BYTES);
    return true;
}
