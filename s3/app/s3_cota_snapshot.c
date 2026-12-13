#include "s3_cota_snapshot.h"

#include <string.h>

static const uint8_t k_magic[4] = {'C', 'O', 'T', 'S'};

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    size_t i;
    for (i = 0U; i < length; ++i) {
        value |= bytes[i];
    }
    return value != 0U;
}

static bool bounded_string(const char *value) {
    size_t i;
    if (value == NULL) {
        return false;
    }
    for (i = 0U; i < COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES; ++i) {
        if (value[i] == '\0') {
            return i != 0U;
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
    size_t i;
    for (i = 0U; i < 8U; ++i) {
        wire[offset + i] = (uint8_t)(value >> (8U * i));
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
    size_t i;
    for (i = 0U; i < 8U; ++i) {
        value |= ((uint64_t)wire[offset + i]) << (8U * i);
    }
    return value;
}

bool companion_s3_cota_snapshot_validate(const companion_s3_cota_snapshot_t *snapshot) {
    const uint16_t required =
        COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    const uint16_t known = required | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                           COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT |
                           COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                           COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    bool active;
    if (snapshot == NULL || (snapshot->flags & ~known) != 0U ||
        (snapshot->flags & required) != required ||
        ((snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) != 0U) !=
            snapshot->candidate_running ||
        (((snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U) ==
         snapshot->candidate_running) ||
        snapshot->boot_slot > 1U || snapshot->security_counter < snapshot->rollback_floor ||
        snapshot->observed_timestamp_ms == 0U ||
        !nonzero(snapshot->image_sha256, sizeof(snapshot->image_sha256)) ||
        !nonzero(snapshot->trust_sha256, sizeof(snapshot->trust_sha256)) ||
        !bounded_string(snapshot->hardware) || !bounded_string(snapshot->version)) {
        return false;
    }
    const bool candidate = snapshot->candidate_running;
    const bool decision =
        (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U;
    if (decision !=
            nonzero(snapshot->durable_decision_sha256, sizeof(snapshot->durable_decision_sha256)) ||
        (candidate && (snapshot->trial_attempts == 0U || snapshot->trial_attempts > 3U))) {
        return false;
    }
    active = (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE) != 0U;
    if (candidate && !active) {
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

bool companion_s3_cota_snapshot_matches_candidate(
    const companion_s3_cota_snapshot_t *snapshot,
    const companion_s3_cota_candidate_expected_t *expected, uint64_t now_ms) {
    if (snapshot == NULL || expected == NULL || !companion_s3_cota_snapshot_validate(snapshot) ||
        !snapshot->candidate_running || expected->transaction == 0U ||
        expected->security_counter <= expected->rollback_floor ||
        !nonzero(expected->image_sha256, sizeof(expected->image_sha256)) ||
        !nonzero(expected->trust_sha256, sizeof(expected->trust_sha256)) ||
        !nonzero(expected->package_sha256, sizeof(expected->package_sha256)) ||
        !bounded_string(expected->hardware) || !bounded_string(expected->version) ||
        now_ms < snapshot->observed_timestamp_ms ||
        now_ms - snapshot->observed_timestamp_ms > COMPANION_S3_COTA_SNAPSHOT_FRESH_MS) {
        return false;
    }
    return snapshot->active_transaction == expected->transaction &&
           snapshot->security_counter == expected->security_counter &&
           snapshot->rollback_floor == expected->rollback_floor &&
           snapshot->trust_epoch == expected->trust_epoch &&
           memcmp(snapshot->image_sha256, expected->image_sha256, sizeof(expected->image_sha256)) ==
               0 &&
           memcmp(snapshot->trust_sha256, expected->trust_sha256, sizeof(expected->trust_sha256)) ==
               0 &&
           memcmp(snapshot->active_package_sha256, expected->package_sha256,
                  sizeof(expected->package_sha256)) == 0 &&
           strcmp(snapshot->hardware, expected->hardware) == 0 &&
           strcmp(snapshot->version, expected->version) == 0;
}

bool companion_s3_cota_snapshot_matches_source(const companion_s3_cota_snapshot_t *snapshot,
                                               const companion_s3_cota_source_expected_t *expected,
                                               uint64_t now_ms) {
    if (snapshot == NULL || expected == NULL || !companion_s3_cota_snapshot_validate(snapshot) ||
        snapshot->candidate_running || snapshot->trial_attempts != 0U ||
        (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U ||
        (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U ||
        expected->transaction == 0U || expected->security_counter < expected->rollback_floor ||
        !nonzero(expected->image_sha256, sizeof(expected->image_sha256)) ||
        !nonzero(expected->trust_sha256, sizeof(expected->trust_sha256)) ||
        !nonzero(expected->package_sha256, sizeof(expected->package_sha256)) ||
        !bounded_string(expected->hardware) || !bounded_string(expected->version) ||
        now_ms < snapshot->observed_timestamp_ms ||
        now_ms - snapshot->observed_timestamp_ms > COMPANION_S3_COTA_SNAPSHOT_FRESH_MS) {
        return false;
    }
    return snapshot->active_transaction == expected->transaction &&
           snapshot->security_counter == expected->security_counter &&
           snapshot->rollback_floor == expected->rollback_floor &&
           snapshot->trust_epoch == expected->trust_epoch &&
           memcmp(snapshot->image_sha256, expected->image_sha256, sizeof(expected->image_sha256)) ==
               0 &&
           memcmp(snapshot->trust_sha256, expected->trust_sha256, sizeof(expected->trust_sha256)) ==
               0 &&
           memcmp(snapshot->active_package_sha256, expected->package_sha256,
                  sizeof(expected->package_sha256)) == 0 &&
           strcmp(snapshot->hardware, expected->hardware) == 0 &&
           strcmp(snapshot->version, expected->version) == 0;
}

bool companion_s3_cota_snapshot_encode(const companion_s3_cota_snapshot_t *snapshot, uint8_t *wire,
                                       size_t capacity, size_t *length) {
    if (length == NULL || wire == NULL || capacity < COMPANION_S3_COTA_SNAPSHOT_BYTES ||
        !companion_s3_cota_snapshot_validate(snapshot)) {
        return false;
    }
    memset(wire, 0, COMPANION_S3_COTA_SNAPSHOT_BYTES);
    memcpy(wire, k_magic, sizeof(k_magic));
    put_u16(wire, 4U, COMPANION_S3_COTA_SNAPSHOT_VERSION);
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
    *length = COMPANION_S3_COTA_SNAPSHOT_BYTES;
    return true;
}

bool companion_s3_cota_snapshot_decode(const uint8_t *wire, size_t length,
                                       companion_s3_cota_snapshot_t *snapshot) {
    const uint16_t version = wire == NULL || length < 6U ? 0U : get_u16(wire, 4U);
    size_t i;
    if (wire == NULL || snapshot == NULL || length != COMPANION_S3_COTA_SNAPSHOT_BYTES ||
        memcmp(wire, k_magic, sizeof(k_magic)) != 0 ||
        (version != COMPANION_S3_COTA_SNAPSHOT_VERSION_LEGACY &&
         version != COMPANION_S3_COTA_SNAPSHOT_VERSION) ||
        wire[10U] != 0U || wire[11U] != 0U) {
        return false;
    }
    for (i = 228U; i < COMPANION_S3_COTA_SNAPSHOT_BYTES; ++i) {
        if (wire[i] != 0U) {
            return false;
        }
    }
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->flags = get_u16(wire, 6U);
    snapshot->boot_slot = wire[8U];
    snapshot->trial_attempts = wire[9U];
    snapshot->candidate_running =
        (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING) != 0U;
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
    if (version == COMPANION_S3_COTA_SNAPSHOT_VERSION_LEGACY &&
        (snapshot->flags &
         (COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
          COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
          COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT)) !=
            (COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
             COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
             COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT)) {
        return false;
    }
    return companion_s3_cota_snapshot_validate(snapshot);
}
