#include "s3_cota_candidate_boot_journal.h"

#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8U | (uint32_t)bytes[2] << 16U |
           (uint32_t)bytes[3] << 24U;
}

static void write32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (index * 8U));
    }
}

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320) : crc >> 1U;
        }
    }
    return ~crc;
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool identity_valid(const companion_s3_cota_candidate_boot_identity_t *identity) {
    return identity != NULL && identity->transaction_id != 0U &&
           nonzero(identity->package_sha256, sizeof(identity->package_sha256)) &&
           nonzero(identity->image_sha256, sizeof(identity->image_sha256));
}

static bool identity_equal(const companion_s3_cota_candidate_boot_identity_t *a,
                           const companion_s3_cota_candidate_boot_identity_t *b) {
    return a->transaction_id == b->transaction_id &&
           memcmp(a->package_sha256, b->package_sha256, sizeof(a->package_sha256)) == 0 &&
           memcmp(a->image_sha256, b->image_sha256, sizeof(a->image_sha256)) == 0;
}

bool companion_s3_cota_candidate_boot_record_encode(
    const companion_s3_cota_candidate_boot_record_t *record, uint32_t generation,
    uint8_t bytes[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES]) {
    if (record == NULL || bytes == NULL || generation == 0U || !identity_valid(&record->identity) ||
        record->attempts == 0U ||
        record->attempts > COMPANION_S3_COTA_CANDIDATE_BOOT_MAX_ATTEMPTS) {
        return false;
    }
    memset(bytes, 0, COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES);
    memcpy(bytes, "SCB1", 4U);
    bytes[4] = 1U;
    bytes[5] = record->attempts;
    write32(bytes + 8U, generation);
    write32(bytes + 12U, record->identity.transaction_id);
    memcpy(bytes + 16U, record->identity.package_sha256, 32U);
    memcpy(bytes + 48U, record->identity.image_sha256, 32U);
    write32(bytes + 80U, crc32(bytes, 80U));
    return true;
}

bool companion_s3_cota_candidate_boot_record_decode(
    const uint8_t bytes[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES],
    companion_s3_cota_candidate_boot_record_t *record, uint32_t *generation) {
    companion_s3_cota_candidate_boot_record_t decoded = {0};
    if (bytes == NULL || record == NULL || generation == NULL || memcmp(bytes, "SCB1", 4U) != 0 ||
        bytes[4] != 1U || bytes[6] != 0U || bytes[7] != 0U || bytes[5] == 0U ||
        bytes[5] > COMPANION_S3_COTA_CANDIDATE_BOOT_MAX_ATTEMPTS || read32(bytes + 8U) == 0U ||
        read32(bytes + 80U) != crc32(bytes, 80U)) {
        return false;
    }
    decoded.attempts = bytes[5];
    decoded.identity.transaction_id = read32(bytes + 12U);
    memcpy(decoded.identity.package_sha256, bytes + 16U, 32U);
    memcpy(decoded.identity.image_sha256, bytes + 48U, 32U);
    if (!identity_valid(&decoded.identity)) {
        return false;
    }
    *record = decoded;
    *generation = read32(bytes + 8U);
    return true;
}

