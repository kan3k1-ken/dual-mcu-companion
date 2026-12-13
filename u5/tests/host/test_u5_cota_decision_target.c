#include "u5_cota_decision_target.h"
#include "u5_ota_image_confirmation_target.h"
#include "u5_cota_pair_auth.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

typedef struct {
    companion_u5_s3_uart_adapter_t uart;
    companion_cota_runtime_t runtime;
    companion_u5_cota_decision_target_t target;
    companion_u5_cota_admission_storage_t storage;
    companion_u5_cota_snapshot_t local;
    companion_u5_cota_snapshot_t peer;
    uint8_t records[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT]
                   [COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t image_ok[COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];
    uint8_t trailer_magic[COMPANION_U5_OTA_TRAILER_MAGIC_BYTES];
    uint8_t sent[U5_COTA_FRAME_BYTES];
    size_t sent_length;
    unsigned reads;
    unsigned programs;
    unsigned image_programs;
    unsigned resets;
    unsigned rollback_reads;
    uint32_t healthy_mask;
    bool image_program_fail_after_write;
    bool image_readback_fail_after_write;
    bool physical;
    bool release;
    bool no_swap_and_safe;
    bool receive_during_reset_check;
    bool tx_during_reset_check;
} fixture_t;

static fixture_t *g_fixture;

static const uint8_t g_mcuboot_magic[COMPANION_U5_OTA_TRAILER_MAGIC_BYTES] = {
    0x10U, 0x00U, 0x2dU, 0xe1U, 0x5dU, 0x29U, 0x41U, 0x0bU,
    0x8dU, 0x77U, 0x67U, 0x9cU, 0x11U, 0x0fU, 0x1fU, 0x8aU,
};

static void put32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static bool storage_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT || record == NULL ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    memcpy(record, fixture->records[slot], size);
    ++fixture->reads;
    return true;
}

static bool storage_erase(void *context, uint8_t slot) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT) {
        return false;
    }
    memset(fixture->records[slot], 0xff, sizeof(fixture->records[slot]));
    return true;
}

static bool storage_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    fixture_t *fixture = context;
    if (fixture == NULL || slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT || record == NULL ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    memcpy(fixture->records[slot], record, size);
    ++fixture->programs;
    return true;
}

static bool image_read(void *context, uint32_t address, void *data, size_t size) {
    fixture_t *fixture = context;
    if (fixture == NULL || data == NULL) {
        return false;
    }
    if (address == COMPANION_U5_OTA_TRAILER_MAGIC_ADDRESS &&
        size == COMPANION_U5_OTA_TRAILER_MAGIC_BYTES) {
        memcpy(data, fixture->trailer_magic, size);
        return true;
    }
    if (address == COMPANION_U5_OTA_IMAGE_OK_ADDRESS &&
        size == COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) {
        if (fixture->image_programs != 0U && fixture->image_readback_fail_after_write) {
            return false;
        }
        memcpy(data, fixture->image_ok, size);
        return true;
    }
    return false;
}

static bool image_program(void *context, uint32_t address, const void *data, size_t size) {
    fixture_t *fixture = context;
    if (fixture == NULL || data == NULL || address != COMPANION_U5_OTA_IMAGE_OK_ADDRESS ||
        size != COMPANION_U5_OTA_FLASH_PROGRAM_BYTES ||
        ((uintptr_t)data % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) != 0U) {
        return false;
    }
    memcpy(fixture->image_ok, data, size);
    ++fixture->image_programs;
    return !fixture->image_program_fail_after_write;
}

bool companion_u5_ota_image_confirmation_target_init(
    companion_u5_ota_image_confirmation_t *confirmation) {
    if (confirmation == NULL || g_fixture == NULL) {
        return false;
    }
    *confirmation = (companion_u5_ota_image_confirmation_t){
        .read = image_read,
        .program = image_program,
        .context = g_fixture,
        .primary_build_enabled = true,
    };
    return true;
}

static companion_cota_rng_result_t random_word(void *context, uint32_t *word) {
    (void)context;
    if (word == NULL) {
        return COMPANION_COTA_RNG_FAILED;
    }
    *word = UINT32_C(0x75849263);
    return COMPANION_COTA_RNG_WORD;
}

static bool start_tx(void *context, const uint8_t *wire, size_t length) {
    fixture_t *fixture = context;
    if (fixture == NULL || wire == NULL || length > sizeof(fixture->sent)) {
        return false;
    }
    memcpy(fixture->sent, wire, length);
    fixture->sent_length = length;
    return true;
}

static bool read_local_snapshot(void *context, uint32_t transaction, uint32_t now_ms,
                                companion_u5_cota_snapshot_t *snapshot) {
    fixture_t *fixture = context;
    if (fixture == NULL || transaction != 7U || now_ms == 0U || snapshot == NULL) {
        return false;
    }
    *snapshot = fixture->local;
    snapshot->observed_timestamp_ms = now_ms;
    return true;
}

