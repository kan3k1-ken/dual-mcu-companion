#include "u5_runtime_fault_publisher.h"

#include <stddef.h>

static void publisher_lock(companion_u5_runtime_fault_publisher_t *publisher) {
    if (publisher->lock != NULL)
        publisher->lock(publisher->lock_context);
}

static void publisher_unlock(companion_u5_runtime_fault_publisher_t *publisher) {
    if (publisher->unlock != NULL)
        publisher->unlock(publisher->lock_context);
}

static bool valid_event(companion_u5_runtime_event_t event) {
    return event >= COMPANION_U5_RUNTIME_EVENT_INIT_FAILURE &&
           event <= COMPANION_U5_RUNTIME_EVENT_RESET_REASON;
}

static bool append_and_commit(companion_u5_runtime_fault_publisher_t *publisher,
                              companion_u5_log_type_t type, uint16_t code, uint32_t detail,
                              uint32_t timestamp_ms) {
    companion_u5_fault_log_t before;
    if (publisher == NULL || publisher->log == NULL)
        return false;
    publisher_lock(publisher);
    if (publisher->deferred_storage) {
        if (publisher->storage_generation == UINT64_MAX) {
            publisher_unlock(publisher);
            return false;
        }
        const bool appended =
            companion_u5_fault_log_append(publisher->log, type, code, detail, timestamp_ms);
        if (appended) {
            publisher->storage_generation++;
            publisher->storage_dirty = true;
        }
        publisher_unlock(publisher);
        return appended;
    }
    before = *publisher->log;
    if (!companion_u5_fault_log_append(publisher->log, type, code, detail, timestamp_ms)) {
        publisher_unlock(publisher);
        return false;
    }
    if (publisher->storage == NULL ||
        companion_u5_fault_log_storage_commit(publisher->storage, publisher->log)) {
        publisher_unlock(publisher);
        return true;
    }
    *publisher->log = before;
    publisher_unlock(publisher);
    return false;
}

bool companion_u5_runtime_fault_publisher_init(companion_u5_runtime_fault_publisher_t *publisher,
                                               companion_u5_fault_log_t *log) {
    if (publisher == NULL || log == NULL)
        return false;
    *publisher = (companion_u5_runtime_fault_publisher_t){.log = log, .initialized = true};
    return true;
}

bool companion_u5_runtime_fault_publisher_bind_storage(
    companion_u5_runtime_fault_publisher_t *publisher,
    const companion_u5_fault_log_storage_t *storage) {
    if (publisher == NULL || !publisher->initialized || publisher->log == NULL || storage == NULL ||
        storage->read == NULL || storage->write == NULL)
        return false;
    publisher_lock(publisher);
    publisher->storage = storage;
    publisher_unlock(publisher);
    return true;
}

bool companion_u5_runtime_fault_publisher_enable_deferred_storage(
    companion_u5_runtime_fault_publisher_t *publisher,
    companion_u5_runtime_fault_publisher_lock_fn lock,
    companion_u5_runtime_fault_publisher_lock_fn unlock, void *lock_context) {
    if (publisher == NULL || !publisher->initialized || publisher->log == NULL || lock == NULL ||
        unlock == NULL)
        return false;
    publisher->lock = lock;
    publisher->unlock = unlock;
    publisher->lock_context = lock_context;
    publisher->deferred_storage = true;
    return true;
}

bool companion_u5_runtime_fault_publisher_storage_dirty(
    companion_u5_runtime_fault_publisher_t *publisher) {
    bool dirty;
    if (publisher == NULL || !publisher->initialized || !publisher->deferred_storage)
        return false;
    publisher_lock(publisher);
    dirty = publisher->storage_dirty;
    publisher_unlock(publisher);
    return dirty;
}

