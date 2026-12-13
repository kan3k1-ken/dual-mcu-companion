#include "u5_s3_uart_adapter.h"

#include <stddef.h>
#include <string.h>

enum { COMPANION_UART_TYPE_OFFSET = 3U, COMPANION_U5_S3_SEQUENCE_FORWARD_LIMIT = UINT32_MAX / 2U };

static uint16_t ring_next(uint16_t index) {
    ++index;
    return index == COMPANION_U5_S3_UART_RX_RING_CAPACITY ? 0U : index;
}

static uint16_t ring_write_index(const companion_u5_s3_uart_adapter_t *adapter) {
    return (uint16_t)atomic_load_explicit(&adapter->rx_write_index, memory_order_acquire);
}

static uint16_t ring_read_index(const companion_u5_s3_uart_adapter_t *adapter) {
    return (uint16_t)atomic_load_explicit(&adapter->rx_read_index, memory_order_acquire);
}

static void ring_set_read_index(companion_u5_s3_uart_adapter_t *adapter, uint16_t index) {
    atomic_store_explicit(&adapter->rx_read_index, index, memory_order_release);
}

static uint32_t discontinuity_sequence(const companion_u5_s3_uart_adapter_t *adapter) {
    return (uint32_t)atomic_load_explicit(&adapter->rx_discontinuity_sequence,
                                          memory_order_acquire);
}

static void record_discontinuity(companion_u5_s3_uart_adapter_t *adapter) {
    (void)atomic_fetch_add_explicit(&adapter->rx_discontinuity_sequence, 1U, memory_order_release);
}

static void reset_frame(companion_u5_s3_uart_adapter_t *adapter) {
    adapter->frame_length = 0U;
    adapter->expected_length = 0U;
}

static void reset_cota(companion_u5_s3_uart_adapter_t *adapter) {
    adapter->cota_length = 0U;
    adapter->cota_expected = 0U;
    adapter->cota_pending = false;
}

static bool contains_cota_header(const uint8_t *bytes, size_t length) {
    for (size_t i = 1U; i + 4U <= length; ++i) {
        if (bytes[i] == 0xc3U && bytes[i + 1U] == 0x3cU &&
            (bytes[i + 2U] == 1U || bytes[i + 2U] == 2U) && bytes[i + 3U] == 6U) {
            return true;
        }
    }
    return false;
}

static void quarantine_cota(companion_u5_s3_uart_adapter_t *adapter) {
    ++adapter->invalid_frame_count;
    adapter->cota_quarantined = true;
    reset_frame(adapter);
    reset_cota(adapter);
    record_discontinuity(adapter);
}

static void receive_cota_byte(companion_u5_s3_uart_adapter_t *adapter, uint8_t byte) {
    if (adapter->cota_length >= sizeof(adapter->cota_frame)) {
        quarantine_cota(adapter);
        return;
    }
    adapter->cota_frame[adapter->cota_length++] = byte;
    if (adapter->cota_length == 8U) {
        const size_t payload_length =
            (size_t)adapter->cota_frame[6] | ((size_t)adapter->cota_frame[7] << 8U);
        if (payload_length > U5_COTA_PAYLOAD_BYTES) {
            quarantine_cota(adapter);
            return;
        }
        const uint8_t version = adapter->cota_frame[2];
        if (version != 1U && version != 2U) {
            quarantine_cota(adapter);
            return;
        }
        adapter->cota_expected = U5_COTA_HEADER_BYTES + payload_length + (version == 1U ? 4U : 20U);
        if (adapter->cota_expected > sizeof(adapter->cota_frame)) {
            quarantine_cota(adapter);
            return;
        }
    }
    if (adapter->cota_expected != 0U && adapter->cota_length == adapter->cota_expected) {
        const size_t prefix = adapter->cota_length - 4U;
        uint32_t received_crc = 0U;
        for (unsigned i = 0U; i < 4U; ++i) {
            received_crc |= (uint32_t)adapter->cota_frame[prefix + i] << (8U * i);
        }
        if (u5_cota_crc32(adapter->cota_frame, prefix) != received_crc) {
            quarantine_cota(adapter);
            return;
        }
        if (adapter->cota_delivery_enabled) {
            adapter->cota_pending = true;
        } else {
            reset_cota(adapter);
        }
    }
}

