#ifndef COMPANION_U5_RUNTIME_FAULT_PUBLISHER_H
#define COMPANION_U5_RUNTIME_FAULT_PUBLISHER_H

#include "u5_fault_log.h"
#include "u5_fault_log_storage.h"
#include "u5_movement_fault_model.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_U5_RUNTIME_EVENT_INIT_FAILURE = 1,
    COMPANION_U5_RUNTIME_EVENT_INPUT_FAILURE,
    COMPANION_U5_RUNTIME_EVENT_COORDINATOR_FAILURE,
    COMPANION_U5_RUNTIME_EVENT_OUTPUT_FAILURE,
    COMPANION_U5_RUNTIME_EVENT_PERSISTENCE_FAILURE,
    COMPANION_U5_RUNTIME_EVENT_RESET_REASON
} companion_u5_runtime_event_t;

typedef void (*companion_u5_runtime_fault_publisher_lock_fn)(void *context);

typedef struct {
    companion_u5_fault_log_t *log;
    const companion_u5_fault_log_storage_t *storage;
    companion_u5_movement_fault_t last_movement_fault;
    companion_u5_runtime_fault_publisher_lock_fn lock;
    companion_u5_runtime_fault_publisher_lock_fn unlock;
    void *lock_context;
    uint64_t storage_generation;
    bool has_movement_fault;
    bool initialized;
    bool deferred_storage;
    bool storage_dirty;
} companion_u5_runtime_fault_publisher_t;

bool companion_u5_runtime_fault_publisher_init(companion_u5_runtime_fault_publisher_t *publisher,
                                               companion_u5_fault_log_t *log);
bool companion_u5_runtime_fault_publisher_bind_storage(
    companion_u5_runtime_fault_publisher_t *publisher,
    const companion_u5_fault_log_storage_t *storage);
bool companion_u5_runtime_fault_publisher_enable_deferred_storage(
    companion_u5_runtime_fault_publisher_t *publisher,
    companion_u5_runtime_fault_publisher_lock_fn lock,
    companion_u5_runtime_fault_publisher_lock_fn unlock, void *lock_context);
bool companion_u5_runtime_fault_publisher_storage_dirty(
    companion_u5_runtime_fault_publisher_t *publisher);
bool companion_u5_runtime_fault_publisher_flush_storage(
    companion_u5_runtime_fault_publisher_t *publisher);
bool companion_u5_runtime_fault_publish(companion_u5_runtime_fault_publisher_t *publisher,
                                        companion_u5_runtime_event_t event, uint32_t detail,
                                        uint32_t timestamp_ms);
bool companion_u5_runtime_fault_publish_reset(companion_u5_runtime_fault_publisher_t *publisher,
                                              uint32_t reset_reason, uint32_t timestamp_ms);
/* Persist only transitions into a non-clear movement fault. */
bool companion_u5_runtime_fault_publish_movement(companion_u5_runtime_fault_publisher_t *publisher,
                                                 companion_u5_movement_fault_t fault,
                                                 uint32_t timestamp_ms);

#endif
