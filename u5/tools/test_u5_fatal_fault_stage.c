#include "u5_fatal_fault_stage.h"

#include <stdint.h>
#include <stdio.h>

static int require(uint32_t actual, uint32_t expected, const char *message) {
    if (actual != expected) {
        (void)fprintf(stderr, "FAIL: %s (expected %lu, got %lu)\n", message,
                      (unsigned long)expected, (unsigned long)actual);
        return 1;
    }
    return 0;
}

int main(void) {
    return require(companion_u5_fatal_fault_stage(COMPANION_U5_FATAL_FAULT_ASSERT), 31U,
                   "assert stage") ||
                   require(companion_u5_fatal_fault_stage(COMPANION_U5_FATAL_FAULT_MALLOC), 32U,
                           "malloc stage") ||
                   require(companion_u5_fatal_fault_stage(
                               COMPANION_U5_FATAL_FAULT_STACK_OVERFLOW),
                           33U, "stack overflow stage") ||
                   require(companion_u5_fatal_fault_stage(COMPANION_U5_FATAL_FAULT_ERROR_HANDLER),
                           34U,
                           "error handler stage") ||
                   require(companion_u5_fatal_fault_callsite(0x08024545U), 0x08024544U,
                           "assert callsite clears Thumb state bit");
}