static void restart_from_sync(companion_u5_s3_uart_adapter_t *adapter, uint8_t byte) {
    if (byte == COMPANION_UART_SYNC_0) {
        adapter->frame[0] = byte;
        adapter->frame_length = 1U;
        adapter->expected_length = 0U;
    } else {
        reset_frame(adapter);
    }
}

static size_t frame_length_for_type(uint8_t type) {
    if (type == (uint8_t)COMPANION_UART_FRAME_PIN_RESULT) {
        return COMPANION_UART_PIN_RESULT_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_OWNER_PROVISION) {
        return COMPANION_UART_OWNER_PROVISION_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_HEARTBEAT) {
        return COMPANION_UART_HEARTBEAT_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_INTENT) {
        return COMPANION_UART_INTENT_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_MOVEMENT) {
        return COMPANION_UART_MOVEMENT_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_ASSISTANT_AFFECT) {
        return COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE;
    }
    if (type == COMPANION_OBSERVATION_FRAME_TYPE) {
        return COMPANION_OBSERVATION_FRAME_SIZE;
    }
    return 0U;
}

static bool valid_complete_frame_candidate(const uint8_t *frame, size_t length) {
    companion_uart_frame_t intent;
    companion_uart_movement_frame_t movement;
    companion_uart_assistant_affect_frame_t assistant_affect;
    companion_observation_frame_t observation;
    companion_uart_owner_provision_frame_t owner;
    companion_uart_pin_result_frame_t pin_result;
    uint32_t sequence;

    if (frame == NULL || length < COMPANION_UART_TYPE_OFFSET + 1U ||
        frame[0] != COMPANION_UART_SYNC_0 || frame[1] != COMPANION_UART_SYNC_1) {
        return false;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == (uint8_t)COMPANION_UART_FRAME_PIN_RESULT) {
        return companion_uart_decode_pin_result(frame, length, &pin_result) == COMPANION_UART_OK;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == (uint8_t)COMPANION_UART_FRAME_OWNER_PROVISION) {
        return companion_uart_decode_owner_provision(frame, length, &owner) == COMPANION_UART_OK;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == (uint8_t)COMPANION_UART_FRAME_HEARTBEAT) {
        return companion_uart_decode_heartbeat(frame, length, &sequence) == COMPANION_UART_OK;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == (uint8_t)COMPANION_UART_FRAME_INTENT) {
        return companion_uart_decode_intent(frame, length, &intent) == COMPANION_UART_OK;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == (uint8_t)COMPANION_UART_FRAME_MOVEMENT) {
        return companion_uart_decode_movement(frame, length, &movement) == COMPANION_UART_OK;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == (uint8_t)COMPANION_UART_FRAME_ASSISTANT_AFFECT) {
        return companion_uart_decode_assistant_affect(frame, length, &assistant_affect) ==
               COMPANION_UART_OK;
    }
    if (frame[COMPANION_UART_TYPE_OFFSET] == COMPANION_OBSERVATION_FRAME_TYPE) {
        return companion_observation_decode(frame, length, &observation) ==
               COMPANION_OBSERVATION_OK;
    }
    return false;
}

