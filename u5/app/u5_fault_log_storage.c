#include "u5_fault_log_storage.h"

#include <stddef.h>
#include <string.h>

#define LOG_STORAGE_MAGIC 0x55464C31U
#define LOG_STORAGE_VERSION 1U

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t payload_bytes;
    uint32_t crc32;
} storage_header_t;

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= bytes[i];
        for (uint8_t bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ (0xEDB88320U & (uint32_t)-(int32_t)(crc & 1U));
    }
    return ~crc;
}

bool companion_u5_fault_log_storage_init(companion_u5_fault_log_storage_t *storage, void *context,
                                         companion_u5_fault_log_read_fn read,
                                         companion_u5_fault_log_write_fn write) {
    if (storage == NULL || read == NULL || write == NULL)
        return false;
    *storage = (companion_u5_fault_log_storage_t){.context = context, .read = read, .write = write};
    return true;
}

bool companion_u5_fault_log_storage_commit(const companion_u5_fault_log_storage_t *storage,
                                           const companion_u5_fault_log_t *log) {
    uint8_t blob[COMPANION_U5_FAULT_LOG_STORAGE_BYTES] = {0};
    storage_header_t header;
    if (storage == NULL || log == NULL || storage->write == NULL ||
        log->count > COMPANION_U5_FAULT_LOG_CAPACITY)
        return false;
    header = (storage_header_t){.magic = LOG_STORAGE_MAGIC,
                                .version = LOG_STORAGE_VERSION,
                                .payload_bytes = (uint32_t)sizeof(*log),
                                .crc32 = 0U};
    (void)memcpy(blob, &header, sizeof(header));
    (void)memcpy(blob + sizeof(header), log, sizeof(*log));
    ((storage_header_t *)blob)->crc32 = crc32(blob, sizeof(blob));
    return storage->write(storage->context, blob, sizeof(blob));
}

bool companion_u5_fault_log_storage_restore(const companion_u5_fault_log_storage_t *storage,
                                            companion_u5_fault_log_t *log) {
    uint8_t blob[COMPANION_U5_FAULT_LOG_STORAGE_BYTES];
    storage_header_t header;
    companion_u5_fault_log_t candidate;
    uint32_t expected;
    if (storage == NULL || log == NULL || storage->read == NULL ||
        !storage->read(storage->context, blob, sizeof(blob)))
        return false;
    (void)memcpy(&header, blob, sizeof(header));
    expected = header.crc32;
    ((storage_header_t *)blob)->crc32 = 0U;
    if (header.magic != LOG_STORAGE_MAGIC || header.version != LOG_STORAGE_VERSION ||
        header.payload_bytes != sizeof(*log) || expected != crc32(blob, sizeof(blob)))
        return false;
    (void)memcpy(&candidate, blob + sizeof(header), sizeof(candidate));
    if (candidate.next >= COMPANION_U5_FAULT_LOG_CAPACITY ||
        candidate.count > COMPANION_U5_FAULT_LOG_CAPACITY)
        return false;
    for (uint32_t i = 0U; i < candidate.count; ++i) {
        companion_u5_fault_log_record_t record;
        if (!companion_u5_fault_log_read(&candidate, i, &record))
            return false;
    }
    *log = candidate;
    return true;
}
