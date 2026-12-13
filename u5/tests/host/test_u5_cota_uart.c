#include "u5_s3_uart_adapter.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t ota[U5_COTA_FRAME_BYTES];
static uint8_t heartbeat[COMPANION_UART_HEARTBEAT_FRAME_SIZE];
static uint8_t movement[COMPANION_UART_MOVEMENT_FRAME_SIZE];
static uint8_t scratch[U5_COTA_MAX_FRAME_BYTES];

static void setup(void) {
    assert(companion_uart_encode_heartbeat(42U, heartbeat, sizeof(heartbeat)) == sizeof(heartbeat));
    const companion_uart_movement_frame_t move = {.sequence = 8U,
                                                  .deadline_ms = 3000U,
                                                  .request_id = 100U,
                                                  .direction = COMPANION_UART_MOVEMENT_BACKWARD,
                                                  .phase_period_ms = 300U,
                                                  .step_height_deg = 25U,
                                                  .stride_deg = 30U};
    assert(companion_uart_encode_movement(&move, movement, sizeof(movement)) == sizeof(movement));
    uint8_t payload[U5_COTA_PAYLOAD_BYTES];
    memset(payload, 0x55, sizeof(payload));
    memcpy(payload + 8U, heartbeat, sizeof(heartbeat));
    memcpy(payload + 40U, movement, sizeof(movement));
    u5_cota_frame_t frame = {.operation = 6U,
                             .transaction = 7U,
                             .session = {1U},
                             .sequence = 1U,
                             .payload_length = sizeof(payload),
                             .payload = payload};
    assert(u5_cota_encode(&frame, ota, sizeof(ota)) == sizeof(ota));
}

static void no_legacy(companion_u5_s3_uart_adapter_t *adapter) {
    companion_u5_s3_link_heartbeat_t beat;
    companion_uart_movement_frame_t move;
    uint8_t intent[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t length = 0;
    assert(companion_u5_s3_uart_adapter_heartbeat(adapter, &beat));
    assert(!beat.present);
    assert(!companion_u5_s3_uart_adapter_take_movement(adapter, &move));
    assert(!companion_u5_s3_uart_adapter_take_intent(adapter, intent, sizeof(intent), &length));
}

static size_t make_empty_v2(uint8_t wire[U5_COTA_MAX_FRAME_BYTES]) {
    const size_t total = U5_COTA_HEADER_BYTES + U5_COTA_V2_TAG_BYTES + 4U;
    memset(wire, 0, total);
    wire[0] = 0xc3U;
    wire[1] = 0x3cU;
    wire[2] = 2U;
    wire[3] = 6U;
    wire[4] = 2U;
    wire[5] = 0U;
    wire[8] = 1U;
    wire[12] = 1U;
    wire[28] = 1U;
    const uint32_t crc = u5_cota_crc32(wire, total - 4U);
    for (unsigned i = 0U; i < 4U; ++i) {
        wire[total - 4U + i] = (uint8_t)(crc >> (8U * i));
    }
    return total;
}

static void test_v2_uart_frame_boundary(void) {
    companion_u5_s3_uart_adapter_t adapter;
    uint8_t v2[U5_COTA_MAX_FRAME_BYTES];
    uint8_t received[U5_COTA_MAX_FRAME_BYTES];
    size_t received_length = 0U;
    const size_t length = make_empty_v2(v2);
    companion_u5_s3_uart_adapter_init(&adapter);
    assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, true));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, v2, length, 1U) == length);
    assert(companion_u5_s3_uart_adapter_take_cota(&adapter, received, sizeof(received),
                                                  &received_length));
    assert(received_length == U5_COTA_HEADER_BYTES + U5_COTA_V2_TAG_BYTES + 4U &&
           memcmp(received, v2, received_length) == 0);
    assert(!adapter.cota_quarantined);
}

