#include "u5_runtime_fault_publisher.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t storage_blob[COMPANION_U5_FAULT_LOG_STORAGE_BYTES];
static unsigned write_calls;
static bool fail_write;
static companion_u5_runtime_fault_publisher_t *publish_during_write;

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

static void fake_lock(void *context) { (void)context; }

static bool fake_read(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    (void)memcpy(bytes, storage_blob, length);
    return true;
}

static bool fake_write(void *context, const uint8_t *bytes, size_t length) {
    (void)context;
    write_calls++;
    if (publish_during_write != NULL) {
        companion_u5_runtime_fault_publisher_t *publisher = publish_during_write;
        publish_during_write = NULL;
        if (!companion_u5_runtime_fault_publish(
                publisher, COMPANION_U5_RUNTIME_EVENT_OUTPUT_FAILURE, 88U, 201U))
            return false;
    }
    if (fail_write)
        return false;
    (void)memcpy(storage_blob, bytes, length);
    return true;
}

int main(void) {
    companion_u5_fault_log_t log;
    companion_u5_runtime_fault_publisher_t publisher;
    companion_u5_fault_log_storage_t storage;

    companion_u5_fault_log_init(&log);
    if (require(companion_u5_runtime_fault_publisher_init(&publisher, &log),
                "publisher initializes") ||
        require(companion_u5_fault_log_storage_init(&storage, NULL, fake_read, fake_write),
                "storage initializes") ||
        require(companion_u5_runtime_fault_publisher_enable_deferred_storage(
                    &publisher, fake_lock, fake_lock, NULL),
                "deferred storage enables") ||
        require(companion_u5_runtime_fault_publisher_bind_storage(&publisher, &storage),
                "storage binds after deferred mode is enabled") ||
        require(companion_u5_runtime_fault_publish(
                    &publisher, COMPANION_U5_RUNTIME_EVENT_INPUT_FAILURE, 77U, 200U),
                "runtime publish appends in memory") ||
        require(write_calls == 0U, "runtime publish performs no storage I/O") ||
        require(companion_u5_runtime_fault_publisher_storage_dirty(&publisher),
                "runtime publish marks storage dirty")) {
        return 1;
    }

    fail_write = true;
    if (require(!companion_u5_runtime_fault_publisher_flush_storage(&publisher),
                "failed flush is reported") ||
        require(companion_u5_runtime_fault_publisher_storage_dirty(&publisher),
                "failed flush remains retryable")) {
        return 1;
    }

    fail_write = false;
    publish_during_write = &publisher;
    if (require(companion_u5_runtime_fault_publisher_flush_storage(&publisher),
                "snapshot flush succeeds") ||
        require(companion_u5_runtime_fault_publisher_storage_dirty(&publisher),
                "event published during a flush remains dirty") ||
        require(companion_u5_runtime_fault_publisher_flush_storage(&publisher),
                "newer generation flush succeeds") ||
        require(!companion_u5_runtime_fault_publisher_storage_dirty(&publisher),
                "matching generation clears dirty") ||
        require(companion_u5_fault_log_count(&log) == 2U,
                "both runtime events remain in the in-memory log")) {
        return 1;
    }
    (void)puts("PASS: runtime faults use versioned deferred storage snapshots");
    return 0;
}
