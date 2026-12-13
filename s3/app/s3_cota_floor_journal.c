#include "s3_cota_floor_journal.h"

#include <limits.h>
#include <string.h>

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8U | (uint32_t)bytes[2] << 16U |
           (uint32_t)bytes[3] << 24U;
}

static void write32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t combined = 0U;
    for (size_t index = 0U; index < length; ++index) {
        combined |= bytes[index];
    }
    return combined != 0U;
}

static bool valid(const companion_s3_cota_floor_record_t *record) {
    const bool has_decision = nonzero(record->decision_sha256, sizeof(record->decision_sha256));
    return record->generation != 0U && record->floor != 0U && record->floor <= INT32_MAX &&
           (record->generation == 1U
                ? record->previous_floor == 0U && record->transaction_id == 0U && !has_decision
                : record->previous_floor != 0U && record->previous_floor < record->floor &&
                      record->transaction_id != 0U && has_decision);
}

bool companion_s3_cota_floor_record_encode(const companion_s3_cota_floor_record_t *record,
                                           uint8_t bytes[COMPANION_S3_COTA_FLOOR_RECORD_BYTES]) {
    if (record == NULL || bytes == NULL || !valid(record)) {
        return false;
    }
    memset(bytes, 0, COMPANION_S3_COTA_FLOOR_RECORD_BYTES);
    memcpy(bytes, "SCF1", 4U);
    bytes[4] = 1U;
    write32(bytes + 8U, record->generation);
    write32(bytes + 12U, record->floor);
    write32(bytes + 16U, record->previous_floor);
    write32(bytes + 20U, record->transaction_id);
    memcpy(bytes + 24U, record->decision_sha256, sizeof(record->decision_sha256));
    write32(bytes + 56U, crc32(bytes, 56U));
    return true;
}

bool companion_s3_cota_floor_record_decode(
    const uint8_t bytes[COMPANION_S3_COTA_FLOOR_RECORD_BYTES],
    companion_s3_cota_floor_record_t *record) {
    companion_s3_cota_floor_record_t decoded = {0};
    if (bytes == NULL || record == NULL || memcmp(bytes, "SCF1", 4U) != 0 || bytes[4] != 1U ||
        bytes[5] != 0U || bytes[6] != 0U || bytes[7] != 0U ||
        read32(bytes + 56U) != crc32(bytes, 56U)) {
        return false;
    }
    decoded.generation = read32(bytes + 8U);
    decoded.floor = read32(bytes + 12U);
    decoded.previous_floor = read32(bytes + 16U);
    decoded.transaction_id = read32(bytes + 20U);
    memcpy(decoded.decision_sha256, bytes + 24U, sizeof(decoded.decision_sha256));
    if (!valid(&decoded)) {
        return false;
    }
    *record = decoded;
    return true;
}

bool companion_s3_cota_floor_journal_load(const companion_s3_cota_floor_backend_t *backend,
                                          companion_s3_cota_floor_snapshot_t *snapshot) {
    uint8_t bytes[2][COMPANION_S3_COTA_FLOOR_RECORD_BYTES];
    companion_s3_cota_floor_record_t records[2];
    uint8_t selected;
    if (backend == NULL || backend->read == NULL || snapshot == NULL ||
        !backend->read(backend->context, 0U, bytes[0], sizeof(bytes[0])) ||
        !backend->read(backend->context, 1U, bytes[1], sizeof(bytes[1])) ||
        !companion_s3_cota_floor_record_decode(bytes[0], &records[0]) ||
        !companion_s3_cota_floor_record_decode(bytes[1], &records[1])) {
        return false;
    }
    if (records[0].generation == records[1].generation) {
        if (records[0].generation != 1U || memcmp(bytes[0], bytes[1], sizeof(bytes[0])) != 0) {
            return false;
        }
        selected = 0U;
    } else {
        selected = records[1].generation > records[0].generation ? 1U : 0U;
        const companion_s3_cota_floor_record_t *newer = &records[selected];
        const companion_s3_cota_floor_record_t *older = &records[selected ^ 1U];
        if (older->generation == UINT32_MAX || newer->generation != older->generation + 1U ||
            newer->floor <= older->floor || newer->previous_floor != older->floor ||
            newer->transaction_id <= older->transaction_id) {
            return false;
        }
    }
    *snapshot = (companion_s3_cota_floor_snapshot_t){.record = records[selected], .slot = selected};
    return true;
}

