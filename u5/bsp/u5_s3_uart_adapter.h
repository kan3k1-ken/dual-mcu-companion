#ifndef COMPANION_U5_S3_UART_ADAPTER_H
#define COMPANION_U5_S3_UART_ADAPTER_H

#include "s3_link_supervisor.h"
#include "u5_cota_link.h"
#include "observation_protocol.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>

/* Retain a selected frame prefix and a complete maximum-size successor frame. */
#define COMPANION_U5_S3_UART_MAX_FRAME_SIZE (COMPANION_OBSERVATION_FRAME_SIZE * 2U)
#define COMPANION_U5_S3_UART_RX_RING_CAPACITY (2048U)
#define COMPANION_U5_S3_UART_RECOVERY_QUIET_MS (250U)

typedef struct {
    /* The IRQ is the single producer and the U5 runtime task is the single
     * consumer. The indices and discontinuity sequence use C11 atomics so a
     * task never restores a stale read position after an IRQ pre-emption. */
    uint8_t rx_ring[COMPANION_U5_S3_UART_RX_RING_CAPACITY];
    atomic_uint_least16_t rx_write_index;
    atomic_uint_least16_t rx_read_index;
    atomic_uint_least32_t rx_discontinuity_sequence;
    atomic_uint_least32_t rx_activity_sequence;
    uint32_t rx_discontinuity_handled_sequence;
    atomic_uint_least32_t uart_fault_count;
    uint32_t uart_fault_handled_count;
    atomic_uint_least32_t rx_overrun_count;
    uint8_t frame[COMPANION_U5_S3_UART_MAX_FRAME_SIZE];
    size_t frame_length;
    size_t expected_length;
    uint8_t cota_frame[U5_COTA_MAX_FRAME_BYTES];
    size_t cota_length;
    size_t cota_expected;
    bool cota_delivery_enabled;
    bool cota_pending;
    bool cota_quarantined;
    bool recovery_waiting;
    uint32_t recovery_activity;
    uint32_t recovery_discontinuity;
    uint32_t recovery_since_ms;
    uint8_t pending_intent[COMPANION_UART_INTENT_FRAME_SIZE];
    companion_uart_movement_frame_t pending_movement;
    companion_uart_assistant_affect_frame_t pending_assistant_affect;
    uint32_t pending_assistant_affect_received_at_ms;
    companion_observation_frame_t pending_observation;
    companion_uart_owner_provision_frame_t pending_owner;
    bool owner_pending;
    companion_uart_pin_result_frame_t pending_pin_result;
    bool pin_result_pending;
    companion_u5_s3_link_heartbeat_t heartbeat;
    bool intent_pending;
    bool movement_pending;
    bool assistant_affect_sequence_seen;
    bool assistant_affect_pending;
    bool observation_pending;
    bool observation_sequence_seen[COMPANION_OBSERVATION_SOURCE_COUNT];
    uint32_t latest_observation_sequence[COMPANION_OBSERVATION_SOURCE_COUNT];
    uint32_t latest_assistant_affect_sequence;
    uint32_t invalid_frame_count;
    uint32_t dropped_intent_count;
    uint32_t dropped_observation_count;
    uint32_t rejected_observation_sequence_count;
    uint32_t rejected_assistant_affect_sequence_count;
} companion_u5_s3_uart_adapter_t;

/*
 * Owner: U5 runtime task. This transport-neutral byte-stream adapter accepts
 * legacy fixed frames and opaque COTA frame boundaries. It performs no UART I/O,
 * allocation, blocking, authorization, or actuator action. A decoded intent
 * remains queued for the U5 target runtime, where normal safety arbitration
 * is still mandatory. Do not call from an ISR without external serialization.
 */
void companion_u5_s3_uart_adapter_init(companion_u5_s3_uart_adapter_t *adapter);
size_t companion_u5_s3_uart_adapter_receive(companion_u5_s3_uart_adapter_t *adapter,
                                            const uint8_t *bytes, size_t length,
                                            uint32_t received_at_ms);

/* Raw COTA delivery is disabled until a decoder/session owner is attached.
 * Change it only at an idle, drained boundary. The receiver must validate the
 * complete raw frame with u5_cota_decode before any handler sees it. The
 * multiplexer checks framing/CRC only, not operation/session/business admission.
 * Receive returns the consumed prefix; retain the remainder under backpressure.
 * Output must not alias the adapter. Failed take leaves length unchanged;
 * wire is scratch storage and must be ignored unless take succeeds.
 * A changed rx_discontinuity_sequence invalidates the endpoint session, even
 * when a complete frame was copied before the fault was observed. */
