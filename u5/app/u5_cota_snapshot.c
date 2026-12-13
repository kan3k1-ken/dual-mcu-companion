#include "u5_cota_snapshot.h"

#include <string.h>

static const uint8_t k_magic[4] = {'C', 'O', 'T', 'S'};

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    size_t index;
    if (bytes == NULL) {
        return false;
    }
    for (index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool bounded_string(const char *value) {
    size_t index;
    if (value == NULL) {
        return false;
    }
    for (index = 0U; index < COMPANION_U5_COTA_SNAPSHOT_STRING_BYTES; ++index) {
        if (value[index] == '\0') {
            return index != 0U;
        }
    }
    return false;
}

static void put_u16(uint8_t *wire, size_t offset, uint16_t value) {
    wire[offset] = (uint8_t)value;
    wire[offset + 1U] = (uint8_t)(value >> 8U);
}

static void put_u32(uint8_t *wire, size_t offset, uint32_t value) {
    wire[offset] = (uint8_t)value;
    wire[offset + 1U] = (uint8_t)(value >> 8U);
    wire[offset + 2U] = (uint8_t)(value >> 16U);
    wire[offset + 3U] = (uint8_t)(value >> 24U);
}

static void put_u64(uint8_t *wire, size_t offset, uint64_t value) {
    size_t index;
    for (index = 0U; index < 8U; ++index) {
        wire[offset + index] = (uint8_t)(value >> (8U * index));
    }
}

static uint16_t get_u16(const uint8_t *wire, size_t offset) {
    return (uint16_t)wire[offset] | ((uint16_t)wire[offset + 1U] << 8U);
}

static uint32_t get_u32(const uint8_t *wire, size_t offset) {
    return (uint32_t)wire[offset] | ((uint32_t)wire[offset + 1U] << 8U) |
           ((uint32_t)wire[offset + 2U] << 16U) | ((uint32_t)wire[offset + 3U] << 24U);
}

static uint64_t get_u64(const uint8_t *wire, size_t offset) {
    uint64_t value = 0U;
    size_t index;
    for (index = 0U; index < 8U; ++index) {
        value |= ((uint64_t)wire[offset + index]) << (8U * index);
    }
    return value;
}

bool companion_u5_cota_snapshot_validate(const companion_u5_cota_snapshot_t *snapshot) {
    const uint16_t required =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    const uint16_t known = required | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                           COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT |
                           COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                           COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    bool active;
    if (snapshot == NULL || (snapshot->flags & ~known) != 0U ||
        (snapshot->flags & required) != required || snapshot->boot_slot > 1U ||
        ((snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) != 0U) !=
            snapshot->candidate_running ||
        (((snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U) ==
         snapshot->candidate_running) ||
        snapshot->security_counter < snapshot->rollback_floor ||
        snapshot->observed_timestamp_ms == 0U ||
        !nonzero(snapshot->image_sha256, sizeof(snapshot->image_sha256)) ||
        !nonzero(snapshot->trust_sha256, sizeof(snapshot->trust_sha256)) ||
        !bounded_string(snapshot->hardware) || !bounded_string(snapshot->version)) {
        return false;
    }
    const bool candidate = snapshot->candidate_running;
    const bool decision =
        (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U;
    if (decision !=
            nonzero(snapshot->durable_decision_sha256, sizeof(snapshot->durable_decision_sha256)) ||
        (candidate && (snapshot->trial_attempts == 0U || snapshot->trial_attempts > 3U))) {
        return false;
    }
    active = (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE) != 0U;
    if (snapshot->candidate_running && !active) {
        return false;
    }
    if (active != (snapshot->active_transaction != 0U)) {
        return false;
    }
    if (active) {
        return nonzero(snapshot->active_package_sha256, sizeof(snapshot->active_package_sha256));
    }
    return !nonzero(snapshot->active_package_sha256, sizeof(snapshot->active_package_sha256));
}

bool companion_u5_cota_snapshot_encode(const companion_u5_cota_snapshot_t *snapshot, uint8_t *wire,
                                       size_t capacity, size_t *length) {
    if (wire == NULL || length == NULL || capacity < COMPANION_U5_COTA_SNAPSHOT_BYTES ||
        !companion_u5_cota_snapshot_validate(snapshot)) {
        return false;
    }
    memset(wire, 0, COMPANION_U5_COTA_SNAPSHOT_BYTES);
    memcpy(wire, k_magic, sizeof(k_magic));
    put_u16(wire, 4U, COMPANION_U5_COTA_SNAPSHOT_VERSION);
    put_u16(wire, 6U, snapshot->flags);
    wire[8U] = snapshot->boot_slot;
    wire[9U] = snapshot->trial_attempts;
    put_u32(wire, 12U, snapshot->security_counter);
    put_u32(wire, 16U, snapshot->rollback_floor);
    put_u32(wire, 20U, snapshot->trust_epoch);
    put_u32(wire, 24U, snapshot->active_transaction);
    put_u64(wire, 28U, snapshot->observed_timestamp_ms);
    memcpy(wire + 36U, snapshot->image_sha256, 32U);
    memcpy(wire + 68U, snapshot->trust_sha256, 32U);
    memcpy(wire + 100U, snapshot->active_package_sha256, 32U);
    memcpy(wire + 132U, snapshot->durable_decision_sha256, 32U);
    memcpy(wire + 164U, snapshot->hardware, 32U);
    memcpy(wire + 196U, snapshot->version, 32U);
    *length = COMPANION_U5_COTA_SNAPSHOT_BYTES;
    return true;
}

bool companion_u5_cota_snapshot_decode(const uint8_t *wire, size_t length,
                                       companion_u5_cota_snapshot_t *snapshot) {
    const uint16_t version = wire == NULL || length < 6U ? 0U : get_u16(wire, 4U);
    size_t index;
    if (wire == NULL || snapshot == NULL || length != COMPANION_U5_COTA_SNAPSHOT_BYTES ||
        memcmp(wire, k_magic, sizeof(k_magic)) != 0 ||
        (version != COMPANION_U5_COTA_SNAPSHOT_VERSION_LEGACY &&
         version != COMPANION_U5_COTA_SNAPSHOT_VERSION) ||
        wire[10U] != 0U || wire[11U] != 0U) {
        return false;
    }
    for (index = 228U; index < COMPANION_U5_COTA_SNAPSHOT_BYTES; ++index) {
        if (wire[index] != 0U) {
            return false;
        }
    }
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->flags = get_u16(wire, 6U);
    snapshot->boot_slot = wire[8U];
    snapshot->trial_attempts = wire[9U];
    snapshot->candidate_running =
        (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) != 0U;
    snapshot->security_counter = get_u32(wire, 12U);
    snapshot->rollback_floor = get_u32(wire, 16U);
    snapshot->trust_epoch = get_u32(wire, 20U);
    snapshot->active_transaction = get_u32(wire, 24U);
    snapshot->observed_timestamp_ms = get_u64(wire, 28U);
    memcpy(snapshot->image_sha256, wire + 36U, 32U);
    memcpy(snapshot->trust_sha256, wire + 68U, 32U);
    memcpy(snapshot->active_package_sha256, wire + 100U, 32U);
    memcpy(snapshot->durable_decision_sha256, wire + 132U, 32U);
    memcpy(snapshot->hardware, wire + 164U, 32U);
    memcpy(snapshot->version, wire + 196U, 32U);
    if (version == COMPANION_U5_COTA_SNAPSHOT_VERSION_LEGACY &&
        (snapshot->flags &
         (COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
          COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
          COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT)) !=
            (COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
             COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
             COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT)) {
        return false;
    }
    return companion_u5_cota_snapshot_validate(snapshot);
}

bool companion_u5_cota_snapshot_publish_peer_facts(
    companion_u5_cota_peer_facts_owner_t *owner,
    const uint8_t session[COMPANION_U5_COTA_PEER_FACTS_SESSION_BYTES], uint32_t transaction,
    const uint8_t manifest_sha256[COMPANION_U5_COTA_HASH_BYTES], const uint8_t *wire, size_t length,
    uint32_t observed_at_ms) {
    companion_u5_cota_snapshot_t snapshot;
    companion_u5_cota_image_facts_t image;
    if (owner == NULL || session == NULL || transaction == 0U || manifest_sha256 == NULL ||
        observed_at_ms == 0U || !companion_u5_cota_snapshot_decode(wire, length, &snapshot)) {
        return false;
    }
    memset(&image, 0, sizeof(image));
    image.security_counter = snapshot.security_counter;
    image.rollback_floor = snapshot.rollback_floor;
    image.confirmed = (snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U;
    image.candidate_running =
        (snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) != 0U;
    image.valid = (snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID) != 0U;
    memcpy(image.image_hash, snapshot.image_sha256, sizeof(image.image_hash));
    memcpy(image.hardware, snapshot.hardware, sizeof(snapshot.hardware));
    memcpy(image.version, snapshot.version, sizeof(snapshot.version));
    return companion_u5_cota_peer_facts_publish(owner, session, transaction, manifest_sha256,
                                                &image, observed_at_ms, true, true);
}
