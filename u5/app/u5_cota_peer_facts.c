#include "u5_cota_peer_facts.h"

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

static bool valid_image(const companion_u5_cota_image_facts_t *image) {
    return image != NULL && image->valid && (image->confirmed || image->candidate_running) &&
           image->confirmed != image->candidate_running && image->hardware[0] != '\0' &&
           image->version[0] != '\0' && nonzero(image->image_hash, sizeof(image->image_hash));
}

static bool same_image(const companion_u5_cota_image_facts_t *left,
                       const companion_u5_cota_image_facts_t *right) {
    return left != NULL && right != NULL && left->security_counter == right->security_counter &&
           left->rollback_floor == right->rollback_floor && left->confirmed == right->confirmed &&
           left->candidate_running == right->candidate_running && left->valid == right->valid &&
           memcmp(left->hardware, right->hardware, sizeof(left->hardware)) == 0 &&
           memcmp(left->version, right->version, sizeof(left->version)) == 0 &&
           memcmp(left->image_hash, right->image_hash, sizeof(left->image_hash)) == 0;
}

static bool same_record(const companion_u5_cota_peer_facts_record_t *left,
                        const companion_u5_cota_peer_facts_record_t *right) {
    return left != NULL && right != NULL && left->transaction == right->transaction &&
           left->observed_at_ms == right->observed_at_ms &&
           left->authenticated == right->authenticated && left->durable == right->durable &&
           memcmp(left->session, right->session, sizeof(left->session)) == 0 &&
           memcmp(left->manifest_sha256, right->manifest_sha256, sizeof(left->manifest_sha256)) ==
               0 &&
           same_image(&left->image, &right->image);
}

static bool session_valid(const uint8_t *session) {
    return nonzero(session, COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES);
}

static bool record_fresh(const companion_u5_cota_peer_facts_owner_t *owner) {
    uint32_t age;
    if (owner == NULL || !owner->clock_valid) {
        return false;
    }
    age = owner->now_ms - owner->record.observed_at_ms;
    /* A negative signed delta is a future observation. Values beyond half the
     * uint32 range represent a backwards/discontinuous monotonic clock. */
    return (int32_t)age >= 0 && age <= COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS;
}

bool companion_u5_cota_peer_facts_init(companion_u5_cota_peer_facts_owner_t *owner) {
    if (owner == NULL || owner->initialized) {
        return false;
    }
    memset(owner, 0, sizeof(*owner));
    owner->initialized = true;
    return true;
}

void companion_u5_cota_peer_facts_invalidate(companion_u5_cota_peer_facts_owner_t *owner) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    memset(&owner->record, 0, sizeof(owner->record));
    owner->present = false;
}

bool companion_u5_cota_peer_facts_set_active_session(
    companion_u5_cota_peer_facts_owner_t *owner,
    const uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES]) {
    if (owner == NULL || !owner->initialized || !session_valid(session)) {
        return false;
    }
    if (!owner->active_session_valid ||
        memcmp(owner->active_session, session, sizeof(owner->active_session)) != 0) {
        companion_u5_cota_peer_facts_invalidate(owner);
        memcpy(owner->active_session, session, sizeof(owner->active_session));
        owner->active_session_valid = true;
    }
    return true;
}

void companion_u5_cota_peer_facts_clear_active_session(
    companion_u5_cota_peer_facts_owner_t *owner) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    companion_u5_cota_peer_facts_invalidate(owner);
    memset(owner->active_session, 0, sizeof(owner->active_session));
    owner->active_session_valid = false;
}

void companion_u5_cota_peer_facts_set_now(companion_u5_cota_peer_facts_owner_t *owner,
                                          uint32_t now_ms) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    owner->now_ms = now_ms;
    owner->clock_valid = true;
}

bool companion_u5_cota_peer_facts_publish(
    companion_u5_cota_peer_facts_owner_t *owner,
    const uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES], uint32_t transaction,
    const uint8_t manifest_sha256[COMPANION_U5_COTA_HASH_BYTES],
    const companion_u5_cota_image_facts_t *image, uint32_t observed_at_ms, bool authenticated,
    bool durable) {
    companion_u5_cota_peer_facts_record_t candidate;
    if (owner == NULL || !owner->initialized || !owner->active_session_valid || session == NULL ||
        transaction == 0U || !session_valid(session) ||
        memcmp(session, owner->active_session, sizeof(owner->active_session)) != 0 ||
        manifest_sha256 == NULL || !nonzero(manifest_sha256, COMPANION_U5_COTA_HASH_BYTES) ||
        image == NULL || !valid_image(image) || observed_at_ms == 0U || !authenticated ||
        !durable) {
        return false;
    }
    memset(&candidate, 0, sizeof(candidate));
    memcpy(candidate.session, session, sizeof(candidate.session));
    memcpy(candidate.manifest_sha256, manifest_sha256, sizeof(candidate.manifest_sha256));
    candidate.transaction = transaction;
    candidate.observed_at_ms = observed_at_ms;
    candidate.image = *image;
    candidate.authenticated = authenticated;
    candidate.durable = durable;
    if (owner->present && !same_record(&owner->record, &candidate)) {
        return false;
    }
    owner->record = candidate;
    owner->present = true;
    return true;
}

/* cppcheck-suppress constParameterPointer -- admission callback ABI requires void *. */
bool companion_u5_cota_peer_facts_read_bound(void *context,
                                             const u5_cota_admit_selection_t *selection,
                                             const companion_u5_cota_manifest_t *manifest,
                                             companion_u5_cota_image_facts_t *image) {
    const companion_u5_cota_peer_facts_owner_t *owner = context;
    if (owner == NULL || !owner->initialized || !owner->present || !owner->active_session_valid ||
        !owner->clock_valid || selection == NULL || manifest == NULL || image == NULL ||
        !owner->record.authenticated || !owner->record.durable || selection->transaction == 0U ||
        memcmp(owner->record.session, owner->active_session, sizeof(owner->active_session)) != 0 ||
        !record_fresh(owner) || selection->transaction != owner->record.transaction ||
        memcmp(manifest->manifest_sha256, owner->record.manifest_sha256,
               sizeof(owner->record.manifest_sha256)) != 0 ||
        !valid_image(&owner->record.image)) {
        return false;
    }
    *image = owner->record.image;
    return true;
}