static bool
incomplete_embedded_frame_candidate_exists(const companion_u5_s3_uart_adapter_t *adapter) {
    static const uint8_t cota_header_v1[] = {0xc3U, 0x3cU, 1U, 6U};
    static const uint8_t cota_header_v2[] = {0xc3U, 0x3cU, 2U, 6U};
    /* Preserve a split OTA header at the rejected legacy boundary until its
     * type byte arrives. Otherwise the payload would re-enter legacy scanning. */
    for (size_t suffix = 1U; suffix < sizeof(cota_header_v1) && suffix < adapter->frame_length;
         ++suffix) {
        const uint8_t *tail = adapter->frame + adapter->frame_length - suffix;
        if (memcmp(tail, cota_header_v1, suffix) == 0 ||
            memcmp(tail, cota_header_v2, suffix) == 0) {
            return true;
        }
    }
    for (size_t offset = 1U; offset + COMPANION_UART_TYPE_OFFSET + 1U <= adapter->frame_length;
         ++offset) {
        size_t candidate_length;

        if (adapter->frame[offset] != COMPANION_UART_SYNC_0 ||
            adapter->frame[offset + 1U] != COMPANION_UART_SYNC_1) {
            continue;
        }
        candidate_length =
            frame_length_for_type(adapter->frame[offset + COMPANION_UART_TYPE_OFFSET]);
        if (candidate_length != 0U && offset + candidate_length > adapter->frame_length &&
            offset + candidate_length <= sizeof(adapter->frame)) {
            return true;
        }
    }
    return false;
}

static bool observation_sequence_is_new(const companion_u5_s3_uart_adapter_t *adapter,
                                        const companion_observation_frame_t *observation) {
    uint32_t delta;

    if (adapter == NULL || observation == NULL ||
        observation->source < COMPANION_OBSERVATION_SOURCE_CAMERA ||
        observation->source >= COMPANION_OBSERVATION_SOURCE_COUNT) {
        return false;
    }
    if (!adapter->observation_sequence_seen[observation->source]) {
        return true;
    }
    delta = observation->sequence - adapter->latest_observation_sequence[observation->source];
    return delta != 0U && delta <= COMPANION_U5_S3_SEQUENCE_FORWARD_LIMIT;
}

static void remember_observation_sequence(companion_u5_s3_uart_adapter_t *adapter,
                                          const companion_observation_frame_t *observation) {
    adapter->observation_sequence_seen[observation->source] = true;
    adapter->latest_observation_sequence[observation->source] = observation->sequence;
}

static bool assistant_affect_sequence_is_new(const companion_u5_s3_uart_adapter_t *adapter,
                                             uint32_t sequence) {
    const uint32_t delta = sequence - adapter->latest_assistant_affect_sequence;

    return !adapter->assistant_affect_sequence_seen ||
           (delta != 0U && delta <= COMPANION_U5_S3_SEQUENCE_FORWARD_LIMIT);
}

