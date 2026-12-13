#include "u5_fault_persistence_retry.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

int main(void) {
    companion_u5_fault_persistence_retry_t retry;
    companion_u5_movement_fault_t attempt;

    companion_u5_fault_persistence_retry_init(&retry);
    if (require(companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_LINK, 10U, &attempt),
                "first movement fault is due") ||
        require(attempt == COMPANION_U5_MOVEMENT_FAULT_LINK,
                "first attempt is the current fault")) {
        return 1;
    }
    companion_u5_fault_persistence_retry_record(&retry, attempt, 10U, false);

    if (require(!companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_LINK, 30U, &attempt),
                "backoff window prevents a per-cycle storage retry") ||
        require(!companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_NONE, 40U, &attempt),
                "recovery during backoff does not bypass the retry deadline")) {
        return 1;
    }

    if (require(!companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_POWER, 30U, &attempt),
                "a changed fault remains subject to the existing backoff")) {
        return 1;
    }

    if (require(companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_POWER, 1010U, &attempt),
                "retry is due after the bounded backoff") ||
        require(attempt == COMPANION_U5_MOVEMENT_FAULT_LINK,
                "retry retains the highest-priority fault in the active episode")) {
        return 1;
    }
    companion_u5_fault_persistence_retry_record(&retry, attempt, 1010U, true);
    if (require(!companion_u5_fault_persistence_retry_pending(&retry),
                "successful retry clears pending persistence")) {
        return 1;
    }

    if (require(!companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_POWER, 1020U, &attempt),
                "a lower-priority cause does not churn storage during one fault episode") ||
        require(companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_SENSOR, 1030U, &attempt),
                "a higher-priority cause is persisted as an escalation") ||
        require(attempt == COMPANION_U5_MOVEMENT_FAULT_SENSOR,
                "the escalation retains its fault identity")) {
        return 1;
    }
    companion_u5_fault_persistence_retry_record(&retry, attempt, 1030U, true);
    if (require(!companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_LINK, 1040U, &attempt),
                "a cause below the admitted episode maximum remains suppressed")) {
        return 1;
    }
    if (require(companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_NONE, 1050U, &attempt),
                "clearing the movement fault arms the next transition") ||
        require(attempt == COMPANION_U5_MOVEMENT_FAULT_NONE,
                "the clear transition is identified explicitly")) {
        return 1;
    }
    companion_u5_fault_persistence_retry_record(&retry, attempt, 1050U, true);
    if (require(companion_u5_fault_persistence_retry_take_due(
                    &retry, COMPANION_U5_MOVEMENT_FAULT_LINK, 1060U, &attempt),
                 "a new movement fault episode is admitted")) {
        return 1;
    }

    return 0;
}
