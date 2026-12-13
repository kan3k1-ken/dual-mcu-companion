#include "s3_cota_decision_journal.h"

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
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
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

bool companion_s3_cota_decision_body_validate(
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]) {
    enum { COTA_V1_MAX_PACKAGE_BYTES = 8192U + 832U * 1024U + 5U * 1024U * 1024U + 511U };
    static const size_t hash_offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    if (body == NULL || memcmp(body, "CJD1", 4U) != 0 || read32(body + 4U) == 0U ||
        read32(body + 8U) <= 8192U || read32(body + 8U) > COTA_V1_MAX_PACKAGE_BYTES) {
        return false;
    }
    for (size_t index = 0U; index < sizeof(hash_offsets) / sizeof(hash_offsets[0]); ++index) {
        if (!nonzero(body + hash_offsets[index], 32U)) {
            return false;
        }
    }
    for (size_t index = 0U; index < 2U; ++index) {
        const uint32_t source = read32(body + 240U + index * 4U);
        const uint32_t floor = read32(body + 248U + index * 4U);
        const uint32_t target = read32(body + 256U + index * 4U);
        if (source > floor || floor >= target) {
            return false;
        }
    }
    return true;
}

bool companion_s3_cota_decision_record_encode(
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint32_t generation,
    uint8_t record[COMPANION_S3_COTA_DECISION_RECORD_BYTES]) {
    if (record == NULL || generation == 0U || !companion_s3_cota_decision_body_validate(body)) {
        return false;
    }
    memset(record, 0, COMPANION_S3_COTA_DECISION_RECORD_BYTES);
    memcpy(record, "CDJ1", 4U);
    record[4] = 1U;
    record[6] = (uint8_t)COMPANION_S3_COTA_DECISION_BODY_BYTES;
    record[7] = (uint8_t)(COMPANION_S3_COTA_DECISION_BODY_BYTES >> 8U);
    write32(record + 8U, generation);
    memcpy(record + 16U, body, COMPANION_S3_COTA_DECISION_BODY_BYTES);
    write32(record + 280U, crc32(record, 280U));
    return true;
}

bool companion_s3_cota_decision_record_decode(
    const uint8_t record[COMPANION_S3_COTA_DECISION_RECORD_BYTES],
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES], uint32_t *generation) {
    if (record == NULL || body == NULL || generation == NULL || memcmp(record, "CDJ1", 4U) != 0 ||
        record[4] != 1U || record[5] != 0U ||
        (uint16_t)record[6] + ((uint16_t)record[7] << 8U) !=
            COMPANION_S3_COTA_DECISION_BODY_BYTES ||
        read32(record + 8U) == 0U || read32(record + 12U) != 0U ||
        read32(record + 280U) != crc32(record, 280U) || read32(record + 284U) != 0U ||
        !companion_s3_cota_decision_body_validate(record + 16U)) {
        return false;
    }
    memcpy(body, record + 16U, COMPANION_S3_COTA_DECISION_BODY_BYTES);
    *generation = read32(record + 8U);
    return true;
}

static bool erased(const uint8_t record[COMPANION_S3_COTA_DECISION_RECORD_BYTES]) {
    for (size_t index = 0U; index < COMPANION_S3_COTA_DECISION_RECORD_BYTES; ++index) {
        if (record[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

bool companion_s3_cota_decision_journal_load(const companion_s3_cota_decision_backend_t *backend,
                                             companion_s3_cota_decision_snapshot_t *snapshot) {
    uint8_t records[2][COMPANION_S3_COTA_DECISION_RECORD_BYTES];
    uint8_t bodies[2][COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint32_t generations[2] = {0U, 0U};
    if (backend == NULL || backend->read == NULL || snapshot == NULL ||
        !backend->read(backend->context, 0U, records[0], sizeof(records[0])) ||
        !backend->read(backend->context, 1U, records[1], sizeof(records[1]))) {
        return false;
    }
    const bool valid0 =
        companion_s3_cota_decision_record_decode(records[0], bodies[0], &generations[0]);
    const bool valid1 =
        companion_s3_cota_decision_record_decode(records[1], bodies[1], &generations[1]);
    if (!valid0 && !valid1) {
        if (!erased(records[0]) || !erased(records[1])) {
            return false;
        }
        *snapshot = (companion_s3_cota_decision_snapshot_t){.slot = UINT8_MAX};
        return true;
    }
    uint8_t selected = valid0 ? 0U : 1U;
    if (valid0 && valid1) {
        const uint32_t delta = generations[1] - generations[0];
        if (delta == UINT32_C(0x80000000) ||
            (delta == 0U && memcmp(bodies[0], bodies[1], sizeof(bodies[0])) != 0)) {
            return false;
        }
        if (delta != 0U && delta < UINT32_C(0x80000000)) {
            selected = 1U;
        }
    }
    *snapshot = (companion_s3_cota_decision_snapshot_t){
        .generation = generations[selected], .slot = selected, .present = true};
    memcpy(snapshot->body, bodies[selected], sizeof(snapshot->body));
    return true;
}

bool companion_s3_cota_decision_journal_init(companion_s3_cota_decision_journal_t *journal,
                                             const companion_s3_cota_decision_backend_t *backend) {
    companion_s3_cota_decision_snapshot_t snapshot;
    if (journal == NULL || backend == NULL || backend->read == NULL || backend->write == NULL ||
        backend->sync == NULL || !companion_s3_cota_decision_journal_load(backend, &snapshot)) {
        return false;
    }
    *journal = (companion_s3_cota_decision_journal_t){.backend = *backend, .initialized = true};
    return true;
}

bool companion_s3_cota_decision_journal_save(
    companion_s3_cota_decision_journal_t *journal,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES]) {
    companion_s3_cota_decision_snapshot_t current, after;
    uint8_t expected[COMPANION_S3_COTA_DECISION_RECORD_BYTES];
    uint8_t actual[COMPANION_S3_COTA_DECISION_RECORD_BYTES];
    if (journal == NULL || !journal->initialized || journal->faulted ||
        !companion_s3_cota_decision_body_validate(body)) {
        return false;
    }
    const companion_s3_cota_decision_backend_t *backend = &journal->backend;
    if (!companion_s3_cota_decision_journal_load(backend, &current)) {
        journal->faulted = true;
        return false;
    }
    if (backend->authorize == NULL || !backend->authorize(backend->context, body, &current)) {
        return false;
    }
    if (current.present && memcmp(current.body, body, sizeof(current.body)) == 0) {
        return true;
    }
    if (current.present && read32(body + 4U) <= read32(current.body + 4U)) {
        return false;
    }
    if (current.present && current.generation == UINT32_MAX) {
        return false;
    }
    const uint8_t slot = current.present ? (uint8_t)(current.slot ^ 1U) : 0U;
    const uint32_t generation = current.present ? current.generation + 1U : 1U;
    if (!companion_s3_cota_decision_record_encode(body, generation, expected) ||
        !backend->write(backend->context, slot, expected, sizeof(expected)) ||
        !backend->sync(backend->context, slot) ||
        !backend->read(backend->context, slot, actual, sizeof(actual)) ||
        memcmp(actual, expected, sizeof(actual)) != 0 ||
        !companion_s3_cota_decision_journal_load(backend, &after) || !after.present ||
        after.slot != slot || after.generation != generation ||
        memcmp(after.body, body, sizeof(after.body)) != 0) {
        journal->faulted = true;
        return false;
    }
    return true;
}