static void consume_complete_frame(companion_u5_s3_uart_adapter_t *adapter,
                                   uint32_t received_at_ms) {
    companion_uart_owner_provision_frame_t owner;
    companion_uart_pin_result_frame_t pin_result;
    companion_observation_frame_t observation;
    companion_uart_movement_frame_t movement;
    companion_uart_assistant_affect_frame_t assistant_affect;
    uint32_t sequence;

    if (adapter->expected_length == COMPANION_UART_PIN_RESULT_FRAME_SIZE &&
        companion_uart_decode_pin_result(adapter->frame, adapter->frame_length, &pin_result) ==
            COMPANION_UART_OK) {
        adapter->pending_pin_result = pin_result;
        adapter->pin_result_pending = true;
    } else if (adapter->expected_length == COMPANION_UART_OWNER_PROVISION_FRAME_SIZE &&
               companion_uart_decode_owner_provision(adapter->frame, adapter->frame_length,
                                                     &owner) == COMPANION_UART_OK) {
        if (!adapter->owner_pending) {
            adapter->pending_owner = owner;
            adapter->owner_pending = true;
        }
    } else if (adapter->expected_length == COMPANION_UART_HEARTBEAT_FRAME_SIZE &&
               companion_uart_decode_heartbeat(adapter->frame, adapter->frame_length, &sequence) ==
                   COMPANION_UART_OK) {
        adapter->heartbeat = (companion_u5_s3_link_heartbeat_t){
            .present = true,
            .verified = true,
            .updated = true,
            .sequence = sequence,
            .received_at_ms = received_at_ms,
        };
    } else if (adapter->expected_length == COMPANION_UART_INTENT_FRAME_SIZE &&
               companion_uart_decode_intent(adapter->frame, adapter->frame_length,
                                            &(companion_uart_frame_t){0}) == COMPANION_UART_OK) {
        if (adapter->intent_pending) {
            ++adapter->dropped_intent_count;
        } else {
            for (size_t index = 0U; index < adapter->frame_length; ++index) {
                adapter->pending_intent[index] = adapter->frame[index];
            }
            adapter->intent_pending = true;
        }
    } else if (adapter->expected_length == COMPANION_UART_MOVEMENT_FRAME_SIZE &&
               companion_uart_decode_movement(adapter->frame, adapter->frame_length, &movement) ==
                   COMPANION_UART_OK) {
        if (adapter->movement_pending) {
            ++adapter->dropped_intent_count;
        } else {
            adapter->pending_movement = movement;
            adapter->movement_pending = true;
        }
    } else if (adapter->expected_length == COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE &&
               companion_uart_decode_assistant_affect(adapter->frame, adapter->frame_length,
                                                      &assistant_affect) == COMPANION_UART_OK) {
        if (!assistant_affect_sequence_is_new(adapter, assistant_affect.sequence)) {
            ++adapter->rejected_assistant_affect_sequence_count;
        } else {
            adapter->latest_assistant_affect_sequence = assistant_affect.sequence;
            adapter->assistant_affect_sequence_seen = true;
            adapter->pending_assistant_affect = assistant_affect;
            adapter->pending_assistant_affect_received_at_ms = received_at_ms;
            adapter->assistant_affect_pending = true;
        }
    } else if (adapter->expected_length == COMPANION_OBSERVATION_FRAME_SIZE &&
               companion_observation_decode(adapter->frame, adapter->frame_length, &observation) ==
                   COMPANION_OBSERVATION_OK) {
        if (!observation_sequence_is_new(adapter, &observation)) {
            ++adapter->rejected_observation_sequence_count;
        } else {
            remember_observation_sequence(adapter, &observation);
            if (adapter->observation_pending) {
                ++adapter->dropped_observation_count;
            } else {
                adapter->pending_observation = observation;
                adapter->observation_pending = true;
            }
        }
    } else {
        ++adapter->invalid_frame_count;
    }
    reset_frame(adapter);
}

/*
 * A selected observation frame can be truncated before another fixed frame
 * begins. Preserve arbitrary payload bytes by accepting an embedded sync only
 * after the complete suffix passes that frame class's decoder.
 */
static bool recover_embedded_frame(companion_u5_s3_uart_adapter_t *adapter,
                                   uint32_t received_at_ms) {
    /* An ambiguous legacy prefix must not expose commands inside OTA bytes. */
    if (contains_cota_header(adapter->frame, adapter->frame_length)) {
        return false;
    }
    for (size_t offset = 1U; offset + COMPANION_UART_TYPE_OFFSET + 1U <= adapter->frame_length;
         ++offset) {
        size_t candidate_length;

        if (adapter->frame[offset] != COMPANION_UART_SYNC_0 ||
            adapter->frame[offset + 1U] != COMPANION_UART_SYNC_1) {
            continue;
        }
        candidate_length =
            frame_length_for_type(adapter->frame[offset + COMPANION_UART_TYPE_OFFSET]);
        if (candidate_length == 0U || offset + candidate_length != adapter->frame_length ||
            !valid_complete_frame_candidate(&adapter->frame[offset], candidate_length)) {
            continue;
        }
        memmove(adapter->frame, &adapter->frame[offset], candidate_length);
        adapter->frame_length = candidate_length;
        adapter->expected_length = candidate_length;
        ++adapter->invalid_frame_count;
        consume_complete_frame(adapter, received_at_ms);
        return true;
    }
    return false;
}