static bool read_local_health(void *context, uint32_t transaction, uint32_t now_ms,
                              uint32_t matched_received_at_ms, companion_u5_cota_health_t *health) {
    fixture_t *fixture = context;
    if (fixture == NULL || transaction != 7U || health == NULL || now_ms == 0U ||
        matched_received_at_ms == 0U || (int32_t)(now_ms - matched_received_at_ms) < 0 ||
        now_ms - matched_received_at_ms > COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS) {
        return false;
    }
    memset(health, 0, sizeof(*health));
    health->valid_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK;
    health->healthy_mask = fixture->healthy_mask;
    health->observed_at_ms = now_ms;
    health->security_counter = fixture->local.security_counter;
    health->rollback_floor = fixture->local.rollback_floor;
    memcpy(health->package_sha256, fixture->local.active_package_sha256,
           sizeof(health->package_sha256));
    memcpy(health->image_sha256, fixture->local.image_sha256, sizeof(health->image_sha256));
    return true;
}

static bool read_binding(void *context, uint32_t transaction, uint32_t now_ms, bool *physical,
                         bool *release) {
    fixture_t *fixture = context;
    if (fixture == NULL || transaction != 7U || now_ms == 0U || physical == NULL ||
        release == NULL) {
        return false;
    }
    *physical = fixture->physical;
    *release = fixture->release;
    return true;
}

