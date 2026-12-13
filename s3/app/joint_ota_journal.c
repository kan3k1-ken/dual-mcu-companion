#include "joint_ota_journal.h"

#include <string.h>

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        p[i] = (uint8_t)(value >> (8U * i));
    }
}

static uint32_t get32(const uint8_t *p) {
    uint32_t value = 0U;
    for (unsigned i = 0U; i < 4U; ++i) {
        value |= (uint32_t)p[i] << (8U * i);
    }
    return value;
}

static uint32_t crc32(const uint8_t *p, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320) : crc >> 1U;
        }
    }
    return ~crc;
}

static bool valid(const companion_joint_ota_record_t *r) {
    if (r == NULL || r->transaction_id == 0U || r->stage < COMPANION_JOINT_OTA_VERIFIED ||
        r->stage > COMPANION_JOINT_OTA_CONFIRM_RECOVERY ||
        r->s3_boots > COMPANION_JOINT_OTA_MAX_BOOTS ||
        r->u5_boots > COMPANION_JOINT_OTA_MAX_BOOTS) {
        return false;
    }
    uint8_t nonzero = 0U;
    for (size_t i = 0U; i < sizeof(r->manifest_sha256); ++i) {
        nonzero |= r->manifest_sha256[i];
    }
    return nonzero != 0U;
}

bool companion_joint_ota_journal_encode(const companion_joint_ota_record_t *r, uint32_t generation,
                                        uint8_t *bytes, size_t length) {
    if (!valid(r) || bytes == NULL || length != COMPANION_JOINT_OTA_JOURNAL_BYTES) {
        return false;
    }
    uint8_t encoded[COMPANION_JOINT_OTA_JOURNAL_BYTES] = {0};
    memcpy(encoded, "JOTA", 4U);
    encoded[4] = 1U;
    encoded[5] = COMPANION_JOINT_OTA_JOURNAL_BYTES;
    encoded[6] = (uint8_t)r->stage;
    encoded[7] = r->s3_boots;
    encoded[8] = r->u5_boots;
    put32(encoded + 12U, generation);
    put32(encoded + 16U, r->transaction_id);
    put32(encoded + 20U, r->sequence);
    memcpy(encoded + 24U, r->manifest_sha256, 32U);
    put32(encoded + 60U, crc32(encoded, 60U));
    memcpy(bytes, encoded, sizeof(encoded));
    return true;
}

bool companion_joint_ota_journal_decode(const uint8_t *bytes, size_t length,
                                        companion_joint_ota_record_t *record,
                                        uint32_t *generation) {
    if (bytes == NULL || record == NULL || generation == NULL ||
        length != COMPANION_JOINT_OTA_JOURNAL_BYTES || memcmp(bytes, "JOTA", 4U) != 0 ||
        bytes[4] != 1U || bytes[5] != COMPANION_JOINT_OTA_JOURNAL_BYTES ||
        get32(bytes + 60U) != crc32(bytes, 60U) || bytes[9] != 0U || bytes[10] != 0U ||
        bytes[11] != 0U || get32(bytes + 56U) != 0U) {
        return false;
    }
    companion_joint_ota_record_t decoded = {.transaction_id = get32(bytes + 16U),
                                            .sequence = get32(bytes + 20U),
                                            .stage = (companion_joint_ota_stage_t)bytes[6],
                                            .s3_boots = bytes[7],
                                            .u5_boots = bytes[8]};
    memcpy(decoded.manifest_sha256, bytes + 24U, sizeof(decoded.manifest_sha256));
    if (!valid(&decoded)) {
        return false;
    }
    *record = decoded;
    *generation = get32(bytes + 12U);
    return true;
}

static bool erased(const uint8_t *bytes) {
    for (size_t i = 0U; i < COMPANION_JOINT_OTA_JOURNAL_BYTES; ++i) {
        if (bytes[i] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

bool companion_joint_ota_journal_load(const companion_joint_ota_journal_backend_t *backend,
                                      companion_joint_ota_journal_snapshot_t *snapshot) {
    uint8_t bytes[2][COMPANION_JOINT_OTA_JOURNAL_BYTES];
    companion_joint_ota_record_t records[2];
    uint32_t generations[2];
    if (backend == NULL || backend->read == NULL || snapshot == NULL ||
        !backend->read(backend->context, 0U, bytes[0], sizeof(bytes[0])) ||
        !backend->read(backend->context, 1U, bytes[1], sizeof(bytes[1]))) {
        return false;
    }
    const bool a = companion_joint_ota_journal_decode(bytes[0], sizeof(bytes[0]), &records[0],
                                                      &generations[0]);
    const bool b = companion_joint_ota_journal_decode(bytes[1], sizeof(bytes[1]), &records[1],
                                                      &generations[1]);
    if (!a && !b) {
        if (!erased(bytes[0]) || !erased(bytes[1])) {
            return false;
        }
        *snapshot = (companion_joint_ota_journal_snapshot_t){.slot = UINT8_MAX};
        return true;
    }
    uint8_t slot = a ? 0U : 1U;
    if (a && b) {
        const uint32_t delta = generations[1] - generations[0];
        if (delta == UINT32_C(0x80000000) ||
            (delta == 0U && memcmp(bytes[0], bytes[1], sizeof(bytes[0])) != 0)) {
            return false;
        }
        if (delta != 0U && delta < UINT32_C(0x80000000)) {
            slot = 1U;
        }
    }
    *snapshot = (companion_joint_ota_journal_snapshot_t){
        .record = records[slot], .generation = generations[slot], .slot = slot, .present = true};
    return true;
}

bool companion_joint_ota_journal_init(companion_joint_ota_journal_t *journal,
                                      const companion_joint_ota_journal_backend_t *backend) {
    companion_joint_ota_journal_snapshot_t snapshot;
    if (journal == NULL || backend == NULL || backend->write == NULL || backend->sync == NULL ||
        !companion_joint_ota_journal_load(backend, &snapshot)) {
        return false;
    }
    *journal = (companion_joint_ota_journal_t){.backend = *backend, .initialized = true};
    return true;
}

bool companion_joint_ota_journal_save(void *context, const companion_joint_ota_record_t *record) {
    companion_joint_ota_journal_t *journal = context;
    companion_joint_ota_journal_snapshot_t current, after;
    uint8_t desired[COMPANION_JOINT_OTA_JOURNAL_BYTES], actual[COMPANION_JOINT_OTA_JOURNAL_BYTES];
    if (journal == NULL || !journal->initialized || journal->faulted || !valid(record)) {
        return false;
    }
    const companion_joint_ota_journal_backend_t *b = &journal->backend;
    if (!companion_joint_ota_journal_load(b, &current)) {
        journal->faulted = true;
        return false;
    }
    const uint8_t target = current.present ? (uint8_t)(1U - current.slot) : 0U;
    const uint32_t generation = current.present ? current.generation + 1U : 0U;
    if (!companion_joint_ota_journal_encode(record, generation, desired, sizeof(desired)) ||
        !b->write(b->context, target, desired, sizeof(desired)) || !b->sync(b->context, target) ||
        !b->read(b->context, target, actual, sizeof(actual)) ||
        memcmp(desired, actual, sizeof(actual)) != 0 ||
        !companion_joint_ota_journal_load(b, &after) || !after.present || after.slot != target ||
        after.generation != generation) {
        journal->faulted = true;
        return false;
    }
    return true;
}