void companion_u5_s3_uart_adapter_init(companion_u5_s3_uart_adapter_t *adapter) {
    if (adapter != NULL) {
        memset(adapter, 0, sizeof(*adapter));
        atomic_init(&adapter->rx_write_index, 0U);
        atomic_init(&adapter->rx_read_index, 0U);
        atomic_init(&adapter->rx_discontinuity_sequence, 0U);
        atomic_init(&adapter->rx_activity_sequence, 0U);
        atomic_init(&adapter->uart_fault_count, 0U);
        atomic_init(&adapter->rx_overrun_count, 0U);
    }
}

static void receive_one(companion_u5_s3_uart_adapter_t *adapter, uint8_t byte,
                        uint32_t received_at_ms) {
    if (adapter == NULL) {
        return;
    }

    if (adapter->cota_quarantined || adapter->cota_pending) {
        return;
    }
    if (adapter->cota_length != 0U) {
        receive_cota_byte(adapter, byte);
        return;
    }

    if (adapter->frame_length == 0U) {
        if (byte == COMPANION_UART_SYNC_0) {
            adapter->frame[adapter->frame_length++] = byte;
        }
        return;
    }
    if (adapter->frame_length == 1U) {
        if (byte == COMPANION_UART_SYNC_1) {
            adapter->frame[adapter->frame_length++] = byte;
        } else if (byte == COMPANION_UART_SYNC_0) {
            adapter->frame[0] = byte;
        } else {
            reset_frame(adapter);
        }
        return;
    }
    if (adapter->frame_length == 2U && byte == COMPANION_UART_SYNC_0) {
        ++adapter->invalid_frame_count;
        restart_from_sync(adapter, byte);
        return;
    }
    if (adapter->frame_length >= sizeof(adapter->frame)) {
        if (contains_cota_header(adapter->frame, adapter->frame_length)) {
            quarantine_cota(adapter);
            return;
        }
        ++adapter->invalid_frame_count;
        reset_frame(adapter);
        return;
    }
    adapter->frame[adapter->frame_length++] = byte;
    if (adapter->frame_length == COMPANION_UART_TYPE_OFFSET + 1U) {
        if (byte == 6U) {
            if (adapter->frame[2] != 1U && adapter->frame[2] != 2U) {
                quarantine_cota(adapter);
            } else {
                memcpy(adapter->cota_frame, adapter->frame, adapter->frame_length);
                adapter->cota_length = adapter->frame_length;
            }
            reset_frame(adapter);
            return;
        }
        adapter->expected_length = frame_length_for_type(byte);
        if (adapter->expected_length == 0U) {
            ++adapter->invalid_frame_count;
            restart_from_sync(adapter, byte);
            return;
        }
    }
    if (adapter->expected_length != 0U && adapter->frame_length > adapter->expected_length &&
        contains_cota_header(adapter->frame, adapter->frame_length)) {
        quarantine_cota(adapter);
        return;
    }
    if (adapter->expected_length != 0U &&
        (adapter->frame_length != adapter->expected_length ||
         !valid_complete_frame_candidate(adapter->frame, adapter->frame_length)) &&
        recover_embedded_frame(adapter, received_at_ms)) {
        return;
    }
    if (adapter->expected_length != 0U && adapter->frame_length == adapter->expected_length) {
        if (!valid_complete_frame_candidate(adapter->frame, adapter->frame_length) &&
            contains_cota_header(adapter->frame, adapter->frame_length)) {
            quarantine_cota(adapter);
            return;
        }
        if (!valid_complete_frame_candidate(adapter->frame, adapter->frame_length) &&
            incomplete_embedded_frame_candidate_exists(adapter)) {
            return;
        }
        consume_complete_frame(adapter, received_at_ms);
    }
}