static void setup(fixture_t *fixture, bool bind_security) {
    static const size_t hashes[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    companion_u5_cota_admission_state_t selected = {0};
    companion_u5_cota_decision_target_config_t config;
    memset(fixture, 0, sizeof(*fixture));
    memset(fixture->records, 0xff, sizeof(fixture->records));
    memset(fixture->image_ok, UINT8_MAX, sizeof(fixture->image_ok));
    memcpy(fixture->trailer_magic, g_mcuboot_magic, sizeof(fixture->trailer_magic));
    fixture->healthy_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK;
    g_fixture = fixture;
    fixture->storage = (companion_u5_cota_admission_storage_t){.context = fixture,
                                                               .read = storage_read,
                                                               .erase = storage_erase,
                                                               .program = storage_program};
    memcpy(fixture->body, "CJD1", 4U);
    put32(fixture->body + 4U, 7U);
    put32(fixture->body + 8U, 9000U);
    put32(fixture->body + 76U, 3U);
    for (size_t index = 0U; index < sizeof(hashes) / sizeof(hashes[0]); ++index) {
        memset(fixture->body + hashes[index], (int)(index + 1U), 32U);
    }
    for (size_t index = 0U; index < 2U; ++index) {
        put32(fixture->body + 240U + index * 4U, 5U);
        put32(fixture->body + 248U + index * 4U, 5U);
        put32(fixture->body + 256U + index * 4U, 6U + (uint32_t)index);
    }
    assert(companion_u5_cota_admission_write_with_baseline(&fixture->storage, fixture->body, 0xffU,
                                                           &selected));
    assert(fixture->programs == 1U);
    fixture->local.flags =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE | COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    fixture->local.candidate_running = true;
    fixture->local.trial_attempts = 1U;
    fixture->local.security_counter = 6U;
    fixture->local.rollback_floor = 5U;
    fixture->local.trust_epoch = 3U;
    fixture->local.active_transaction = 7U;
    fixture->local.observed_timestamp_ms = 1U;
    memcpy(fixture->local.image_sha256, fixture->body + 176U, 32U);
    memcpy(fixture->local.trust_sha256, fixture->body + 80U, 32U);
    memcpy(fixture->local.active_package_sha256, fixture->body + 12U, 32U);
    memcpy(fixture->local.hardware, "STM32U575", sizeof("STM32U575"));
    memcpy(fixture->local.version, "u5-candidate", sizeof("u5-candidate"));
    fixture->peer = fixture->local;
    fixture->peer.security_counter = 7U;
    memcpy(fixture->peer.image_sha256, fixture->body + 208U, 32U);
    memcpy(fixture->peer.hardware, "ESP32-S3-N16R8", sizeof("ESP32-S3-N16R8"));
    memcpy(fixture->peer.version, "s3-candidate", sizeof("s3-candidate"));
    assert(companion_u5_cota_snapshot_validate(&fixture->local));
    assert(companion_u5_cota_snapshot_validate(&fixture->peer));
    fixture->physical = true;
    fixture->release = true;
    companion_u5_s3_uart_adapter_init(&fixture->uart);
    assert(companion_cota_runtime_init(&fixture->runtime, &fixture->uart, random_word, start_tx,
                                       fixture));
    config = (companion_u5_cota_decision_target_config_t){
        .runtime = &fixture->runtime,
        .storage = &fixture->storage,
        .read_local_snapshot = read_local_snapshot,
        .local_snapshot_context = fixture,
        .read_local_health = read_local_health,
        .local_health_context = fixture,
        .read_binding = bind_security ? read_binding : NULL,
        .binding_context = fixture,
    };
    assert(companion_u5_cota_decision_target_init(&fixture->target, &config));
}

static bool authorize_decision(void *context, const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                               const companion_u5_cota_admission_state_t *current) {
    (void)context;
    return body != NULL && current != NULL && current->initialized &&
           current->peripheral_baseline_valid;
}

static void persist_decision(fixture_t *fixture) {
    companion_u5_cota_admission_state_t selected = {0};
    uint8_t digest[32];
    assert(companion_u5_cota_admission_write_decision(&fixture->storage, fixture->body,
                                                      authorize_decision, NULL, &selected));
    assert(companion_u5_cota_admission_load(&fixture->storage, &selected) ==
           COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    assert(selected.decision_present);
    assert(companion_u5_cota_decision_id(fixture->body, digest));
    fixture->local.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memcpy(fixture->local.durable_decision_sha256, digest, sizeof(digest));
}

static void prepare_confirmed_peer(fixture_t *fixture) {
    uint8_t digest[32];
    assert(companion_u5_cota_decision_id(fixture->body, digest));
    fixture->peer.flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                          COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                          COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                          COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    fixture->peer.candidate_running = false;
    fixture->peer.trial_attempts = 0U;
    fixture->peer.security_counter = 7U;
    fixture->peer.rollback_floor = 5U;
    fixture->peer.active_transaction = 0U;
    memset(fixture->peer.active_package_sha256, 0, sizeof(fixture->peer.active_package_sha256));
    memcpy(fixture->peer.image_sha256, fixture->body + 208U, 32U);
    memcpy(fixture->peer.durable_decision_sha256, digest, sizeof(digest));
    memcpy(fixture->peer.hardware, "ESP32-S3-N16R8", sizeof("ESP32-S3-N16R8"));
    memcpy(fixture->peer.version, "s3-confirmed", sizeof("s3-confirmed"));
    assert(companion_u5_cota_snapshot_validate(&fixture->peer));
}

static void inject(fixture_t *fixture, const uint8_t *wire, size_t length) {
    assert(companion_u5_s3_uart_adapter_dma_push(&fixture->uart, wire, length) == length);
}

static void poll(fixture_t *fixture, uint32_t now_ms) {
    companion_cota_runtime_poll(&fixture->runtime, now_ms);
    assert(companion_u5_cota_decision_target_step(&fixture->target, now_ms));
    if (fixture->runtime.tx_active) {
        companion_cota_runtime_tx_complete(&fixture->runtime);
    }
}

static void handshake(fixture_t *fixture) {
    uint8_t payload[17] = {2U};
    uint8_t wire[U5_COTA_FRAME_BYTES];
    memset(payload + 1U, 0x53, 16U);
    const u5_cota_frame_t hello = {
        .operation = 1U, .sequence = 1U, .payload = payload, .payload_length = sizeof(payload)};
    const size_t length = u5_cota_encode(&hello, wire, sizeof(wire));
    assert(length != 0U);
    inject(fixture, wire, length);
    companion_cota_runtime_poll(&fixture->runtime, 1U);
    companion_cota_runtime_poll(&fixture->runtime, 2U);
    assert(fixture->runtime.owner.state == U5_COTA_OWNER_ACTIVE);
    assert(fixture->runtime.tx_active);
    companion_cota_runtime_tx_complete(&fixture->runtime);
    companion_cota_runtime_poll(&fixture->runtime, 3U);
}

static void authenticated_handshake(fixture_t *fixture) {
    u5_cota_session_owner_t *owner = &fixture->runtime.owner;
    owner->pair_record_bound = true;
    handshake(fixture);
    /* The runtime suite drives CPA/CPC; this fixture starts at its agreed keys. */
    memset(owner->authenticated_session, 0x51, sizeof(owner->authenticated_session));
    memset(owner->key_s3_to_u5, 0x61, sizeof(owner->key_s3_to_u5));
    memset(owner->key_u5_to_s3, 0x71, sizeof(owner->key_u5_to_s3));
    owner->pair_authenticated = true;
    assert(u5_cota_tx_init_auth(&owner->outgoing, owner->authenticated_session, owner->key_s3_to_u5,
                                owner->key_u5_to_s3));
    assert(u5_cota_request_init_auth(&owner->incoming, owner->authenticated_session,
                                     owner->key_s3_to_u5, owner->key_u5_to_s3));
}

static void exchange_snapshot_result(fixture_t *fixture, uint32_t started_at_ms, bool accepted) {
    uint8_t payload[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES];
    u5_cota_frame_t request;
    size_t payload_length = 0U;
    size_t length;
    fixture->peer.observed_timestamp_ms = started_at_ms;
    poll(fixture, started_at_ms);
    assert(fixture->runtime.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT);
    poll(fixture, started_at_ms + 1U);
    poll(fixture, started_at_ms + 2U);
    u5_cota_session_owner_t *owner = &fixture->runtime.owner;
    u5_cota_auth_frame_t auth = {0};
    if (owner->pair_authenticated) {
        assert(u5_cota_auth_decode(fixture->sent, fixture->sent_length, owner->key_u5_to_s3,
                                   U5_COTA_AUTH_U5_TO_S3, owner->authenticated_session, &auth));
        request = (u5_cota_frame_t){.operation = auth.operation,
                                    .flags = auth.flags,
                                    .transaction = auth.transaction,
                                    .sequence = auth.sequence};
    } else {
        assert(u5_cota_decode(fixture->sent, fixture->sent_length, &request));
    }
    assert(request.operation == 2U && request.flags == 0U && request.transaction == 7U);
    assert(companion_u5_cota_snapshot_encode(&fixture->peer, payload, sizeof(payload),
                                             &payload_length));
    request.flags = 1U;
    request.payload = payload;
    request.payload_length = payload_length;
    if (owner->pair_authenticated) {
        auth.flags = 1U;
        auth.payload = payload;
        auth.payload_length = payload_length;
        length = u5_cota_auth_encode(&auth, owner->key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5, wire,
                                     sizeof(wire));
    } else {
        length = u5_cota_encode(&request, wire, sizeof(wire));
    }
    assert(length != 0U);
    inject(fixture, wire, length);
    poll(fixture, started_at_ms + 3U);
    poll(fixture, started_at_ms + 4U);
    if (accepted) {
        assert(fixture->target.peer_valid && fixture->target.peer_sequence == request.sequence &&
               fixture->target.peer_received_at_ms == started_at_ms + 4U);
    } else {
        assert(fixture->runtime.recovery && !fixture->target.peer_valid);
    }
}

static void exchange_snapshot(fixture_t *fixture, uint32_t started_at_ms) {
    exchange_snapshot_result(fixture, started_at_ms, true);
}

static u5_cota_frame_t decide(fixture_t *fixture, uint32_t at_ms, uint32_t sequence) {
    uint8_t wire[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t response;
    u5_cota_frame_t request = {.operation = 10U,
                               .transaction = 7U,
                               .sequence = sequence,
                               .payload = fixture->body,
                               .payload_length = sizeof(fixture->body)};
    size_t length;
    memcpy(request.session, fixture->runtime.owner.hello.session, sizeof(request.session));
    length = u5_cota_encode(&request, wire, sizeof(wire));
    assert(length != 0U);
    inject(fixture, wire, length);
    poll(fixture, at_ms);
    poll(fixture, at_ms + 1U);
    assert(u5_cota_decode(fixture->runtime.owner.incoming.response,
                          fixture->runtime.owner.incoming.response_length, &response));
    poll(fixture, at_ms + 2U);
    poll(fixture, at_ms + 3U);
    return response;
}

static void test_unprovisioned_development_image_stays_closed(void) {
    fixture_t fixture;
    u5_cota_frame_t response;
    setup(&fixture, false);
    handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(!fixture.target.authorizer.active);
    response = decide(&fixture, 20U, 1U);
    assert(response.flags == 3U && response.payload_length == 2U && response.payload[0] == 4U);
    assert(fixture.programs == 1U && !fixture.target.authorizer.active);
}

static void test_first_decide_then_later_durable_snapshot(void) {
    fixture_t fixture;
    u5_cota_frame_t response;
    companion_u5_cota_admission_state_t selected = {0};
    setup(&fixture, true);
    handshake(&fixture);
    for (uint32_t index = 0U; index <= 120U; ++index) {
        exchange_snapshot(&fixture, 10U + index * 500U);
    }
    assert(fixture.target.authorizer.active &&
           fixture.target.authorizer.last_healthy_ms - fixture.target.authorizer.healthy_since_ms >=
               COMPANION_U5_COTA_DECISION_HEALTH_WINDOW_MS);
    response = decide(&fixture, 60020U, 1U);
    assert(response.flags == 3U && response.payload_length == 2U && response.payload[0] == 4U);
    assert(fixture.target.authorizer.decide_requested && fixture.programs == 1U);
    fixture.peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    memcpy(fixture.peer.durable_decision_sha256, fixture.target.authorizer.decision_sha256, 32U);
    exchange_snapshot(&fixture, 61010U);
    assert(fixture.target.authorizer.peer_decision_proven);
    response = decide(&fixture, 61020U, 2U);
    assert(response.flags == 1U && response.payload_length == COMPANION_COTA_DECISION_ID_BYTES &&
           memcmp(response.payload, fixture.target.authorizer.decision_sha256,
                  COMPANION_COTA_DECISION_ID_BYTES) == 0);
    assert(fixture.programs == 2U &&
           companion_u5_cota_admission_load(&fixture.storage, &selected) ==
               COMPANION_U5_COTA_ADMISSION_LOAD_VALID &&
           selected.decision_present);
}

static void test_replay_does_not_refresh_and_link_loss_revokes(void) {
    fixture_t fixture;
    uint8_t reply[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t request;
    size_t length = 0U;
    uint32_t received_at_ms;
    setup(&fixture, true);
    handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    received_at_ms = fixture.target.peer_received_at_ms;
    assert(u5_cota_decode(fixture.sent, fixture.sent_length, &request));
    assert(companion_u5_cota_snapshot_encode(&fixture.peer, fixture.target.peer_wire,
                                             sizeof(fixture.target.peer_wire), &length));
    request.flags = 1U;
    request.payload = fixture.target.peer_wire;
    request.payload_length = length;
    length = u5_cota_encode(&request, reply, sizeof(reply));
    inject(&fixture, reply, length);
    poll(&fixture, 20U);
    poll(&fixture, 21U);
    assert(fixture.target.peer_received_at_ms == received_at_ms);
    companion_u5_s3_uart_adapter_irq_fault(&fixture.uart);
    companion_cota_runtime_poll(&fixture.runtime, 22U);
    assert(companion_u5_cota_decision_target_step(&fixture.target, 22U));
    assert(fixture.runtime.recovery && !fixture.target.peer_valid &&
           !fixture.target.authorizer.active);
}

static void test_empty_admission_is_quiet_and_throttled(void) {
    fixture_t fixture;
    unsigned reads;
    setup(&fixture, true);
    memset(fixture.records, 0xff, sizeof(fixture.records));
    handshake(&fixture);
    poll(&fixture, 10U);
    reads = fixture.reads;
    for (uint32_t now_ms = 30U; now_ms < 510U; now_ms += 20U) {
        poll(&fixture, now_ms);
    }
    assert(fixture.reads == reads && !fixture.target.peer_valid &&
           fixture.runtime.owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE);
    poll(&fixture, 510U);
    assert(fixture.reads == reads + COMPANION_U5_COTA_ADMISSION_SLOT_COUNT);
}

static void test_invalid_peer_payload_revokes_session_without_durable_write(void) {
    fixture_t fixture;
    uint8_t wire[U5_COTA_FRAME_BYTES];
    uint8_t payload[COMPANION_U5_COTA_SNAPSHOT_BYTES] = {0};
    u5_cota_frame_t request;
    size_t length;
    setup(&fixture, true);
    handshake(&fixture);
    poll(&fixture, 10U);
    poll(&fixture, 11U);
    poll(&fixture, 12U);
    assert(u5_cota_decode(fixture.sent, fixture.sent_length, &request));
    request.flags = 1U;
    request.payload = payload;
    request.payload_length = sizeof(payload);
    length = u5_cota_encode(&request, wire, sizeof(wire));
    inject(&fixture, wire, length);
    poll(&fixture, 13U);
    poll(&fixture, 14U);
    assert(fixture.runtime.recovery && !fixture.target.peer_valid && fixture.programs == 1U);
}

static void test_exact_confirmed_peer_snapshot_confirms_candidate(void) {
    fixture_t fixture;
    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.target.image_confirmation_complete &&
           !fixture.target.image_confirmation_faulted);
    assert(fixture.image_programs == 1U && fixture.image_ok[0] == 1U);
}

static void prepare_active_confirmed_peer(fixture_t *fixture) {
    prepare_confirmed_peer(fixture);
    fixture->peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE;
    fixture->peer.active_transaction = 7U;
    memcpy(fixture->peer.active_package_sha256, fixture->body + 12U, 32U);
}

static void test_confirm_recovery_peer_still_owns_its_transaction(void) {
    fixture_t fixture;
    for (unsigned variant = 0U; variant < 8U; ++variant) {
        setup(&fixture, true);
        persist_decision(&fixture);
        prepare_active_confirmed_peer(&fixture);
        if (variant == 1U) {
            fixture.peer.active_transaction++;
        } else if (variant == 2U) {
            fixture.peer.active_package_sha256[0] ^= 1U;
        } else if (variant == 3U) {
            fixture.peer.rollback_floor = fixture.peer.security_counter;
        } else if (variant == 4U) {
            fixture.peer.trust_sha256[0] ^= 1U;
        } else if (variant == 5U) {
            fixture.peer.trust_epoch++;
        } else if (variant == 6U) {
            fixture.peer.security_counter++;
        }
        if (variant == 7U)
            handshake(&fixture);
        else
            authenticated_handshake(&fixture);
        exchange_snapshot_result(&fixture, 10U, variant != 1U);
        assert(fixture.target.image_confirmation_complete == (variant == 0U));
        assert(fixture.image_programs == (variant == 0U ? 1U : 0U));
    }
}

static void test_confirmation_rejects_missing_or_mismatched_evidence(void) {
    fixture_t fixture;
    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.peer.durable_decision_sha256[0] ^= 0x80U;
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.image_programs == 0U);

    setup(&fixture, true);
    prepare_confirmed_peer(&fixture);
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.image_programs == 0U);

    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.peer.image_sha256[0] ^= 0x01U;
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.image_programs == 0U);
}