static void test_disabled_and_enabled_splits(void) {
    for (unsigned enabled = 0; enabled < 2; ++enabled) {
        for (size_t split = 0; split <= sizeof(ota); ++split) {
            companion_u5_s3_uart_adapter_t adapter;
            companion_u5_s3_uart_adapter_init(&adapter);
            assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, enabled != 0U));
            assert(companion_u5_s3_uart_adapter_receive(&adapter, ota, split, 1U) == split);
            assert(companion_u5_s3_uart_adapter_receive(&adapter, ota + split, sizeof(ota) - split,
                                                        2U) == sizeof(ota) - split);
            no_legacy(&adapter);
            size_t length = 777U;
            assert(companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch),
                                                          &length) == (enabled != 0U));
            if (enabled) {
                assert(length == sizeof(ota) && memcmp(scratch, ota, length) == 0);
                u5_cota_frame_t decoded;
                assert(u5_cota_decode(scratch, length, &decoded));
            } else {
                assert(length == 777U);
            }
            assert(companion_u5_s3_uart_adapter_receive(&adapter, heartbeat, sizeof(heartbeat),
                                                        3U) == sizeof(heartbeat));
            companion_u5_s3_link_heartbeat_t beat;
            assert(companion_u5_s3_uart_adapter_heartbeat(&adapter, &beat) && beat.present);
        }
    }
}

static void test_backpressure(void) {
    companion_u5_s3_uart_adapter_t adapter;
    companion_u5_s3_uart_adapter_init(&adapter);
    assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, true));
    uint8_t joined[U5_COTA_FRAME_BYTES * 2U + sizeof(heartbeat)];
    memcpy(joined, ota, sizeof(ota));
    memcpy(joined + sizeof(ota), ota, sizeof(ota));
    memcpy(joined + 2U * sizeof(ota), heartbeat, sizeof(heartbeat));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, joined, sizeof(joined), 0U) ==
           sizeof(ota));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, heartbeat, sizeof(heartbeat), 0U) == 0U);
    size_t length = 777U;
    assert(
        !companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(ota) - 1U, &length));
    assert(length == 777U && adapter.cota_pending);
    assert(!companion_u5_s3_uart_adapter_enable_cota(&adapter, false));
    assert(companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch), &length));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, joined + sizeof(ota),
                                                sizeof(joined) - sizeof(ota), 1U) == sizeof(ota));
    assert(companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch), &length));
    for (size_t i = 0; i < sizeof(heartbeat); ++i) {
        assert(companion_u5_s3_uart_adapter_irq_push(&adapter, heartbeat[i]));
    }
    assert(!companion_u5_s3_uart_adapter_enable_cota(&adapter, false));
    assert(companion_u5_s3_uart_adapter_drain(&adapter, 2U, sizeof(heartbeat)) ==
           sizeof(heartbeat));
    companion_u5_s3_link_heartbeat_t beat;
    assert(companion_u5_s3_uart_adapter_heartbeat(&adapter, &beat) && beat.present);
}

static void test_irq_ring_delivery(void) {
    companion_u5_s3_uart_adapter_t adapter;
    companion_u5_s3_uart_adapter_init(&adapter);
    assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, true));
    for (size_t i = 0; i < sizeof(ota); ++i) {
        assert(companion_u5_s3_uart_adapter_irq_push(&adapter, ota[i]));
        if ((i % 31U) == 30U) {
            assert(companion_u5_s3_uart_adapter_drain(&adapter, 1U, 31U) == 31U);
        }
    }
    for (size_t i = 0; i < sizeof(heartbeat); ++i) {
        assert(companion_u5_s3_uart_adapter_irq_push(&adapter, heartbeat[i]));
    }
    assert(companion_u5_s3_uart_adapter_drain(&adapter, 2U, 100U) == sizeof(ota) % 31U);
    assert(companion_u5_s3_uart_adapter_drain(&adapter, 3U, 100U) == 0U);
    no_legacy(&adapter);
    size_t length;
    assert(companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch), &length));
    assert(length == sizeof(ota) && memcmp(scratch, ota, length) == 0);
    assert(companion_u5_s3_uart_adapter_drain(&adapter, 4U, 100U) == sizeof(heartbeat));
    companion_u5_s3_link_heartbeat_t beat;
    assert(companion_u5_s3_uart_adapter_heartbeat(&adapter, &beat) && beat.present);
}