size_t companion_u5_s3_uart_adapter_receive(companion_u5_s3_uart_adapter_t *adapter,
                                            const uint8_t *bytes, size_t length,
                                            uint32_t received_at_ms) {
    if (adapter == NULL || bytes == NULL) {
        return 0U;
    }
    size_t consumed = 0U;
    while (consumed < length && !adapter->cota_pending) {
        receive_one(adapter, bytes[consumed++], received_at_ms);
    }
    (void)atomic_fetch_add_explicit(&adapter->rx_activity_sequence, (uint32_t)consumed,
                                    memory_order_release);
    return consumed;
}

bool companion_u5_s3_uart_adapter_irq_push(companion_u5_s3_uart_adapter_t *adapter,
                                           uint8_t received_byte) {
    uint16_t write_index;
    uint16_t next_index;

    if (adapter == NULL) {
        return false;
    }
    (void)atomic_fetch_add_explicit(&adapter->rx_activity_sequence, 1U, memory_order_release);
    write_index = ring_write_index(adapter);
    next_index = ring_next(write_index);
    if (next_index == ring_read_index(adapter)) {
        (void)atomic_fetch_add_explicit(&adapter->rx_overrun_count, 1U, memory_order_relaxed);
        /* The byte and preceding queued data cannot form a trustworthy frame
         * after loss. The runtime task owns the discard and parser reset. */
        record_discontinuity(adapter);
        return false;
    }
    adapter->rx_ring[write_index] = received_byte;
    atomic_store_explicit(&adapter->rx_write_index, next_index, memory_order_release);
    return true;
}

size_t companion_u5_s3_uart_adapter_dma_push(companion_u5_s3_uart_adapter_t *adapter,
                                             const uint8_t *bytes, size_t length) {
    size_t pushed = 0U;

    if (adapter == NULL || bytes == NULL) {
        return 0U;
    }
    while (pushed < length && companion_u5_s3_uart_adapter_irq_push(adapter, bytes[pushed])) {
        ++pushed;
    }
    return pushed;
}

void companion_u5_s3_uart_adapter_irq_fault(companion_u5_s3_uart_adapter_t *adapter) {
    if (adapter == NULL) {
        return;
    }
    (void)atomic_fetch_add_explicit(&adapter->uart_fault_count, 1U, memory_order_relaxed);
    record_discontinuity(adapter);
}

static bool discard_discontinuous_stream(companion_u5_s3_uart_adapter_t *adapter) {
    uint32_t observed_sequence = discontinuity_sequence(adapter);

    if (observed_sequence == adapter->rx_discontinuity_handled_sequence) {
        return false;
    }
    if (adapter->cota_delivery_enabled || adapter->cota_length != 0U) {
        adapter->cota_quarantined = true;
    }
    reset_frame(adapter);
    reset_cota(adapter);
    adapter->pin_result_pending = false;
    /* Hardware faults invalidate incomplete input but do not establish a safe
     * new boundary for an already ambiguous OTA body. Only owner recovery does. */
    ring_set_read_index(adapter, ring_write_index(adapter));
    adapter->rx_discontinuity_handled_sequence = observed_sequence;
    return true;
}

size_t companion_u5_s3_uart_adapter_drain(companion_u5_s3_uart_adapter_t *adapter,
                                          uint32_t received_at_ms, size_t byte_budget) {
    size_t consumed = 0U;

    if (adapter == NULL) {
        return 0U;
    }
    while (consumed < byte_budget) {
        uint16_t read_index;
        uint8_t received_byte;

        if (discard_discontinuous_stream(adapter)) {
            continue;
        }
        if (adapter->cota_pending) {
            break;
        }
        read_index = ring_read_index(adapter);
        if (read_index == ring_write_index(adapter)) {
            break;
        }
        received_byte = adapter->rx_ring[read_index];
        ring_set_read_index(adapter, ring_next(read_index));
        if (discontinuity_sequence(adapter) != adapter->rx_discontinuity_handled_sequence) {
            continue;
        }
        receive_one(adapter, received_byte, received_at_ms);
        ++consumed;
    }
    return consumed;
}

