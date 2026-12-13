#include "u5_runtime_telemetry_tx.h"

#include <stdio.h>
#include <stdlib.h>

/* A logical HAL interrupt identifier, not a guessed physical endpoint. */
enum { USART1_IRQn = 1 };
static companion_u5_runtime_telemetry_tx_t g_u5_telemetry_tx;
static bool irq_enabled;
static bool complete_pending_irq;
static bool reject_start;
static unsigned int enables;
static unsigned int starts;
static uint32_t sent_timestamp;
static bool last_start_accepted;

static void check(bool condition, const char *message) {
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        exit(1);
    }
}

static void HAL_NVIC_EnableIRQ(int irq) {
    check(irq == USART1_IRQn, "only telemetry USART1 IRQ may be enabled");
    ++enables;
    irq_enabled = true;
    if (complete_pending_irq) {
        complete_pending_irq = false;
        companion_u5_runtime_telemetry_tx_complete(&g_u5_telemetry_tx);
    }
}

static bool start_u5_runtime_telemetry_tx(
    const companion_u5_runtime_telemetry_snapshot_t *snapshot) {
    check(irq_enabled, "interrupt must be enabled before a pending transfer starts");
    ++starts;
    sent_timestamp = snapshot->timestamp_ms;
    last_start_accepted = !reject_start;
    companion_u5_runtime_telemetry_tx_record_start(&g_u5_telemetry_tx, last_start_accepted);
    return last_start_accepted;
}

/* Verbatim current main.c functions; the runner hashes both source and excerpt. */
#include "telemetry-irq-service.inc"

static void reset_fixture(void) {
    companion_u5_runtime_telemetry_tx_init(&g_u5_telemetry_tx);
    irq_enabled = false;
    complete_pending_irq = false;
    reject_start = false;
    enables = 0U;
    starts = 0U;
    sent_timestamp = 0U;
    last_start_accepted = false;
}

static void queue_busy_snapshots(void) {
    companion_u5_runtime_telemetry_snapshot_t first = {.timestamp_ms = 1U};
    companion_u5_runtime_telemetry_snapshot_t second = {.timestamp_ms = 2U};
    companion_u5_runtime_telemetry_snapshot_t latest = {.timestamp_ms = 3U};
    companion_u5_runtime_telemetry_snapshot_t outgoing;
    check(companion_u5_runtime_telemetry_tx_offer(&g_u5_telemetry_tx, &first, &outgoing),
          "first snapshot claims buffer");
    check(!companion_u5_runtime_telemetry_tx_offer(&g_u5_telemetry_tx, &second, &outgoing),
          "second snapshot stays pending while busy");
    check(!companion_u5_runtime_telemetry_tx_offer(&g_u5_telemetry_tx, &latest, &outgoing),
          "latest pending snapshot coalesces");
}

int main(void) {
    /* Keep the extracted helper referenced even in the deliberately red source. */
    (void)ensure_u5_runtime_telemetry_irq;
    reset_fixture();
    queue_busy_snapshots();
    complete_pending_irq = true;
    service_u5_runtime_telemetry_tx();
    check(irq_enabled && enables == 1U && starts == 1U && sent_timestamp == 3U,
          "busy UART with disabled IRQ must recover and send the latest pending snapshot");
    check(last_start_accepted, "recovered pending transfer start is accepted");
    check(companion_u5_runtime_telemetry_tx_busy(&g_u5_telemetry_tx),
          "restarted UART retains exclusive buffer ownership");

    reset_fixture();
    queue_busy_snapshots();
    irq_enabled = true;
    service_u5_runtime_telemetry_tx();
    check(enables == 1U && starts == 0U && g_u5_telemetry_tx.pending_valid,
          "active transfer is not restarted or overwritten");

    reset_fixture();
    service_u5_runtime_telemetry_tx();
    check(enables == 1U && starts == 0U && !companion_u5_runtime_telemetry_tx_busy(&g_u5_telemetry_tx),
          "idle service restores IRQ without fabricating a transfer");

    reset_fixture();
    queue_busy_snapshots();
    companion_u5_runtime_telemetry_tx_complete(&g_u5_telemetry_tx);
    service_u5_runtime_telemetry_tx();
    check(enables == 1U && starts == 1U && sent_timestamp == 3U,
          "ordinary completion sends only the latest coalesced snapshot");

    reset_fixture();
    queue_busy_snapshots();
    complete_pending_irq = true;
    reject_start = true;
    service_u5_runtime_telemetry_tx();
    check(enables == 1U && starts == 1U && !g_u5_telemetry_tx.pending_valid &&
              !companion_u5_runtime_telemetry_tx_busy(&g_u5_telemetry_tx),
          "a rejected pending start clears existing software ownership safely");
    check(!last_start_accepted, "rejected pending transfer is recorded by the start owner");

    reset_fixture();
    for (unsigned int cycle = 0U; cycle < 4U; ++cycle) {
        queue_busy_snapshots();
        irq_enabled = false;
        complete_pending_irq = true;
        service_u5_runtime_telemetry_tx();
        check(enables == cycle + 1U && starts == cycle + 1U,
              "each service has one bounded recovery and at most one pending start");
        companion_u5_runtime_telemetry_tx_complete(&g_u5_telemetry_tx);
    }

    puts("PASS: 6 actual-source telemetry IRQ recovery scenarios; no target/HIL claim");
    return 0;
}