static void test_fault_invalidation(void) {
    for (unsigned enabled = 0; enabled < 2; ++enabled) {
        for (size_t split = 4U; split <= sizeof(ota); ++split) {
            companion_u5_s3_uart_adapter_t adapter;
            companion_u5_s3_uart_adapter_init(&adapter);
            assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, enabled != 0U));
            assert(companion_u5_s3_uart_adapter_receive(&adapter, ota, split, 0U) == split);
            companion_u5_s3_uart_adapter_irq_fault(&adapter);
            size_t length = 777U;
            assert(!companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch),
                                                           &length));
            assert(length == 777U);
            assert(companion_u5_s3_uart_adapter_drain(&adapter, 1U, 100U) == 0U);
            assert(companion_u5_s3_uart_adapter_receive(&adapter, ota + split, sizeof(ota) - split,
                                                        2U) == sizeof(ota) - split);
            no_legacy(&adapter);
            const uint32_t previous = (uint32_t)adapter.rx_discontinuity_sequence;
            companion_u5_s3_uart_adapter_reset_receive(&adapter);
            assert((uint32_t)adapter.rx_discontinuity_sequence == previous + 1U);
            assert(!adapter.cota_quarantined);
        }
    }
    companion_u5_s3_uart_adapter_t adapter;
    companion_u5_s3_uart_adapter_init(&adapter);
    assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, true));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, ota, sizeof(ota), 0U) == sizeof(ota));
    for (size_t i = 0; i < COMPANION_U5_S3_UART_RX_RING_CAPACITY - 1U; ++i) {
        assert(companion_u5_s3_uart_adapter_irq_push(&adapter, 0x55));
    }
    assert(!companion_u5_s3_uart_adapter_irq_push(&adapter, 0x55));
    size_t length = 777U;
    assert(!companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch), &length));
    assert(adapter.cota_quarantined && !adapter.cota_pending);
}

static void test_bad_envelopes_and_quarantine(void) {
    for (unsigned enabled = 0; enabled < 2; ++enabled) {
        companion_u5_s3_uart_adapter_t adapter;
        companion_u5_s3_uart_adapter_init(&adapter);
        assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, enabled != 0U));
        uint8_t corrupt[sizeof(ota)];
        memcpy(corrupt, ota, sizeof(corrupt));
        corrupt[sizeof(corrupt) - 1U] ^= 1U;
        assert(companion_u5_s3_uart_adapter_receive(&adapter, corrupt, sizeof(corrupt), 0U) ==
               sizeof(corrupt));
        no_legacy(&adapter);
        size_t length;
        assert(
            !companion_u5_s3_uart_adapter_take_cota(&adapter, scratch, sizeof(scratch), &length));
        assert(adapter.cota_quarantined);
        companion_u5_s3_uart_adapter_reset_receive(&adapter);
        corrupt[7] = 0xffU;
        assert(companion_u5_s3_uart_adapter_receive(&adapter, corrupt, sizeof(corrupt), 0U) ==
               sizeof(corrupt));
        assert(adapter.cota_quarantined);
        assert(!companion_u5_s3_uart_adapter_enable_cota(&adapter, true));
        assert(companion_u5_s3_uart_adapter_receive(&adapter, heartbeat, sizeof(heartbeat), 0U) ==
               sizeof(heartbeat));
        no_legacy(&adapter);
        companion_u5_s3_uart_adapter_reset_receive(&adapter);
        memcpy(corrupt, ota, sizeof(corrupt));
        corrupt[2] = 2U;
        assert(companion_u5_s3_uart_adapter_receive(&adapter, corrupt, sizeof(corrupt), 0U) ==
               sizeof(corrupt));
        assert(!adapter.cota_quarantined && !adapter.cota_pending &&
               adapter.cota_length == sizeof(corrupt));
        no_legacy(&adapter);
    }
}

