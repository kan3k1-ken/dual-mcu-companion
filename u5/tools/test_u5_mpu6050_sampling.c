#include "u5_mpu6050_motion_adapter.h"

#include <stdio.h>

static int expect(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

int main(void) {
    bool use_cached_projection = true;
    int failures = 0;

    failures += expect(companion_u5_mpu6050_sampling_should_acquire(1100U, 1100U, true, 1000U, 250U,
                                                                    &use_cached_projection),
                       "sampling acquires when the deadline is due");
    failures += expect(!use_cached_projection, "a due sample does not reuse the cache");

    use_cached_projection = false;
    failures += expect(!companion_u5_mpu6050_sampling_should_acquire(1099U, 1100U, true, 1000U,
                                                                     250U, &use_cached_projection),
                       "sampling waits before the deadline");
    failures += expect(use_cached_projection, "a fresh cache is reused before the deadline");

    use_cached_projection = true;
    failures += expect(!companion_u5_mpu6050_sampling_should_acquire(1099U, 1100U, true, 800U, 250U,
                                                                     &use_cached_projection),
                       "an expired cache still observes the sampling backoff");
    failures += expect(!use_cached_projection,
                       "an expired cache remains invalid before the sampling deadline");
    return failures == 0 ? 0 : 1;
}
