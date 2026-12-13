#ifndef COMPANION_U5_FAULT_LOG_STORAGE_H
#define COMPANION_U5_FAULT_LOG_STORAGE_H

#include "u5_fault_log.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_FAULT_LOG_STORAGE_BYTES (16U + sizeof(companion_u5_fault_log_t))

typedef bool (*companion_u5_fault_log_read_fn)(void *context, uint8_t *bytes, size_t length);
typedef bool (*companion_u5_fault_log_write_fn)(void *context, const uint8_t *bytes, size_t length);

typedef struct {
    void *context;
    companion_u5_fault_log_read_fn read;
    companion_u5_fault_log_write_fn write;
} companion_u5_fault_log_storage_t;

bool companion_u5_fault_log_storage_init(companion_u5_fault_log_storage_t *storage, void *context,
                                         companion_u5_fault_log_read_fn read,
                                         companion_u5_fault_log_write_fn write);
bool companion_u5_fault_log_storage_restore(const companion_u5_fault_log_storage_t *storage,
                                            companion_u5_fault_log_t *log);
bool companion_u5_fault_log_storage_commit(const companion_u5_fault_log_storage_t *storage,
                                           const companion_u5_fault_log_t *log);

#endif