static void test_truncated_legacy_before_ota(void) {
    companion_u5_s3_uart_adapter_t adapter;
    companion_u5_s3_uart_adapter_init(&adapter);
    const uint8_t observation_header[] = {0xc3U, 0x3cU, 1U, COMPANION_OBSERVATION_FRAME_TYPE};
    assert(companion_u5_s3_uart_adapter_receive(&adapter, observation_header,
                                                sizeof(observation_header),
                                                0U) == sizeof(observation_header));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, ota, sizeof(ota), 1U) == sizeof(ota));
    no_legacy(&adapter);
    assert(adapter.cota_quarantined);
    companion_u5_s3_uart_adapter_reset_receive(&adapter);
    assert(companion_u5_s3_uart_adapter_receive(&adapter, heartbeat, sizeof(heartbeat), 2U) ==
           sizeof(heartbeat));
    companion_u5_s3_link_heartbeat_t beat;
    assert(companion_u5_s3_uart_adapter_heartbeat(&adapter, &beat) && beat.present);
    assert(companion_u5_s3_uart_adapter_receive(NULL, ota, sizeof(ota), 0U) == 0U);
    assert(companion_u5_s3_uart_adapter_receive(&adapter, NULL, 1U, 0U) == 0U);
    assert(!companion_u5_s3_uart_adapter_enable_cota(NULL, true));
    companion_u5_s3_uart_adapter_reset_receive(NULL);
}

static void test_corrupted_lengths(void) {
    uint8_t corrupt[sizeof(ota)];
    for (unsigned enabled = 0; enabled < 2U; ++enabled) {
        for (size_t payload_length = 0; payload_length < U5_COTA_PAYLOAD_BYTES; ++payload_length) {
            companion_u5_s3_uart_adapter_t adapter;
            companion_u5_s3_uart_adapter_init(&adapter);
            assert(companion_u5_s3_uart_adapter_enable_cota(&adapter, enabled != 0U));
            memcpy(corrupt, ota, sizeof(corrupt));
            corrupt[6] = (uint8_t)payload_length;
            corrupt[7] = (uint8_t)(payload_length >> 8U);
            assert(companion_u5_s3_uart_adapter_receive(&adapter, corrupt, sizeof(corrupt), 0U) ==
                   sizeof(corrupt));
            no_legacy(&adapter);
            assert(adapter.cota_quarantined && !adapter.cota_pending);
        }
    }
}

static void test_valid_observation_with_cota_bytes(void) {
    companion_u5_s3_uart_adapter_t adapter;
    companion_u5_s3_uart_adapter_init(&adapter);
    companion_observation_frame_t observation = {.sequence = 9U,
                                                 .event_id = 88U,
                                                 .observed_at_ms = 1000U,
                                                 .ttl_ms = 500U,
                                                 .confidence = 900U,
                                                 .source = COMPANION_OBSERVATION_SOURCE_CAMERA,
                                                 .kind = COMPANION_OBSERVATION_KIND_VISION_AFFECT,
                                                 .privacy =
                                                     COMPANION_OBSERVATION_PRIVACY_AUTHORIZED,
                                                 .valence = 250,
                                                 .arousal = 500U};
    memcpy(observation.candidate_profile, ota, 4U);
    memcpy(observation.candidate_profile + 4U, heartbeat, sizeof(heartbeat));
    uint8_t wire[COMPANION_OBSERVATION_FRAME_SIZE];
    assert(companion_observation_encode(&observation, wire, sizeof(wire)) == sizeof(wire));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, wire, sizeof(wire), 1000U) ==
           sizeof(wire));
    companion_observation_frame_t result;
    assert(companion_u5_s3_uart_adapter_take_observation(&adapter, &result));
    assert(memcmp(result.candidate_profile, observation.candidate_profile,
                  sizeof(result.candidate_profile)) == 0);
    assert(!adapter.cota_quarantined);
    no_legacy(&adapter);
    for (size_t prefix = 4U; prefix < sizeof(wire); ++prefix) {
        companion_u5_s3_uart_adapter_init(&adapter);
        /* Plain partial observation before the next OTA frame. */
        uint8_t partial[sizeof(wire)];
        memcpy(partial, wire, sizeof(partial));
        memset(partial + 4U, 0x55, sizeof(partial) - 4U);
        assert(companion_u5_s3_uart_adapter_receive(&adapter, partial, prefix, 0U) == prefix);
        assert(companion_u5_s3_uart_adapter_receive(&adapter, ota, sizeof(ota), 1U) == sizeof(ota));
        no_legacy(&adapter);
    }
}

