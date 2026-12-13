#include "u5_freertos_runtime.h"

#include <stdint.h>
#include <stdio.h>

static int expect_equal(uint32_t expected, uint32_t actual, const char *name) {
    if (expected == actual)
        return 0;
    (void)fprintf(stderr, "%s: expected %lu, got %lu\n", name, (unsigned long)expected,
                  (unsigned long)actual);
    return 1;
}

int main(void) {
    int failures = 0;

    failures += expect_equal(
        100U, companion_u5_freertos_runtime_next_wake_anchor(100U, 110U, 10U), "at deadline");
    failures += expect_equal(
        100U, companion_u5_freertos_runtime_next_wake_anchor(100U, 109U, 10U), "before deadline");
    failures += expect_equal(
        197U, companion_u5_freertos_runtime_next_wake_anchor(100U, 197U, 10U), "after deadline");
    failures += expect_equal(UINT32_MAX - 5U,
                             companion_u5_freertos_runtime_next_wake_anchor(
                                 UINT32_MAX - 5U, 3U, 10U),
                             "wrap before deadline");
    failures += expect_equal(
        20U, companion_u5_freertos_runtime_next_wake_anchor(UINT32_MAX - 5U, 20U, 10U),
        "wrap after deadline");
    if (failures == 0)
        (void)puts("Periodic wake reanchor: PASS");
    return failures == 0 ? 0 : 1;
}
