#include "u5_ota_rollback_counter.h"

#include <string.h>

#define COMPANION_U5_OTA_ROLLBACK_MAGIC UINT32_C(0x52424b31)

static uint32_t crc32(const uint8_t *bytes, size_t size) {
    uint32_t crc = UINT32_MAX;
    size_t index;
    uint8_t bit;
    for (index = 0U; index < size; ++index) {
        crc ^= bytes[index];
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320) : crc >> 1U;
        }
    }
    return ~crc;
}

static bool generation_after(uint32_t left, uint32_t right) {
    const uint32_t delta = left - right;
    return delta != 0U && delta < UINT32_C(0x80000000);
}

static bool record_is_erased(const uint8_t *record) {
    size_t index;
    for (index = 0U; index < COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES; ++index) {
        if (record[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

bool companion_u5_ota_rollback_record_encode(uint32_t counter, uint32_t generation, uint8_t *record,
                                             size_t size) {
    const uint32_t fields[3] = {COMPANION_U5_OTA_ROLLBACK_MAGIC, counter, generation};
    uint32_t checksum;
    if (record == NULL || size != COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES) {
        return false;
    }
    memcpy(record, fields, sizeof(fields));
    checksum = crc32(record, sizeof(fields));
    memcpy(&record[sizeof(fields)], &checksum, sizeof(checksum));
    return true;
}

bool companion_u5_ota_rollback_record_decode(const uint8_t *record, size_t size, uint32_t *counter,
                                             uint32_t *generation) {
    uint32_t fields[4];
    if (record == NULL || counter == NULL || generation == NULL ||
        size != COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES) {
        return false;
    }
    memcpy(fields, record, sizeof(fields));
    if (fields[0] != COMPANION_U5_OTA_ROLLBACK_MAGIC ||
        fields[3] != crc32(record, 3U * sizeof(uint32_t))) {
        return false;
    }
    *counter = fields[1];
    *generation = fields[2];
    return true;
}

bool companion_u5_ota_rollback_counter_select(const uint8_t *slot0, const uint8_t *slot1,
                                              companion_u5_ota_rollback_counter_t *selected) {
    uint32_t counters[2];
    uint32_t generations[2];
    const bool valid0 = companion_u5_ota_rollback_record_decode(
        slot0, COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES, &counters[0], &generations[0]);
    const bool valid1 = companion_u5_ota_rollback_record_decode(
        slot1, COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES, &counters[1], &generations[1]);
    uint8_t newest;

    if (selected == NULL || (!valid0 && !valid1)) {
        return false;
    }
    if (valid0 && valid1 &&
        ((generations[0] == generations[1] && counters[0] != counters[1]) ||
         (generations[0] != generations[1] && !generation_after(generations[0], generations[1]) &&
          !generation_after(generations[1], generations[0])))) {
        return false;
    }
    newest = !valid0 ? 1U : (!valid1 || generation_after(generations[0], generations[1]) ? 0U : 1U);
    *selected = (companion_u5_ota_rollback_counter_t){
        .counter = counters[newest],
        .generation = generations[newest],
        .slot = newest,
        .initialized = true,
    };
    return true;
}

bool companion_u5_ota_rollback_counter_accepts(const companion_u5_ota_rollback_counter_t *selected,
                                               uint32_t candidate) {
    return selected != NULL && selected->initialized && candidate >= selected->counter;
}

bool companion_u5_ota_rollback_counter_admits(const companion_u5_ota_rollback_counter_t *selected,
                                              uint32_t candidate) {
    return selected != NULL && selected->initialized && candidate > selected->counter;
}

bool companion_u5_ota_rollback_counter_load(const companion_u5_ota_rollback_storage_t *storage,
                                            companion_u5_ota_rollback_counter_t *selected) {
    uint8_t records[2][COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES];
    if (storage == NULL || selected == NULL || storage->read == NULL || storage->erase == NULL ||
        storage->program == NULL ||
        !storage->read(storage->context, 0U, records[0], sizeof(records[0])) ||
        !storage->read(storage->context, 1U, records[1], sizeof(records[1]))) {
        return false;
    }
    if (record_is_erased(records[0]) && record_is_erased(records[1])) {
        *selected = (companion_u5_ota_rollback_counter_t){
            .counter = 0U,
            .generation = 0U,
            .slot = UINT8_MAX,
            .initialized = true,
        };
        return true;
    }
    return companion_u5_ota_rollback_counter_select(records[0], records[1], selected);
}

bool companion_u5_ota_rollback_counter_update(const companion_u5_ota_rollback_storage_t *storage,
                                              uint32_t candidate,
                                              companion_u5_ota_rollback_counter_t *selected) {
    companion_u5_ota_rollback_counter_t current;
    companion_u5_ota_rollback_counter_t verified;
    uint8_t record[COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES];
    uint8_t target_slot;
    uint32_t next_generation;

    if (selected == NULL || !companion_u5_ota_rollback_counter_load(storage, &current) ||
        candidate < current.counter) {
        return false;
    }
    if (candidate == current.counter) {
        *selected = current;
        return true;
    }

    target_slot = current.slot == UINT8_MAX ? 0U : (uint8_t)(current.slot ^ 1U);
    next_generation = current.slot == UINT8_MAX ? 0U : current.generation + 1U;
    if (!companion_u5_ota_rollback_record_encode(candidate, next_generation, record,
                                                 sizeof(record)) ||
        !storage->erase(storage->context, target_slot) ||
        !storage->program(storage->context, target_slot, record, sizeof(record)) ||
        !companion_u5_ota_rollback_counter_load(storage, &verified) ||
        verified.slot != target_slot || verified.counter != candidate ||
        verified.generation != next_generation) {
        return false;
    }
    *selected = verified;
    return true;
}
