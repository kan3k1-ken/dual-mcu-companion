#include "u5_fault_log.h"

#include <stddef.h>

static uint32_t crc32_record(const companion_u5_fault_log_record_t *record) {
    const uint8_t *bytes = (const uint8_t *)record;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < offsetof(companion_u5_fault_log_record_t, crc32); ++i) {
        crc ^= bytes[i];
        for (uint8_t bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ (0xEDB88320U & (uint32_t)-(int32_t)(crc & 1U));
    }
    return ~crc;
}

void companion_u5_fault_log_init(companion_u5_fault_log_t *log) {
    if (log != NULL)
        *log = (companion_u5_fault_log_t){0};
}

bool companion_u5_fault_log_append(companion_u5_fault_log_t *log, companion_u5_log_type_t type,
                                   uint16_t code, uint32_t detail, uint32_t timestamp_ms) {
    companion_u5_fault_log_record_t record;
    if (log == NULL || type == 0U)
        return false;
    record = (companion_u5_fault_log_record_t){.timestamp_ms = timestamp_ms,
                                               .sequence = log->next_sequence++,
                                               .code = code,
                                               .type = (uint8_t)type,
                                               .detail = detail};
    record.crc32 = crc32_record(&record);
    log->records[log->next] = record;
    log->next = (log->next + 1U) % COMPANION_U5_FAULT_LOG_CAPACITY;
    if (log->count < COMPANION_U5_FAULT_LOG_CAPACITY)
        log->count++;
    return true;
}

bool companion_u5_fault_log_read(const companion_u5_fault_log_t *log, uint32_t index,
                                 companion_u5_fault_log_record_t *record) {
    uint32_t oldest;
    uint32_t slot;
    if (log == NULL || record == NULL || index >= log->count)
        return false;
    oldest = (log->next + COMPANION_U5_FAULT_LOG_CAPACITY - log->count) %
             COMPANION_U5_FAULT_LOG_CAPACITY;
    slot = (oldest + index) % COMPANION_U5_FAULT_LOG_CAPACITY;
    *record = log->records[slot];
    return companion_u5_fault_log_validate(record);
}

bool companion_u5_fault_log_validate(const companion_u5_fault_log_record_t *record) {
    return record != NULL && record->type != 0U && record->crc32 == crc32_record(record);
}

size_t companion_u5_fault_log_count(const companion_u5_fault_log_t *log) {
    return log == NULL ? 0U : (size_t)log->count;
}
