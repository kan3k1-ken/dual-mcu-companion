#ifndef COMPANION_U5_RUNTIME_TELEMETRY_TX_H
#define COMPANION_U5_RUNTIME_TELEMETRY_TX_H

#include "u5_runtime_telemetry.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* UI-task-owned pending storage with an ISR-safe busy flag.  A pending
 * snapshot is deliberately coalesced so diagnostics cannot build an
 * unbounded queue when the serial link is slower than the producer. */
typedef struct {
    uint32_t start_attempts;
    uint32_t start_failures;
    uint32_t completions;
    uint32_t hal_errors;
} companion_u5_runtime_telemetry_tx_counters_t;

typedef struct {
    atomic_bool busy;
    atomic_uint start_attempts;
    atomic_uint start_failures;
    atomic_uint completions;
    atomic_uint hal_errors;
    bool pending_valid;
    companion_u5_runtime_telemetry_snapshot_t pending;
} companion_u5_runtime_telemetry_tx_t;

void companion_u5_runtime_telemetry_tx_init(companion_u5_runtime_telemetry_tx_t *tx);

/* Returns true only when the caller owns the UART buffer and may start a
 * transfer.  While a transfer is active, the newest snapshot replaces the
 * previous pending value and this function returns false. */
bool companion_u5_runtime_telemetry_tx_offer(
    companion_u5_runtime_telemetry_tx_t *tx,
    const companion_u5_runtime_telemetry_snapshot_t *snapshot,
    companion_u5_runtime_telemetry_snapshot_t *to_send);

/* Claims the coalesced snapshot after the previous transfer completed. */
bool companion_u5_runtime_telemetry_tx_take_pending(
    companion_u5_runtime_telemetry_tx_t *tx, companion_u5_runtime_telemetry_snapshot_t *to_send);

/* Called from the UART terminal callback.  It only changes the atomic state;
 * formatting and the next HAL call stay in task context. */
void companion_u5_runtime_telemetry_tx_complete(companion_u5_runtime_telemetry_tx_t *tx);

/* Records the result of one bounded start routine invocation. */
void companion_u5_runtime_telemetry_tx_record_start(companion_u5_runtime_telemetry_tx_t *tx,
                                                    bool accepted);

/* Records a terminal HAL error independently of a rejected start. */
void companion_u5_runtime_telemetry_tx_record_hal_error(companion_u5_runtime_telemetry_tx_t *tx);

/* Reads independently atomic counters; adjacent values may differ by one ISR event. */
void companion_u5_runtime_telemetry_tx_get_counters(
    const companion_u5_runtime_telemetry_tx_t *tx,
    companion_u5_runtime_telemetry_tx_counters_t *counters);

/* Called when HAL rejects the transfer or reports a terminal error. */
void companion_u5_runtime_telemetry_tx_abort(companion_u5_runtime_telemetry_tx_t *tx);

bool companion_u5_runtime_telemetry_tx_busy(const companion_u5_runtime_telemetry_tx_t *tx);

#ifdef __cplusplus
}
#endif

#endif
