#ifndef COMPANION_U5_FATAL_FAULT_STAGE_H
#define COMPANION_U5_FATAL_FAULT_STAGE_H

#include <stdint.h>

typedef enum {
    COMPANION_U5_FATAL_FAULT_ASSERT = 0,
    COMPANION_U5_FATAL_FAULT_MALLOC,
    COMPANION_U5_FATAL_FAULT_STACK_OVERFLOW,
    COMPANION_U5_FATAL_FAULT_ERROR_HANDLER
} companion_u5_fatal_fault_t;

uint32_t companion_u5_fatal_fault_stage(companion_u5_fatal_fault_t fault);
uint32_t companion_u5_fatal_fault_callsite(uintptr_t return_address);

#endif