static void test_recovery_quiet_window(void) {
    companion_u5_s3_uart_adapter_t adapter;
    companion_u5_s3_uart_adapter_init(&adapter);
    assert(!companion_u5_s3_uart_adapter_recovery_due(NULL, 0U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 0U, true));
    assert(companion_u5_s3_uart_adapter_receive(&adapter, ota, 20U, 0U) == 20U);
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 100U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 349U, true));
    assert(companion_u5_s3_uart_adapter_recovery_due(&adapter, 350U, true));
    assert(adapter.cota_length == 20U);
    /* A failed target stop must not permit a busy retry loop. */
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 351U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 600U, true));
    assert(companion_u5_s3_uart_adapter_recovery_due(&adapter, 601U, true));
    companion_u5_s3_uart_adapter_reset_receive(&adapter);
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 900U, true));

    adapter.cota_quarantined = true;
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1000U, true));
    assert(companion_u5_s3_uart_adapter_irq_push(&adapter, 0x55U));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1300U, true));
    assert(companion_u5_s3_uart_adapter_drain(&adapter, 1300U, 8U) == 1U);
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1300U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1550U, false));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1551U, true));
    companion_u5_s3_uart_adapter_irq_fault(&adapter);
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1801U, true));
    assert(companion_u5_s3_uart_adapter_recovery_due(&adapter, 2051U, true));

    /* Backward time resets; ordinary unsigned wrap remains supported. */
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 2000U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1900U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 2149U, true));
    assert(companion_u5_s3_uart_adapter_recovery_due(&adapter, 2150U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, UINT32_MAX - 100U, true));
    assert(companion_u5_s3_uart_adapter_recovery_due(&adapter, 149U, true));

    adapter.cota_delivery_enabled = true;
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 1000U, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 2000U, true));
    adapter.cota_delivery_enabled = false;
    adapter.cota_pending = true;
    assert(!companion_u5_s3_uart_adapter_recovery_due(&adapter, 3000U, true));
    adapter.intent_pending = true;
    adapter.movement_pending = true;
    adapter.observation_pending = true;
    adapter.heartbeat.present = true;
    adapter.heartbeat.updated = true;
    const uint32_t generation = (uint32_t)adapter.rx_discontinuity_sequence;
    companion_u5_s3_uart_adapter_reset_receive(&adapter);
    assert((uint32_t)adapter.rx_discontinuity_sequence == generation + 1U);
    assert(!adapter.cota_pending && !adapter.cota_quarantined);
    assert(!adapter.intent_pending && !adapter.movement_pending && !adapter.observation_pending);
    assert(!adapter.heartbeat.present && !adapter.heartbeat.updated);
    assert(companion_u5_s3_uart_adapter_receive(&adapter, heartbeat, sizeof(heartbeat), 4000U) ==
           sizeof(heartbeat));
    companion_u5_s3_link_heartbeat_t beat;
    assert(companion_u5_s3_uart_adapter_heartbeat(&adapter, &beat) && beat.present);
}

int main(void) {
    setup();
    test_disabled_and_enabled_splits();
    test_backpressure();
    test_v2_uart_frame_boundary();
    test_irq_ring_delivery();
    test_fault_invalidation();
    test_bad_envelopes_and_quarantine();
    test_truncated_legacy_before_ota();
    test_corrupted_lengths();
    test_valid_observation_with_cota_bytes();
    test_recovery_quiet_window();
    puts("U5 COTA UART: 9 groups passed (isolation, splits, backpressure, IRQ, discontinuity, "
         "quarantine).");
    return 0;
}
