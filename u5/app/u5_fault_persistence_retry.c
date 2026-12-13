#include "u5_fault_persistence_retry.h"

#include <stddef.h>

#define COMPANION_U5_FAULT_PERSISTENCE_RETRY_MS 1000U

static bool due(uint32_t now_ms, uint32_t deadline_ms) {
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static uint8_t fault_priority(companion_u5_movement_fault_t fault) {
    switch (fault) {
    case COMPANION_U5_MOVEMENT_FAULT_EMERGENCY_STOP:
        return 5U;
    case COMPANION_U5_MOVEMENT_FAULT_TIMEOUT:
        return 4U;
    case COMPANION_U5_MOVEMENT_FAULT_SENSOR:
        return 3U;
    case COMPANION_U5_MOVEMENT_FAULT_LINK:
        return 2U;
    case COMPANION_U5_MOVEMENT_FAULT_POWER:
        return 1U;
    case COMPANION_U5_MOVEMENT_FAULT_NONE:
    default:
        return 0U;
    }
}

void companion_u5_fault_persistence_retry_init(companion_u5_fault_persistence_retry_t *retry) {
    if (retry != NULL) {
        *retry = (companion_u5_fault_persistence_retry_t){0};
    }
}

bool companion_u5_fault_persistence_retry_take_due(companion_u5_fault_persistence_retry_t *retry,
                                                   companion_u5_movement_fault_t current_fault,
                                                   uint32_t now_ms,
                                                   companion_u5_movement_fault_t *attempt_fault) {
    if (retry == NULL || attempt_fault == NULL) {
        return false;
    }
    if (retry->pending) {
        if (current_fault != COMPANION_U5_MOVEMENT_FAULT_NONE &&
            fault_priority(current_fault) > fault_priority(retry->pending_fault)) {
            retry->pending_fault = current_fault;
        }
        if (!due(now_ms, retry->next_retry_ms)) {
            return false;
        }
        *attempt_fault = retry->pending_fault;
        return true;
    }
    if (current_fault == COMPANION_U5_MOVEMENT_FAULT_NONE) {
        if (!retry->has_admitted_fault) {
            return false;
        }
        *attempt_fault = current_fault;
        return true;
    }
    if (retry->has_admitted_fault &&
        fault_priority(current_fault) <= fault_priority(retry->admitted_fault)) {
        return false;
    }
    *attempt_fault = current_fault;
    return true;
}

void companion_u5_fault_persistence_retry_record(companion_u5_fault_persistence_retry_t *retry,
                                                 companion_u5_movement_fault_t attempted_fault,
                                                 uint32_t now_ms, bool succeeded) {
    if (retry == NULL) {
        return;
    }
    if (succeeded) {
        retry->pending = false;
        if (attempted_fault == COMPANION_U5_MOVEMENT_FAULT_NONE) {
            retry->has_admitted_fault = false;
        } else {
            retry->admitted_fault = attempted_fault;
            retry->has_admitted_fault = true;
        }
        return;
    }
    retry->pending = true;
    retry->pending_fault = attempted_fault;
    retry->next_retry_ms = now_ms + COMPANION_U5_FAULT_PERSISTENCE_RETRY_MS;
}

bool companion_u5_fault_persistence_retry_pending(
    const companion_u5_fault_persistence_retry_t *retry) {
    return retry != NULL && retry->pending;
}