bool companion_s3_cota_floor_journal_init(companion_s3_cota_floor_journal_t *journal,
                                          const companion_s3_cota_floor_backend_t *backend) {
    companion_s3_cota_floor_snapshot_t snapshot;
    if (journal == NULL || backend == NULL || backend->write == NULL || backend->sync == NULL ||
        !companion_s3_cota_floor_journal_load(backend, &snapshot)) {
        return false;
    }
    *journal = (companion_s3_cota_floor_journal_t){.backend = *backend, .initialized = true};
    return true;
}

bool companion_s3_cota_floor_journal_snapshot(companion_s3_cota_floor_journal_t *journal,
                                              companion_s3_cota_floor_snapshot_t *snapshot) {
    if (journal == NULL || !journal->initialized || journal->faulted || snapshot == NULL) {
        return false;
    }
    if (!companion_s3_cota_floor_journal_load(&journal->backend, snapshot)) {
        journal->faulted = true;
        return false;
    }
    return true;
}

bool companion_s3_cota_floor_journal_advance(companion_s3_cota_floor_journal_t *journal,
                                             uint32_t expected_floor, uint32_t next_floor,
                                             uint32_t transaction_id,
                                             const uint8_t decision_sha256[32],
                                             companion_s3_cota_floor_authorize_fn authorize,
                                             void *authorize_context,
                                             companion_s3_cota_floor_snapshot_t *snapshot) {
    companion_s3_cota_floor_snapshot_t current, verified;
    companion_s3_cota_floor_record_t next;
    uint8_t desired[COMPANION_S3_COTA_FLOOR_RECORD_BYTES];
    uint8_t actual[COMPANION_S3_COTA_FLOOR_RECORD_BYTES];
    uint8_t slot;
    if (journal == NULL || !journal->initialized || journal->faulted || decision_sha256 == NULL ||
        authorize == NULL || snapshot == NULL || expected_floor == 0U ||
        next_floor <= expected_floor || next_floor > INT32_MAX || transaction_id == 0U ||
        !nonzero(decision_sha256, 32U) ||
        !companion_s3_cota_floor_journal_snapshot(journal, &current)) {
        return false;
    }
    if (current.record.floor == next_floor && current.record.previous_floor == expected_floor &&
        current.record.transaction_id == transaction_id &&
        memcmp(current.record.decision_sha256, decision_sha256, 32U) == 0) {
        if (!authorize(authorize_context, &current.record, &current.record)) {
            return false;
        }
        *snapshot = current;
        return true;
    }
    if (current.record.floor != expected_floor || current.record.generation == UINT32_MAX ||
        transaction_id <= current.record.transaction_id) {
        return false;
    }
    next = (companion_s3_cota_floor_record_t){.generation = current.record.generation + 1U,
                                              .floor = next_floor,
                                              .previous_floor = expected_floor,
                                              .transaction_id = transaction_id};
    memcpy(next.decision_sha256, decision_sha256, 32U);
    if (!companion_s3_cota_floor_record_encode(&next, desired) ||
        !authorize(authorize_context, &current.record, &next)) {
        return false;
    }
    slot = (uint8_t)(current.slot ^ 1U);
    if (!journal->backend.write(journal->backend.context, slot, desired, sizeof(desired)) ||
        !authorize(authorize_context, &current.record, &next) ||
        !journal->backend.sync(journal->backend.context, slot) ||
        !journal->backend.read(journal->backend.context, slot, actual, sizeof(actual)) ||
        memcmp(actual, desired, sizeof(actual)) != 0 ||
        !companion_s3_cota_floor_journal_load(&journal->backend, &verified) ||
        verified.slot != slot || verified.record.generation != next.generation ||
        verified.record.floor != next.floor ||
        verified.record.previous_floor != next.previous_floor ||
        verified.record.transaction_id != next.transaction_id ||
        memcmp(verified.record.decision_sha256, next.decision_sha256, 32U) != 0) {
        journal->faulted = true;
        return false;
    }
    *snapshot = verified;
    return true;
}
