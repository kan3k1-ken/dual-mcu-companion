#ifndef COMPANION_U5_FAULT_LOG_H
#define COMPANION_U5_FAULT_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_FAULT_LOG_CAPACITY 32U

typedef enum {
    COMPANION_U5_LOG_BOOT = 1,
    COMPANION_U5_LOG_FAULT = 2,
    COMPANION_U5_LOG_RESET = 3
} companion_u5_log_type_t;

typedef struct {
    uint32_t timestamp_ms;
    uint32_t sequence;
    uint16_t code;
    uint8_t type;
    uint8_t reserved;
    uint32_t detail;
    uint32_t crc32;
} companion_u5_fault_log_record_t;

typedef struct {
    companion_u5_fault_log_record_t records[COMPANION_U5_FAULT_LOG_CAPACITY];
    uint32_t next;
    uint32_t count;
    uint32_t next_sequence;
} companion_u5_fault_log_t;

void companion_u5_fault_log_init(companion_u5_fault_log_t *log);
bool companion_u5_fault_log_append(companion_u5_fault_log_t *log, companion_u5_log_type_t type,
                                   uint16_t code, uint32_t detail, uint32_t timestamp_ms);
bool companion_u5_fault_log_read(const companion_u5_fault_log_t *log, uint32_t index,
                                 companion_u5_fault_log_record_t *record);
bool companion_u5_fault_log_validate(const companion_u5_fault_log_record_t *record);
size_t companion_u5_fault_log_count(const companion_u5_fault_log_t *log);

#endif