static void test_confirmation_requires_bound_power_and_motion_facts(void) {
    fixture_t fixture;
    setup(&fixture, false);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.image_programs == 0U);

    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.healthy_mask &= ~(COMPANION_COTA_USB_BOARD_ONLY ? COMPANION_U5_COTA_HEALTH_UI
                                                            : COMPANION_U5_COTA_HEALTH_POWER);
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.image_programs == 0U);

    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.healthy_mask &= ~(COMPANION_COTA_USB_BOARD_ONLY ? COMPANION_U5_COTA_HEALTH_LINK
                                                            : COMPANION_U5_COTA_HEALTH_MOTION);
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.image_programs == 0U);
}

static void test_confirmation_rejects_previous_snapshot_sequence(void) {
    fixture_t fixture;
    uint8_t payload[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    uint8_t wire[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t old_request;
    size_t payload_length = 0U;
    size_t length;
    setup(&fixture, true);
    handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(u5_cota_decode(fixture.sent, fixture.sent_length, &old_request));
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.peer.observed_timestamp_ms = 510U;
    poll(&fixture, 510U);
    poll(&fixture, 511U);
    poll(&fixture, 512U);
    assert(fixture.runtime.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT);
    assert(companion_u5_cota_snapshot_encode(&fixture.peer, payload, sizeof(payload),
                                             &payload_length));
    old_request.flags = 1U;
    old_request.payload = payload;
    old_request.payload_length = payload_length;
    length = u5_cota_encode(&old_request, wire, sizeof(wire));
    assert(length != 0U);
    inject(&fixture, wire, length);
    poll(&fixture, 513U);
    poll(&fixture, 514U);
    assert(fixture.runtime.recovery && fixture.image_programs == 0U);
}

static void test_uncertain_confirmation_is_not_retried_until_reset(void) {
    fixture_t fixture;
    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.image_readback_fail_after_write = true;
    authenticated_handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    assert(fixture.target.image_confirmation_attempted &&
           fixture.target.image_confirmation_faulted);
    assert(fixture.image_programs == 1U);
    fixture.image_readback_fail_after_write = false;
    exchange_snapshot(&fixture, 510U);
    assert(fixture.image_programs == 1U && !fixture.target.floor_reset_attempted);
}

static bool confirmed_reset_ready(void *context) {
    fixture_t *fixture = context;
    if (fixture->receive_during_reset_check) {
        atomic_fetch_add(&fixture->uart.rx_activity_sequence, 1U);
    }
    if (fixture->tx_during_reset_check) {
        assert(!fixture->runtime.tx_active && fixture->runtime.tx_count == 0U);
        fixture->runtime.tx_count = 1U;
        fixture->runtime.tx_active = true;
    }
    return fixture->no_swap_and_safe;
}

static void count_reset(void *context) {
    fixture_t *fixture = context;
    assert(fixture->target.floor_reset_attempted && fixture->image_ok[0] == 1U);
    ++fixture->resets;
}

static void set_local_confirmed(fixture_t *fixture) {
    fixture->local.candidate_running = false;
    fixture->local.trial_attempts = 0U;
    fixture->local.flags &= ~COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    fixture->local.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
}

static void test_floor_handoff_after_fresh_proof_once(void) {
    fixture_t f;
    for (unsigned variant = 0U; variant < 14U; ++variant) {
        setup(&f, true);
        persist_decision(&f);
        prepare_active_confirmed_peer(&f);
        f.runtime.install_bound = true;
        f.runtime.install.config.context = &f;
        f.runtime.install.config.confirmed_reset_ready = confirmed_reset_ready;
        f.runtime.install.config.request_reset = count_reset;
        f.no_swap_and_safe = true;
        if (variant == 1U)
            f.image_program_fail_after_write = true;
        if (variant == 2U) {
            f.image_ok[0] = 1U;
            set_local_confirmed(&f);
        }
        authenticated_handshake(&f);
        exchange_snapshot(&f, 10U);
        assert(!f.resets && !f.target.floor_reset_attempted);
        assert(f.image_programs == (variant == 2U ? 0U : 1U));
        set_local_confirmed(&f);
        switch (variant) {
        case 3U:
            f.healthy_mask &= ~COMPANION_U5_COTA_HEALTH_UI;
            break;
        case 4U:
            f.physical = false;
            break;
        case 5U:
            f.peer.active_package_sha256[7] ^= 1U;
            break;
        case 6U:
            f.local.rollback_floor = f.local.security_counter;
            break;
        case 7U:
            f.no_swap_and_safe = false;
            break;
        case 8U:
            f.receive_during_reset_check = true;
            break;
        case 9U:
            f.tx_during_reset_check = true;
            break;
        case 10U:
            f.local.active_package_sha256[2] ^= 1U;
            break;
        case 11U:
            f.local.rollback_floor--;
            break;
        case 12U:
            f.local.active_transaction++;
            break;
        case 13U:
            f.release = false;
            break;
        default:
            break;
        }
        exchange_snapshot(&f, 510U);
        assert(f.resets == (variant == 0U ? 1U : 0U));
        assert(f.target.image_confirmation_reconciled == (variant == 6U));
        if (variant == 0U || variant == 8U || variant == 9U) {
            f.receive_during_reset_check = f.tx_during_reset_check = false;
            exchange_snapshot(&f, 1010U);
            exchange_snapshot(&f, 1510U);
            assert(f.resets == 1U && f.image_programs == 1U);
        }
    }
}

static void test_confirmed_state_reconciles_after_reset_without_rewrite(void) {
    fixture_t before_reset;
    fixture_t recovered;
    uint8_t digest[32];
    setup(&before_reset, true);
    persist_decision(&before_reset);
    prepare_confirmed_peer(&before_reset);
    memset(before_reset.image_ok, UINT8_MAX, sizeof(before_reset.image_ok));
    before_reset.image_ok[0] = 1U;

    setup(&recovered, true);
    memcpy(recovered.records, before_reset.records, sizeof(recovered.records));
    memcpy(recovered.image_ok, before_reset.image_ok, sizeof(recovered.image_ok));
    recovered.local.flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                            COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                            COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                            COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    recovered.local.candidate_running = false;
    recovered.local.trial_attempts = 0U;
    recovered.local.active_transaction = 0U;
    memset(recovered.local.active_package_sha256, 0, sizeof(recovered.local.active_package_sha256));
    assert(companion_u5_cota_decision_id(recovered.body, digest));
    memcpy(recovered.local.durable_decision_sha256, digest, sizeof(digest));
    prepare_confirmed_peer(&recovered);
    authenticated_handshake(&recovered);
    exchange_snapshot(&recovered, 10U);
    assert(!recovered.target.image_confirmation_reconciled &&
           !recovered.target.floor_reset_attempted);
    recovered.local.rollback_floor = recovered.local.security_counter;
    exchange_snapshot(&recovered, 510U);
    assert(recovered.target.image_confirmation_reconciled);
    assert(recovered.image_programs == 0U && recovered.image_ok[0] == 1U);
    recovered.peer.flags &= ~COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
    recovered.peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                            COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    recovered.peer.candidate_running = true;
    recovered.peer.trial_attempts = 1U;
    recovered.peer.active_transaction = 7U;
    memcpy(recovered.peer.active_package_sha256, recovered.body + 12U, 32U);
    exchange_snapshot(&recovered, 1010U);
    assert(!recovered.target.image_confirmation_reconciled && recovered.resets == 0U);
}

static bool rollback_journal_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    fixture_t *fixture = context;
    (void)offset;
    ++fixture->rollback_reads;
    memset(bytes, UINT8_MAX, length);
    return true;
}
static bool rollback_no_erase(void *context, uint32_t offset) {
    (void)context;
    (void)offset;
    assert(false);
    return false;
}
static bool rollback_no_program(void *context, uint32_t offset, const uint8_t *bytes,
                                size_t length) {
    (void)context;
    (void)offset;
    (void)bytes;
    (void)length;
    assert(false);
    return false;
}
static companion_u5_cota_image_error_t rollback_boot_busy(void *context, const uint8_t *body,
                                                          bool source, bool advance) {
    (void)context;
    (void)body;
    (void)source;
    (void)advance;
    return COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
}
static void test_rollback_uses_shared_provenance_and_runtime_cadence(void) {
    fixture_t fixture;
    uint8_t payload[112] = {0}, wire[548];
    struct tc_sha256_state_struct sha;
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    setup(&fixture, true);
    companion_u5_cota_decision_target_config_t config = fixture.target.config;
    config.read_rollback_boot = rollback_boot_busy;
    config.rollback_boot_context = &fixture;
    /* No installer work in this test: its read-only journal supplies the actual
     * rollback recovery. Any write fails the fixture immediately. */
    fixture.runtime.install.config.journal_storage =
        (companion_u5_cota_install_storage_t){.context = &fixture,
                                              .read = rollback_journal_read,
                                              .read_image = rollback_journal_read,
                                              .erase_page = rollback_no_erase,
                                              .program = rollback_no_program};
    fixture.runtime.install_bound = true;
    memset(&fixture.target, 0, sizeof(fixture.target));
    assert(companion_u5_cota_decision_target_init(&fixture.target, &config));
    handshake(&fixture);
    exchange_snapshot(&fixture, 10U);
    memcpy(payload, "CIR1", 4U);
    payload[4] = 2U;
    payload[5] = 1U;
    put32(payload + 8U, 16U);
    put32(payload + 12U, 6U);
    memcpy(payload + 16U, fixture.body + 44U, 32U);
    memcpy(payload + 80U, fixture.body + 176U, 32U);
    assert(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, domain, sizeof(domain)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, fixture.body, sizeof(fixture.body)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(payload + 48U, &sha) == TC_CRYPTO_SUCCESS);
    u5_cota_frame_t frame = {.operation = 12U,
                             .sequence = 1U,
                             .transaction = 7U,
                             .payload = payload,
                             .payload_length = sizeof(payload)};
    memcpy(frame.session, fixture.runtime.owner.hello.session, sizeof(frame.session));
    inject(&fixture, wire, u5_cota_encode(&frame, wire, sizeof(wire)));
    poll(&fixture, 20U);
    assert(fixture.runtime.rollback_restricted && fixture.target.rollback.active);
    assert(!fixture.runtime.rollback_reset_pending && fixture.target.peer_received_at_ms == 14U);
    const unsigned reads = fixture.rollback_reads;
    for (uint32_t at_ms = 40U; at_ms <= 200U; at_ms += 20U)
        poll(&fixture, at_ms);
    assert(fixture.rollback_reads >= reads + 9U && fixture.target.peer_received_at_ms == 14U);
    assert(fixture.image_programs == 0U && fixture.programs == 1U);
    companion_cota_runtime_invalidate(&fixture.runtime);
    assert(companion_u5_cota_decision_target_step(&fixture.target, 220U));
    assert(!fixture.target.peer_valid && !fixture.target.rollback.active);
}

static void test_authenticated_peer_snapshot_confirms_candidate(void) {
    fixture_t fixture;
    uint8_t session[16], rx_key[32], tx_key[32];
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES], payload[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    setup(&fixture, true);
    persist_decision(&fixture);
    prepare_confirmed_peer(&fixture);
    fixture.runtime.owner.pair_record_bound = true;
    handshake(&fixture);
    poll(&fixture, 4U);
    assert(fixture.runtime.owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE &&
           fixture.image_programs == 0U);
    /* This target fixture supplies a current authenticated owner. The runtime
     * suite separately executes the actual CPA/CPC proof exchange. */
    memset(session, 0x51, sizeof(session));
    memset(rx_key, 0x61, sizeof(rx_key));
    memset(tx_key, 0x71, sizeof(tx_key));
    memcpy(fixture.runtime.owner.authenticated_session, session, sizeof(session));
    memcpy(fixture.runtime.owner.key_s3_to_u5, rx_key, sizeof(rx_key));
    memcpy(fixture.runtime.owner.key_u5_to_s3, tx_key, sizeof(tx_key));
    fixture.runtime.owner.pair_authenticated = true;
    assert(u5_cota_tx_init_auth(&fixture.runtime.owner.outgoing, session, rx_key, tx_key));
    assert(u5_cota_request_init_auth(&fixture.runtime.owner.incoming, session, rx_key, tx_key));
    poll(&fixture, 10U);
    poll(&fixture, 11U);
    poll(&fixture, 12U);
    u5_cota_auth_frame_t request;
    assert(u5_cota_auth_decode(fixture.sent, fixture.sent_length, tx_key, U5_COTA_AUTH_U5_TO_S3,
                               session, &request));
    assert(request.operation == 2U && request.transaction == 7U);
    size_t length;
    assert(companion_u5_cota_snapshot_encode(&fixture.peer, payload, sizeof(payload), &length));
    request.flags = 1U;
    request.payload = payload;
    request.payload_length = length;
    length = u5_cota_auth_encode(&request, rx_key, U5_COTA_AUTH_S3_TO_U5, wire, sizeof(wire));
    assert(length != 0U);
    inject(&fixture, wire, length);
    poll(&fixture, 13U);
    poll(&fixture, 14U);
    assert(!fixture.runtime.recovery && fixture.target.peer_valid &&
           fixture.target.image_confirmation_complete && fixture.image_programs == 1U &&
           memcmp(fixture.target.session, session, sizeof(session)) == 0);
}

static void test_floor_handoff_allows_quiescent_trial_requery_only(void) {
    fixture_t f;
    for (unsigned variant = 0U; variant < 6U; ++variant) {
        setup(&f, true);
        persist_decision(&f);
        prepare_active_confirmed_peer(&f);
        f.runtime.install_bound = true;
        f.runtime.install_admission_bound = true;
        f.runtime.install.initialized = true;
        f.runtime.install.admission_bound = true;
        f.runtime.install.config.context = &f;
        f.runtime.install.config.confirmed_reset_ready = confirmed_reset_ready;
        f.runtime.install.config.request_reset = count_reset;
        f.runtime.install.state = COMPANION_U5_COTA_INSTALL_TRIAL_ARMED;
        f.runtime.install.trial_resume_only = true;
        f.runtime.install.candidate_boot_recorded = true;
        f.runtime.install.candidate_boot_pending = false;
        f.runtime.install.admitted_transaction = 7U;
        f.no_swap_and_safe = true;
        switch (variant) {
        case 1U:
            f.runtime.install.trial_resume_only = false;
            break;
        case 2U:
            f.runtime.install.candidate_boot_recorded = false;
            break;
        case 3U:
            f.runtime.install.candidate_boot_pending = true;
            break;
        case 4U:
            f.runtime.install.state = COMPANION_U5_COTA_INSTALL_READY;
            break;
        case 5U:
            f.runtime.install.admitted_transaction = 8U;
            break;
        default:
            break;
        }
        authenticated_handshake(&f);
        exchange_snapshot(&f, 10U);
        assert(!f.resets && !f.target.floor_reset_attempted && f.image_programs == 1U);
        set_local_confirmed(&f);
        exchange_snapshot(&f, 510U);
        assert(f.resets == (variant == 0U ? 1U : 0U));
        if (variant == 0U) {
            exchange_snapshot(&f, 1010U);
            assert(f.resets == 1U && f.image_programs == 1U);
        }
    }
}

int main(void) {
    test_confirm_recovery_peer_still_owns_its_transaction();
    test_floor_handoff_after_fresh_proof_once();
    test_floor_handoff_allows_quiescent_trial_requery_only();
    test_authenticated_peer_snapshot_confirms_candidate();
    test_unprovisioned_development_image_stays_closed();
    test_first_decide_then_later_durable_snapshot();
    test_replay_does_not_refresh_and_link_loss_revokes();
    test_empty_admission_is_quiet_and_throttled();
    test_invalid_peer_payload_revokes_session_without_durable_write();
    test_exact_confirmed_peer_snapshot_confirms_candidate();
    test_confirmation_rejects_missing_or_mismatched_evidence();
    test_confirmation_requires_bound_power_and_motion_facts();
    test_confirmation_rejects_previous_snapshot_sequence();
    test_uncertain_confirmation_is_not_retried_until_reset();
    test_confirmed_state_reconciles_after_reset_without_rewrite();
    test_rollback_uses_shared_provenance_and_runtime_cadence();
    puts("U5 COTA decision and image confirmation target: fault and recovery PASS");
    return 0;
}
