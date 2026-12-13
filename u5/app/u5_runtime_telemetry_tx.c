#include "u5_runtime_telemetry_tx.h"

#include <stddef.h>

_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "telemetry counters must be lock-free in UART ISR");
_Static_assert(sizeof(atomic_uint) == sizeof(uint32_t),
               "telemetry counters require 32-bit atomic_uint");

void companion_u5_runtime_telemetry_tx_init(companion_u5_runtime_telemetry_tx_t *tx) {
    if (tx == NULL) {
        return;
    }
    atomic_init(&tx->busy, false);
    atomic_init(&tx->start_attempts, 0U);
    atomic_init(&tx->start_failures, 0U);
    atomic_init(&tx->completions, 0U);
    atomic_init(&tx->hal_errors, 0U);
    tx->pending_valid = false;
    tx->pending = (companion_u5_runtime_telemetry_snapshot_t){0};
}

bool companion_u5_runtime_telemetry_tx_offer(
    companion_u5_runtime_telemetry_tx_t *tx,
    const companion_u5_runtime_telemetry_snapshot_t *snapshot,
    companion_u5_runtime_telemetry_snapshot_t *to_send) {
    if (tx == NULL || snapshot == NULL || to_send == NULL) {
        return false;
    }
    if (atomic_load_explicit(&tx->busy, memory_order_acquire)) {
        tx->pending = *snapshot;
        tx->pending_valid = true;
        return false;
    }
    *to_send = *snapshot;
    atomic_store_explicit(&tx->busy, true, memory_order_release);
    return true;
}

bool companion_u5_runtime_telemetry_tx_take_pending(
    companion_u5_runtime_telemetry_tx_t *tx, companion_u5_runtime_telemetry_snapshot_t *to_send) {
    if (tx == NULL || to_send == NULL || atomic_load_explicit(&tx->busy, memory_order_acquire) ||
        !tx->pending_valid) {
        return false;
    }
    *to_send = tx->pending;
    tx->pending_valid = false;
    atomic_store_explicit(&tx->busy, true, memory_order_release);
    return true;
}

void companion_u5_runtime_telemetry_tx_complete(companion_u5_runtime_telemetry_tx_t *tx) {
    if (tx != NULL) {
        (void)atomic_fetch_add_explicit(&tx->completions, 1U, memory_order_relaxed);
        atomic_store_explicit(&tx->busy, false, memory_order_release);
    }
}

void companion_u5_runtime_telemetry_tx_record_start(companion_u5_runtime_telemetry_tx_t *tx,
                                                    bool accepted) {
    if (tx == NULL) {
        return;
    }
    (void)atomic_fetch_add_explicit(&tx->start_attempts, 1U, memory_order_relaxed);
    if (!accepted) {
        (void)atomic_fetch_add_explicit(&tx->start_failures, 1U, memory_order_relaxed);
    }
}

void companion_u5_runtime_telemetry_tx_record_hal_error(companion_u5_runtime_telemetry_tx_t *tx) {
    if (tx != NULL) {
        (void)atomic_fetch_add_explicit(&tx->hal_errors, 1U, memory_order_relaxed);
    }
}

void companion_u5_runtime_telemetry_tx_get_counters(
    const companion_u5_runtime_telemetry_tx_t *tx,
    companion_u5_runtime_telemetry_tx_counters_t *counters) {
    if (tx == NULL || counters == NULL) {
        return;
    }
    counters->start_attempts = atomic_load_explicit(&tx->start_attempts, memory_order_relaxed);
    counters->start_failures = atomic_load_explicit(&tx->start_failures, memory_order_relaxed);
    counters->completions = atomic_load_explicit(&tx->completions, memory_order_relaxed);
    counters->hal_errors = atomic_load_explicit(&tx->hal_errors, memory_order_relaxed);
}

void companion_u5_runtime_telemetry_tx_abort(companion_u5_runtime_telemetry_tx_t *tx) {
    if (tx == NULL) {
        return;
    }
    tx->pending_valid = false;
    atomic_store_explicit(&tx->busy, false, memory_order_release);
}

bool companion_u5_runtime_telemetry_tx_busy(const companion_u5_runtime_telemetry_tx_t *tx) {
    return tx != NULL && atomic_load_explicit(&tx->busy, memory_order_acquire);
}
