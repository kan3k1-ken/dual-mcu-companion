#include "u5_fatal_fault_stage.h"

uint32_t companion_u5_fatal_fault_stage(companion_u5_fatal_fault_t fault) {
    switch (fault) {
    case COMPANION_U5_FATAL_FAULT_ASSERT:
        return 31U;
    case COMPANION_U5_FATAL_FAULT_MALLOC:
        return 32U;
    case COMPANION_U5_FATAL_FAULT_STACK_OVERFLOW:
        return 33U;
    case COMPANION_U5_FATAL_FAULT_ERROR_HANDLER:
        return 34U;
    default:
        return 0U;
    }
}

uint32_t companion_u5_fatal_fault_callsite(uintptr_t return_address) {
    return (uint32_t)(return_address & ~(uintptr_t)1U);
}