bool companion_u5_s3_uart_adapter_enable_cota(companion_u5_s3_uart_adapter_t *adapter,
                                              bool enabled) {
    if (adapter == NULL || adapter->frame_length != 0U || adapter->cota_length != 0U ||
        adapter->cota_quarantined || adapter->cota_pending ||
        ring_read_index(adapter) != ring_write_index(adapter) ||
        discontinuity_sequence(adapter) != adapter->rx_discontinuity_handled_sequence) {
        return false;
    }
    adapter->cota_delivery_enabled = enabled;
    return true;
}

bool companion_u5_s3_uart_adapter_take_cota(companion_u5_s3_uart_adapter_t *adapter, uint8_t *wire,
                                            size_t capacity, size_t *length) {
    if (adapter == NULL || wire == NULL || length == NULL ||
        discard_discontinuous_stream(adapter) || !adapter->cota_pending ||
        capacity < adapter->cota_length) {
        return false;
    }
    const size_t copied_length = adapter->cota_length;
    memcpy(wire, adapter->cota_frame, copied_length);
    /* A concurrent IRQ fault invalidates copied bytes; leave the caller's
     * length untouched and require generation reconciliation before dispatch. */
    if (discard_discontinuous_stream(adapter)) {
        return false;
    }
    *length = copied_length;
    reset_cota(adapter);
    return true;
}

void companion_u5_s3_uart_adapter_suspend_cota(companion_u5_s3_uart_adapter_t *adapter) {
    if (adapter == NULL)
        return;
    record_discontinuity(adapter);
    (void)discard_discontinuous_stream(adapter);
    adapter->cota_delivery_enabled = false;
    adapter->cota_quarantined = true;
    adapter->intent_pending = false;
    adapter->movement_pending = false;
    adapter->owner_pending = false;
    adapter->pin_result_pending = false;
    adapter->observation_pending = false;
    adapter->heartbeat = (companion_u5_s3_link_heartbeat_t){0};
    adapter->recovery_waiting = false;
}
void companion_u5_s3_uart_adapter_reset_receive(companion_u5_s3_uart_adapter_t *adapter) {
    if (adapter != NULL) {
        record_discontinuity(adapter);
        (void)discard_discontinuous_stream(adapter);
        adapter->cota_quarantined = false;
        adapter->uart_fault_handled_count =
            (uint32_t)atomic_load_explicit(&adapter->uart_fault_count, memory_order_acquire);
        adapter->recovery_waiting = false;
        adapter->intent_pending = false;
        adapter->movement_pending = false;
        adapter->owner_pending = false;
        adapter->pin_result_pending = false;
        adapter->observation_pending = false;
        adapter->heartbeat = (companion_u5_s3_link_heartbeat_t){0};
    }
}

bool companion_u5_s3_uart_adapter_recovery_due(companion_u5_s3_uart_adapter_t *adapter,
                                               uint32_t now_ms, bool transport_idle) {
    if (adapter == NULL) {
        return false;
    }
    const uint32_t faults =
        (uint32_t)atomic_load_explicit(&adapter->uart_fault_count, memory_order_acquire);
    if (adapter->cota_delivery_enabled || adapter->cota_pending ||
        (!adapter->cota_quarantined && adapter->cota_length == 0U &&
         faults == adapter->uart_fault_handled_count) ||
        !transport_idle || ring_read_index(adapter) != ring_write_index(adapter)) {
        adapter->recovery_waiting = false;
        return false;
    }
    const uint32_t activity =
        (uint32_t)atomic_load_explicit(&adapter->rx_activity_sequence, memory_order_acquire);
    const uint32_t discontinuity = discontinuity_sequence(adapter);
    const uint32_t elapsed = now_ms - adapter->recovery_since_ms;
    if (!adapter->recovery_waiting || activity != adapter->recovery_activity ||
        discontinuity != adapter->recovery_discontinuity || elapsed > UINT32_MAX / 2U) {
        adapter->recovery_activity = activity;
        adapter->recovery_discontinuity = discontinuity;
        adapter->recovery_since_ms = now_ms;
        adapter->recovery_waiting = true;
        return false;
    }
    if (elapsed < COMPANION_U5_S3_UART_RECOVERY_QUIET_MS) {
        return false;
    }
    adapter->recovery_waiting = false;
    return true;
}