static bool erased(const uint8_t *bytes) {
    for (size_t index = 0U; index < COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES; ++index) {
        if (bytes[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

static bool valid_transition(const companion_s3_cota_candidate_boot_record_t *older,
                             const companion_s3_cota_candidate_boot_record_t *newer) {
    if (identity_equal(&older->identity, &newer->identity)) {
        return older->attempts < COMPANION_S3_COTA_CANDIDATE_BOOT_MAX_ATTEMPTS &&
               newer->attempts == older->attempts + 1U;
    }
    return newer->identity.transaction_id > older->identity.transaction_id && newer->attempts == 1U;
}

bool companion_s3_cota_candidate_boot_journal_load(
    const companion_s3_cota_candidate_boot_backend_t *backend,
    companion_s3_cota_candidate_boot_snapshot_t *snapshot) {
    uint8_t bytes[2][COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES];
    companion_s3_cota_candidate_boot_record_t records[2];
    uint32_t generations[2] = {0U, 0U};
    bool valid[2];
    uint8_t selected;
    if (backend == NULL || backend->read == NULL || snapshot == NULL ||
        !backend->read(backend->context, 0U, bytes[0], sizeof(bytes[0])) ||
        !backend->read(backend->context, 1U, bytes[1], sizeof(bytes[1]))) {
        return false;
    }
    valid[0] =
        companion_s3_cota_candidate_boot_record_decode(bytes[0], &records[0], &generations[0]);
    valid[1] =
        companion_s3_cota_candidate_boot_record_decode(bytes[1], &records[1], &generations[1]);
    if ((!valid[0] && !erased(bytes[0])) || (!valid[1] && !erased(bytes[1]))) {
        return false;
    }
    if (!valid[0] && !valid[1]) {
        *snapshot = (companion_s3_cota_candidate_boot_snapshot_t){.slot = UINT8_MAX};
        return true;
    }
    selected = valid[1] && (!valid[0] || generations[1] > generations[0]) ? 1U : 0U;
    if (valid[0] && valid[1]) {
        const uint8_t older = (uint8_t)(selected ^ 1U);
        if (generations[older] == UINT32_MAX || generations[selected] != generations[older] + 1U ||
            !valid_transition(&records[older], &records[selected])) {
            return false;
        }
    } else if (selected != 0U || generations[selected] != 1U || records[selected].attempts != 1U) {
        return false;
    }
    *snapshot = (companion_s3_cota_candidate_boot_snapshot_t){
        .record = records[selected],
        .generation = generations[selected],
        .slot = selected,
        .present = true,
    };
    return true;
}

bool companion_s3_cota_candidate_boot_journal_init(
    companion_s3_cota_candidate_boot_journal_t *journal,
    const companion_s3_cota_candidate_boot_backend_t *backend) {
    companion_s3_cota_candidate_boot_snapshot_t snapshot;
    if (journal == NULL || backend == NULL || backend->write == NULL || backend->sync == NULL ||
        !companion_s3_cota_candidate_boot_journal_load(backend, &snapshot)) {
        return false;
    }
    *journal = (companion_s3_cota_candidate_boot_journal_t){
        .backend = *backend,
        .initialized = true,
    };
    return true;
}

bool companion_s3_cota_candidate_boot_journal_record(
    companion_s3_cota_candidate_boot_journal_t *journal,
    const companion_s3_cota_candidate_boot_identity_t *identity, uint8_t *attempts) {
    companion_s3_cota_candidate_boot_snapshot_t current, after;
    companion_s3_cota_candidate_boot_record_t next = {0};
    uint8_t desired[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES];
    uint8_t actual[COMPANION_S3_COTA_CANDIDATE_BOOT_RECORD_BYTES];
    uint32_t generation;
    uint8_t slot;
    const companion_s3_cota_candidate_boot_backend_t *backend;
    if (journal == NULL || !journal->initialized || journal->faulted || !identity_valid(identity) ||
        attempts == NULL) {
        return false;
    }
    backend = &journal->backend;
    if (!companion_s3_cota_candidate_boot_journal_load(backend, &current)) {
        journal->faulted = true;
        return false;
    }
    if (current.present &&
        ((!identity_equal(&current.record.identity, identity) &&
          identity->transaction_id <= current.record.identity.transaction_id) ||
         (identity_equal(&current.record.identity, identity) &&
          current.record.attempts == COMPANION_S3_COTA_CANDIDATE_BOOT_MAX_ATTEMPTS) ||
         current.generation == UINT32_MAX)) {
        journal->faulted = true;
        return false;
    }
    next.identity = *identity;
    next.attempts = current.present && identity_equal(&current.record.identity, identity)
                        ? (uint8_t)(current.record.attempts + 1U)
                        : 1U;
    generation = current.present ? current.generation + 1U : 1U;
    slot = current.present ? (uint8_t)(current.slot ^ 1U) : 0U;
    if (!companion_s3_cota_candidate_boot_record_encode(&next, generation, desired) ||
        !backend->write(backend->context, slot, desired, sizeof(desired)) ||
        !backend->sync(backend->context, slot) ||
        !backend->read(backend->context, slot, actual, sizeof(actual)) ||
        memcmp(actual, desired, sizeof(actual)) != 0 ||
        !companion_s3_cota_candidate_boot_journal_load(backend, &after) || !after.present ||
        after.slot != slot || after.generation != generation ||
        !identity_equal(&after.record.identity, identity) ||
        after.record.attempts != next.attempts) {
        journal->faulted = true;
        return false;
    }
    *attempts = next.attempts;
    return true;
}
