#ifndef COMPANION_U5_FAULT_PERSISTENCE_RETRY_H
#define COMPANION_U5_FAULT_PERSISTENCE_RETRY_H

#include "u5_movement_fault_model.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    companion_u5_movement_fault_t pending_fault;
    companion_u5_movement_fault_t admitted_fault;
    uint32_t next_retry_ms;
    bool pending;
    bool has_admitted_fault;
} companion_u5_fault_persistence_retry_t;

void companion_u5_fault_persistence_retry_init(companion_u5_fault_persistence_retry_t *retry);
bool companion_u5_fault_persistence_retry_take_due(companion_u5_fault_persistence_retry_t *retry,
                                                   companion_u5_movement_fault_t current_fault,
                                                   uint32_t now_ms,
                                                   companion_u5_movement_fault_t *attempt_fault);
void companion_u5_fault_persistence_retry_record(companion_u5_fault_persistence_retry_t *retry,
                                                 companion_u5_movement_fault_t attempted_fault,
                                                 uint32_t now_ms, bool succeeded);
bool companion_u5_fault_persistence_retry_pending(
    const companion_u5_fault_persistence_retry_t *retry);

#endif