bool companion_u5_s3_uart_adapter_heartbeat(companion_u5_s3_uart_adapter_t *adapter,
                                            companion_u5_s3_link_heartbeat_t *heartbeat) {
    if (adapter == NULL || heartbeat == NULL) {
        return false;
    }
    *heartbeat = adapter->heartbeat;
    if (!adapter->heartbeat.updated) {
        /* The supervisor receives NULL-equivalent input between real frames
         * and therefore evaluates the retained timestamp without treating it
         * as a second sequence observation. */
        heartbeat->present = false;
    }
    adapter->heartbeat.updated = false;
    return true;
}

bool companion_u5_s3_uart_adapter_take_intent(companion_u5_s3_uart_adapter_t *adapter,
                                              uint8_t *intent, size_t intent_capacity,
                                              size_t *intent_length) {
    if (adapter == NULL || intent == NULL || intent_length == NULL ||
        intent_capacity < COMPANION_UART_INTENT_FRAME_SIZE || !adapter->intent_pending) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_UART_INTENT_FRAME_SIZE; ++index) {
        intent[index] = adapter->pending_intent[index];
    }
    *intent_length = COMPANION_UART_INTENT_FRAME_SIZE;
    adapter->intent_pending = false;
    return true;
}

bool companion_u5_s3_uart_adapter_take_movement(companion_u5_s3_uart_adapter_t *adapter,
                                                companion_uart_movement_frame_t *movement) {
    if (adapter == NULL || movement == NULL || !adapter->movement_pending) {
        return false;
    }
    *movement = adapter->pending_movement;
    adapter->movement_pending = false;
    return true;
}

bool companion_u5_s3_uart_adapter_take_assistant_affect(
    companion_u5_s3_uart_adapter_t *adapter, companion_uart_assistant_affect_frame_t *affect,
    uint32_t *received_at_ms) {
    if (adapter == NULL || affect == NULL || received_at_ms == NULL ||
        !adapter->assistant_affect_pending) {
        return false;
    }
    *affect = adapter->pending_assistant_affect;
    *received_at_ms = adapter->pending_assistant_affect_received_at_ms;
    adapter->assistant_affect_pending = false;
    return true;
}

bool companion_u5_assistant_affect_is_fresh(uint32_t received_at_ms, uint32_t now_ms,
                                            uint32_t ttl_ms) {
    return ttl_ms != 0U && ttl_ms <= COMPANION_UART_ASSISTANT_AFFECT_MAX_TTL_MS &&
           (uint32_t)(now_ms - received_at_ms) < ttl_ms;
}

bool companion_u5_s3_uart_adapter_take_observation(companion_u5_s3_uart_adapter_t *adapter,
                                                   companion_observation_frame_t *observation) {
    if (adapter == NULL || observation == NULL || !adapter->observation_pending) {
        return false;
    }
    *observation = adapter->pending_observation;
    adapter->observation_pending = false;
    return true;
}

bool companion_u5_s3_uart_adapter_take_owner(companion_u5_s3_uart_adapter_t *adapter,
                                             companion_uart_owner_provision_frame_t *owner) {
    if (adapter == NULL || owner == NULL || !adapter->owner_pending) {
        return false;
    }
    *owner = adapter->pending_owner;
    adapter->owner_pending = false;
    return true;
}

bool companion_u5_s3_uart_adapter_take_pin_result(companion_u5_s3_uart_adapter_t *adapter,
                                                  companion_uart_pin_result_frame_t *result) {
    if (adapter == NULL || result == NULL || discard_discontinuous_stream(adapter) ||
        !adapter->pin_result_pending) {
        return false;
    }
    *result = adapter->pending_pin_result;
    adapter->pin_result_pending = false;
    return !discard_discontinuous_stream(adapter);
}