bool companion_u5_s3_uart_adapter_enable_cota(companion_u5_s3_uart_adapter_t *adapter,
                                              bool enabled);
bool companion_u5_s3_uart_adapter_take_cota(companion_u5_s3_uart_adapter_t *adapter, uint8_t *wire,
                                            size_t capacity, size_t *length);

/* Owner-only recovery after actual RX/TX drain or a partial-frame timeout.
 * Drops buffered input and invalidates the transport generation. It grants no
 * admission and never restores a session or a persistent OTA transaction. */
/* Session owner stops delivery and quarantines buffered bytes. This does not
 * establish a fresh boundary; physical quiet/reset remains mandatory. */
void companion_u5_s3_uart_adapter_suspend_cota(companion_u5_s3_uart_adapter_t *adapter);

void companion_u5_s3_uart_adapter_reset_receive(companion_u5_s3_uart_adapter_t *adapter);

/* Task owner, with RX producer excluded and hardware idle checked by caller.
 * True permits one stop/reset attempt after observed silence; it does not stop
 * UART or clear quarantine. A failed attempt requires a new quiet interval.
 * Active OTA delivery never auto-recovers: its session owner must reconcile. */
bool companion_u5_s3_uart_adapter_recovery_due(companion_u5_s3_uart_adapter_t *adapter,
                                               uint32_t now_ms, bool transport_idle);

/* IRQ owner: append one received byte without parsing or blocking. A false
 * result means the byte was deliberately discarded and the next task drain
 * will discard the incomplete stream prefix before accepting fresh frames. */
bool companion_u5_s3_uart_adapter_irq_push(companion_u5_s3_uart_adapter_t *adapter,
                                           uint8_t received_byte);

/* Task-context producer used to drain the hardware DMA ring. It has the same
 * loss semantics as the byte IRQ producer but accepts a bounded contiguous
 * segment so the runtime task does not perform one HAL receive per byte. */
size_t companion_u5_s3_uart_adapter_dma_push(companion_u5_s3_uart_adapter_t *adapter,
                                             const uint8_t *bytes, size_t length);

/* IRQ owner: record a UART transport fault. The U5 task owns the buffered
 * byte discard and clears incomplete parser state before accepting new data. */
void companion_u5_s3_uart_adapter_irq_fault(companion_u5_s3_uart_adapter_t *adapter);

/* U5 runtime-task owner: consume at most byte_budget bytes that were accepted
 * by the IRQ. Frame validation and all later safety arbitration stay in task
 * context. Returns the number of bytes presented to the frame parser. */
size_t companion_u5_s3_uart_adapter_drain(companion_u5_s3_uart_adapter_t *adapter,
                                          uint32_t received_at_ms, size_t byte_budget);

bool companion_u5_s3_uart_adapter_heartbeat(companion_u5_s3_uart_adapter_t *adapter,
                                            companion_u5_s3_link_heartbeat_t *heartbeat);
bool companion_u5_s3_uart_adapter_take_intent(companion_u5_s3_uart_adapter_t *adapter,
                                              uint8_t *intent, size_t intent_capacity,
                                              size_t *intent_length);
bool companion_u5_s3_uart_adapter_take_movement(companion_u5_s3_uart_adapter_t *adapter,
                                                companion_uart_movement_frame_t *movement);
bool companion_u5_s3_uart_adapter_take_assistant_affect(
    companion_u5_s3_uart_adapter_t *adapter, companion_uart_assistant_affect_frame_t *affect,
    uint32_t *received_at_ms);
bool companion_u5_assistant_affect_is_fresh(uint32_t received_at_ms, uint32_t now_ms,
                                            uint32_t ttl_ms);

/**
 * Owner: U5 runtime task. Returns one CRC-verified transport observation to
 * the caller-owned output. The caller must still use the U5 fusion service,
 * which rechecks privacy, TTL, authority flags and profile admission. This
 * function performs no authorization, peripheral I/O or physical action.
 */
bool companion_u5_s3_uart_adapter_take_observation(companion_u5_s3_uart_adapter_t *adapter,
                                                   companion_observation_frame_t *observation);

bool companion_u5_s3_uart_adapter_take_owner(companion_u5_s3_uart_adapter_t *adapter,
                                             companion_uart_owner_provision_frame_t *owner);

bool companion_u5_s3_uart_adapter_take_pin_result(companion_u5_s3_uart_adapter_t *adapter,
                                                  companion_uart_pin_result_frame_t *result);

#endif