bool companion_u5_runtime_fault_publisher_flush_storage(
    companion_u5_runtime_fault_publisher_t *publisher) {
    companion_u5_fault_log_t snapshot;
    const companion_u5_fault_log_storage_t *storage;
    uint64_t generation;
    bool committed;
    if (publisher == NULL || !publisher->initialized || !publisher->deferred_storage)
        return false;
    publisher_lock(publisher);
    if (!publisher->storage_dirty) {
        publisher_unlock(publisher);
        return true;
    }
    storage = publisher->storage;
    if (storage == NULL) {
        publisher_unlock(publisher);
        return false;
    }
    snapshot = *publisher->log;
    generation = publisher->storage_generation;
    publisher_unlock(publisher);

    committed = companion_u5_fault_log_storage_commit(storage, &snapshot);
    if (!committed)
        return false;
    publisher_lock(publisher);
    if (publisher->storage_generation == generation)
        publisher->storage_dirty = false;
    publisher_unlock(publisher);
    return true;
}

bool companion_u5_runtime_fault_publish(companion_u5_runtime_fault_publisher_t *publisher,
                                        companion_u5_runtime_event_t event, uint32_t detail,
                                        uint32_t timestamp_ms) {
    if (publisher == NULL || !publisher->initialized || publisher->log == NULL ||
        !valid_event(event) || event == COMPANION_U5_RUNTIME_EVENT_RESET_REASON)
        return false;
    return append_and_commit(publisher, COMPANION_U5_LOG_FAULT, (uint16_t)event, detail,
                             timestamp_ms);
}

bool companion_u5_runtime_fault_publish_reset(companion_u5_runtime_fault_publisher_t *publisher,
                                              uint32_t reset_reason, uint32_t timestamp_ms) {
    if (publisher == NULL || !publisher->initialized || publisher->log == NULL)
        return false;
    return append_and_commit(publisher, COMPANION_U5_LOG_RESET, (uint16_t)reset_reason,
                             reset_reason, timestamp_ms);
}

bool companion_u5_runtime_fault_publish_movement(companion_u5_runtime_fault_publisher_t *publisher,
                                                 companion_u5_movement_fault_t fault,
                                                 uint32_t timestamp_ms) {
    if (publisher == NULL || !publisher->initialized || publisher->log == NULL ||
        fault < COMPANION_U5_MOVEMENT_FAULT_NONE ||
        fault > COMPANION_U5_MOVEMENT_FAULT_EMERGENCY_STOP) {
        return false;
    }
    publisher_lock(publisher);
    if (fault == COMPANION_U5_MOVEMENT_FAULT_NONE) {
        publisher->last_movement_fault = fault;
        publisher->has_movement_fault = true;
        publisher_unlock(publisher);
        return true;
    }
    if (publisher->has_movement_fault && publisher->last_movement_fault == fault) {
        publisher_unlock(publisher);
        return true;
    }
    if (publisher->deferred_storage) {
        if (publisher->storage_generation == UINT64_MAX) {
            publisher_unlock(publisher);
            return false;
        }
        if (!companion_u5_fault_log_append(publisher->log, COMPANION_U5_LOG_FAULT,
                                           (uint16_t)COMPANION_U5_RUNTIME_EVENT_INPUT_FAILURE,
                                           (uint32_t)fault, timestamp_ms)) {
            publisher_unlock(publisher);
            return false;
        }
        publisher->storage_generation++;
        publisher->storage_dirty = true;
    } else {
        companion_u5_fault_log_t before = *publisher->log;
        if (!companion_u5_fault_log_append(publisher->log, COMPANION_U5_LOG_FAULT,
                                           (uint16_t)COMPANION_U5_RUNTIME_EVENT_INPUT_FAILURE,
                                           (uint32_t)fault, timestamp_ms) ||
            (publisher->storage != NULL &&
             !companion_u5_fault_log_storage_commit(publisher->storage, publisher->log))) {
            *publisher->log = before;
            publisher_unlock(publisher);
            return false;
        }
    }
    publisher->last_movement_fault = fault;
    publisher->has_movement_fault = true;
    publisher_unlock(publisher);
    return true;
}
