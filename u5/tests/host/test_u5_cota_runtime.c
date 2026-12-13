#include "companion_cota_runtime.h"
#include "u5_cota_peer_facts.h"
#include "u5_cota_snapshot.h"
#include "u5_cota_pair_auth.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>
typedef struct {
    companion_u5_s3_uart_adapter_t uart;
    companion_cota_runtime_t run;
    companion_u5_cota_policy_t policy;
    companion_u5_cota_workspace_t workspace;
    companion_u5_cota_peer_facts_owner_t peer_facts;
    uint8_t trust_records[COMPANION_U5_COTA_TRUST_SLOT_COUNT][COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    const uint8_t *active;
    size_t active_length;
    unsigned starts, words, admit_eligible_calls, admit_body_calls, admit_publish_calls,
        admit_abort_calls, snapshot_calls, health_calls, decision_calls, source_prepare_calls;
    uint8_t snapshot_error_class;
    uint8_t durable_state[COMPANION_COTA_DURABLE_STATE_BYTES];
    unsigned durable_state_calls;
    unsigned trust_writes, trust_gate_calls, trust_auth_calls, trust_auth_revoke_at;
    bool wait_rng, fail_rng, fail_tx, snapshot_available, snapshot_source_available,
        snapshot_source_wrong_active, snapshot_candidate, snapshot_invalid, health_available,
        health_invalid, health_mismatch, health_stale, decision_available,
        decision_corrupt_readback, source_ready, source_accept, durable_state_available;
    bool trust_allowed, trust_authenticated, trust_requires_quiet, trust_reverse_success;
    bool durable_admission;
    uint32_t health_mask;
    u5_cota_snapshot_provenance_t source_provenance;
    u5_cota_pair_record_t pair_record;
} fixture_t;

static void establish(fixture_t *f);
static void establish_authenticated(fixture_t *f);
static void inject(fixture_t *f, const uint8_t *wire, size_t n);
static uint32_t runtime_test_epoch = 3U;

static const uint8_t trust_test_key[COMPANION_U5_COTA_PUBLIC_KEY_BYTES] = {
    0x04U, 0x7cU, 0xf2U, 0x7bU, 0x18U, 0x8dU, 0x03U, 0x4fU, 0x7eU, 0x8aU, 0x52U, 0x38U, 0x03U,
    0x04U, 0xb5U, 0x1aU, 0xc3U, 0xc0U, 0x89U, 0x69U, 0xe2U, 0x77U, 0xf2U, 0x1bU, 0x35U, 0xa6U,
    0x0bU, 0x48U, 0xfcU, 0x47U, 0x66U, 0x99U, 0x78U, 0x07U, 0x77U, 0x55U, 0x10U, 0xdbU, 0x8eU,
    0xd0U, 0x40U, 0x29U, 0x3dU, 0x9aU, 0xc6U, 0x9fU, 0x74U, 0x30U, 0xdbU, 0xbaU, 0x7dU, 0xadU,
    0xe6U, 0x3cU, 0xe9U, 0x82U, 0x29U, 0x9eU, 0x04U, 0xb7U, 0x9dU, 0x22U, 0x78U, 0x73U, 0xd1U};

static const char trust_test_capsule_hex[] =
    "d2845826a20126045820a9f300eb5960e89133af7362011a1e26f0e2ea2e36dc402a04af6c192b891a8ca"
    "058a4a801010268726561666669726d036772656c656173650401055820c37431962240c2ed07c58bf6a5"
    "fca705f136e96b583e0258afc22d8d8f912b890600075820a9f300eb5960e89133af7362011a1e26f0e2"
    "ea2e36dc402a04af6c192b891a8c085841047cf27b188d034f7e8a52380304b51ac3c08969e277f21b35"
    "a60b48fc4766997807775510db8ed040293d9ac69f7430dbba7dade63ce982299e04b79d227873d15840"
    "e4b9558e8ee21dd53b9083da44b2339c54324ba012ec4929d55cf79123423498548983ed03b98beb335e"
    "418dd4ba47fee352caab3a8c72cdde61982b3664da81";

static void put_le32(uint8_t *output, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i)
        output[i] = (uint8_t)(value >> (8U * i));
}

static void init_admit_policy(fixture_t *f) {
    static const uint8_t generator[COMPANION_U5_COTA_PUBLIC_KEY_BYTES] = {
        0x04U, 0x6bU, 0x17U, 0xd1U, 0xf2U, 0xe1U, 0x2cU, 0x42U, 0x47U, 0xf8U, 0xbcU, 0xe6U, 0xe5U,
        0x63U, 0xa4U, 0x40U, 0xf2U, 0x77U, 0x03U, 0x7dU, 0x81U, 0x2dU, 0xebU, 0x33U, 0xa0U, 0xf4U,
        0xa1U, 0x39U, 0x45U, 0xd8U, 0x98U, 0xc2U, 0x96U, 0x4fU, 0xe3U, 0x42U, 0xe2U, 0xfeU, 0x1aU,
        0x7fU, 0x9bU, 0x8eU, 0xe7U, 0xebU, 0x4aU, 0x7cU, 0x0fU, 0x9eU, 0x16U, 0x2bU, 0xceU, 0x33U,
        0x57U, 0x6bU, 0x31U, 0x5eU, 0xceU, 0xcbU, 0xb6U, 0x40U, 0x68U, 0x37U, 0xbfU, 0x51U, 0xf5U};
    memset(&f->policy, 0, sizeof(f->policy));
    strcpy(f->policy.environment, "development");
    strcpy(f->policy.channel, "development");
    strcpy(f->policy.hardware[0], "STM32U575");
    strcpy(f->policy.hardware[1], "ESP32-S3");
    strcpy(f->policy.current_version[0], "u5-1.0.0");
    strcpy(f->policy.current_version[1], "s3-1.0.0");
    f->policy.keys[0].enabled = true;
    f->policy.keys[0].id_bytes = 4U;
    memcpy(f->policy.keys[0].id, "kid2", 4U);
    memcpy(f->policy.keys[0].public_key, generator, sizeof(generator));
    memset(&f->workspace, 0, sizeof(f->workspace));
}

static bool admit_eligible(void *context, const u5_cota_admit_selection_t *selection) {
    fixture_t *f = context;
    ++f->admit_eligible_calls;
    return selection != NULL && selection->transaction == 7U;
}

static bool admit_build_body(void *context, const u5_cota_admit_selection_t *selection,
                             const companion_u5_cota_manifest_t *manifest,
                             uint8_t body[U5_COTA_ADMIT_BODY_BYTES]) {
    fixture_t *f = context;
    (void)selection;
    (void)manifest;
    (void)body;
    ++f->admit_body_calls;
    return false;
}

static bool admit_publish(void *context, const u5_cota_admit_selection_t *selection,
                          const uint8_t *body, size_t length) {
    fixture_t *f = context;
    (void)selection;
    (void)body;
    (void)length;
    ++f->admit_publish_calls;
    return false;
}

static void admit_abort(void *context) { ++((fixture_t *)context)->admit_abort_calls; }
static companion_cota_rng_result_t random_word(void *ctx, uint32_t *word) {
    fixture_t *f = ctx;
    if (f->fail_rng)
        return COMPANION_COTA_RNG_FAILED;
    if (f->wait_rng)
        return COMPANION_COTA_RNG_WAIT;
    *word = 0x81828384U + f->words++;
    return COMPANION_COTA_RNG_WORD;
}
static bool send_start(void *ctx, const uint8_t *wire, size_t n) {
    fixture_t *f = ctx;
    if (f->fail_tx)
        return false;
    ++f->starts;
    f->active = wire;
    f->active_length = n;
    return true;
}
static void setup(fixture_t *f) {
    memset(f, 0, sizeof(*f));
    companion_u5_s3_uart_adapter_init(&f->uart);
    assert(companion_cota_runtime_init(&f->run, &f->uart, random_word, send_start, f));
    assert(companion_u5_cota_peer_facts_init(&f->peer_facts));
    assert(companion_cota_runtime_bind_peer_facts(&f->run, &f->peer_facts));
}
static bool trust_store_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    fixture_t *f = context;
    if (f == NULL || slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT || record == NULL ||
        size != COMPANION_U5_COTA_TRUST_RECORD_BYTES) {
        return false;
    }
    memcpy(record, f->trust_records[slot], size);
    return true;
}
static bool trust_store_erase(void *context, uint8_t slot) {
    fixture_t *f = context;
    if (f == NULL || slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT) {
        return false;
    }
    memset(f->trust_records[slot], 0xff, sizeof(f->trust_records[slot]));
    ++f->trust_writes;
    return true;
}
static bool trust_store_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    fixture_t *f = context;
    if (f == NULL || slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT || record == NULL ||
        size != COMPANION_U5_COTA_TRUST_RECORD_BYTES) {
        return false;
    }
    memcpy(f->trust_records[slot], record, size);
    ++f->trust_writes;
    return true;
}
static bool trust_effect_allowed(void *context, uint32_t now_ms) {
    fixture_t *f = context;
    (void)now_ms;
    ++f->trust_gate_calls;
    return f->trust_allowed &&
           (!f->trust_requires_quiet || (!f->run.owner.outgoing.pending &&
                                         f->run.owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE));
}
static bool trust_peer_authenticated(void *context, const u5_cota_frame_t *frame, uint32_t now_ms) {
    fixture_t *f = context;
    ++f->trust_auth_calls;
    /* Models an external authenticated owner, not authentication by HELLO. */
    return f->trust_authenticated && f->trust_auth_calls != f->trust_auth_revoke_at &&
           frame != NULL && frame->transaction == 7U && frame->operation >= 14U &&
           frame->operation <= 16U && now_ms == f->run.admit_now_ms &&
           (f->run.owner.pair_authenticated
                ? u5_cota_session_owner_request_authenticated(&f->run.owner, frame)
                : memcmp(frame->session, f->run.owner.hello.session, sizeof(frame->session)) == 0);
}
static size_t decode_hex(const char *hex, uint8_t *output, size_t capacity) {
    const size_t hex_bytes = strlen(hex);
    if (hex_bytes % 2U != 0U || hex_bytes / 2U > capacity) {
        return 0U;
    }
    for (size_t index = 0U; index < hex_bytes / 2U; ++index) {
        unsigned high, low;
        const char h = hex[index * 2U];
        const char l = hex[index * 2U + 1U];
        high = h >= '0' && h <= '9' ? (unsigned)(h - '0') : (unsigned)(h - 'a' + 10);
        low = l >= '0' && l <= '9' ? (unsigned)(l - '0') : (unsigned)(l - 'a' + 10);
        if (high > 15U || low > 15U) {
            return 0U;
        }
        output[index] = (uint8_t)((high << 4U) | low);
    }
    return hex_bytes / 2U;
}
static size_t decode_trust_capsule(uint8_t *output, size_t capacity) {
    return decode_hex(trust_test_capsule_hex, output, capacity);
}
static bool exchange_trust_request(fixture_t *f, uint8_t operation, uint32_t sequence,
                                   const uint8_t *payload, size_t payload_length,
                                   u5_cota_frame_t *response) {
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES];
    u5_cota_frame_t request = {.operation = operation,
                               .transaction = 7U,
                               .sequence = sequence,
                               .payload = payload,
                               .payload_length = payload_length};
    assert(u5_cota_session_owner_session(&f->run.owner, request.session));
    size_t length;
    if (f->run.owner.pair_authenticated) {
        u5_cota_auth_frame_t authenticated = {.operation = request.operation,
                                              .transaction = request.transaction,
                                              .sequence = request.sequence,
                                              .payload = request.payload,
                                              .payload_length = request.payload_length};
        memcpy(authenticated.session, request.session, sizeof(authenticated.session));
        length = u5_cota_auth_encode(&authenticated, f->run.owner.key_s3_to_u5,
                                     U5_COTA_AUTH_S3_TO_U5, wire, sizeof(wire));
    } else {
        length = u5_cota_encode(&request, wire, sizeof(wire));
    }
    if (length == 0U) {
        return false;
    }
    inject(f, wire, length);
    const uint32_t now_ms = sequence * 20U + (f->run.owner.pair_authenticated ? 1000U : 0U);
    for (uint32_t poll = 0U; poll < 8U &&
                             (f->run.owner.incoming.sequence != sequence ||
                              f->run.owner.incoming.response_length == 0U) &&
                             !f->run.recovery;
         ++poll) {
        companion_cota_runtime_poll(&f->run, now_ms + poll);
        if (f->trust_requires_quiet && f->run.source_requested &&
            f->run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT &&
            f->run.owner.incoming.sequence == sequence) {
            /* Crossed queries retain the inbound Trust request until the
             * already-issued reverse SNAPSHOT has a terminal response. */
            assert(f->run.owner.incoming.response_length == 0U);
            u5_cota_auth_frame_t query;
            assert(u5_cota_auth_decode(
                f->run.owner.outgoing.request, f->run.owner.outgoing.request_length,
                f->run.owner.key_u5_to_s3, U5_COTA_AUTH_U5_TO_S3, request.session, &query));
            static const uint8_t unavailable[] = {4U, 0U};
            uint8_t peer_bytes[COMPANION_U5_COTA_SNAPSHOT_BYTES];
            companion_u5_cota_snapshot_t peer = {0};
            peer.flags = 7U;
            peer.security_counter = peer.rollback_floor = 2U;
            peer.trust_epoch = runtime_test_epoch;
            peer.observed_timestamp_ms = now_ms;
            memset(peer.image_sha256, 0x55, 32U);
            memset(peer.trust_sha256, 0x66, 32U);
            memcpy(peer.hardware, "ESP32-S3-N16R8", sizeof("ESP32-S3-N16R8"));
            memcpy(peer.version, "s3-1.0.0", sizeof("s3-1.0.0"));
            size_t peer_length = 0U;
            assert(companion_u5_cota_snapshot_encode(&peer, peer_bytes, sizeof(peer_bytes),
                                                     &peer_length));
            query.flags = f->trust_reverse_success ? 1U : 3U;
            query.payload = f->trust_reverse_success ? peer_bytes : unavailable;
            query.payload_length = f->trust_reverse_success ? peer_length : sizeof(unavailable);
            length = u5_cota_auth_encode(&query, f->run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5,
                                         wire, sizeof(wire));
            assert(length != 0U);
            if (f->run.tx_active)
                companion_cota_runtime_tx_complete(&f->run);
            inject(f, wire, length);
        }
    }
    if (f->run.owner.incoming.response_length == 0U) {
        return false;
    }
    if (f->run.owner.pair_authenticated) {
        u5_cota_auth_frame_t authenticated;
        if (!u5_cota_auth_decode(f->run.owner.incoming.response,
                                 f->run.owner.incoming.response_length, f->run.owner.key_u5_to_s3,
                                 U5_COTA_AUTH_U5_TO_S3, request.session, &authenticated))
            return false;
        *response = (u5_cota_frame_t){.operation = authenticated.operation,
                                      .flags = authenticated.flags,
                                      .transaction = authenticated.transaction,
                                      .sequence = authenticated.sequence,
                                      .payload = authenticated.payload,
                                      .payload_length = authenticated.payload_length};
        memcpy(response->session, authenticated.session, sizeof(response->session));
    } else if (!u5_cota_decode(f->run.owner.incoming.response,
                               f->run.owner.incoming.response_length, response)) {
        return false;
    }
    if (f->run.tx_active) {
        companion_cota_runtime_tx_complete(&f->run);
        companion_cota_runtime_poll(&f->run, now_ms + 1U);
    }
    return true;
}
static void test_trust_operation_runtime(bool authenticated, bool reverse_success) {
    fixture_t f;
    if (authenticated)
        establish_authenticated(&f);
    else
        establish(&f);
    memset(f.trust_records, 0xff, sizeof(f.trust_records));
    f.trust_allowed = true;
    f.trust_reverse_success = reverse_success;
    companion_u5_cota_trust_snapshot_t predecessor = {0}, target = {0};
    memcpy(predecessor.environment, "release", sizeof("release"));
    predecessor.keys[0].enabled = true;
    predecessor.keys[0].id_bytes = 32U;
    memcpy(predecessor.keys[0].public_key, trust_test_key, sizeof(trust_test_key));
    struct tc_sha256_state_struct key_sha;
    assert(tc_sha256_init(&key_sha) == TC_CRYPTO_SUCCESS);
    assert(tc_sha256_update(&key_sha, trust_test_key, sizeof(trust_test_key)) == TC_CRYPTO_SUCCESS);
    assert(tc_sha256_final(predecessor.keys[0].id, &key_sha) == TC_CRYPTO_SUCCESS);
    assert(companion_u5_cota_trust_record_encode(&predecessor, 1U, f.trust_records[0],
                                                 sizeof(f.trust_records[0])));
    const companion_u5_cota_trust_storage_t storage = {.context = &f,
                                                       .read = trust_store_read,
                                                       .erase = trust_store_erase,
                                                       .program = trust_store_program};
    const companion_cota_runtime_trust_config_t trust_config = {
        .storage = &storage,
        .effect_allowed = trust_effect_allowed,
        .context = &f,
    };
    assert(companion_cota_runtime_bind_trust(&f.run, &trust_config));

    uint8_t capsule[COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES];
    const size_t capsule_length = decode_trust_capsule(capsule, sizeof(capsule));
    bool already_applied = false;
    assert(capsule_length != 0U &&
           companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &predecessor, &target,
                                                   &already_applied) &&
           !already_applied);
    uint8_t predecessor_hash[32], target_hash[32], capsule_hash[32];
    assert(companion_u5_cota_trust_snapshot_hash(&predecessor, predecessor_hash));
    assert(companion_u5_cota_trust_snapshot_hash(&target, target_hash));
    assert(tc_sha256_init(&key_sha) == TC_CRYPTO_SUCCESS);
    assert(tc_sha256_update(&key_sha, capsule, capsule_length) == TC_CRYPTO_SUCCESS);
    assert(tc_sha256_final(capsule_hash, &key_sha) == TC_CRYPTO_SUCCESS);
    companion_u5_cota_trust_state_t loaded = {0};
    companion_u5_cota_trust_snapshot_t loaded_target = {0};
    bool loaded_already_applied = true;
    assert(companion_u5_cota_trust_load(&storage, &loaded) && loaded.snapshot.epoch == 0U &&
           companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &loaded.snapshot,
                                                   &loaded_target, &loaded_already_applied) &&
           !loaded_already_applied && loaded_target.epoch == target.epoch &&
           companion_u5_cota_trust_snapshot_hash(&loaded.snapshot, predecessor_hash) &&
           companion_u5_cota_trust_snapshot_hash(&loaded_target, target_hash));

    uint8_t payload[U5_COTA_PAYLOAD_BYTES] = {0};
    memcpy(payload, "CTP1", 4U);
    payload[4] = (uint8_t)capsule_length;
    payload[5] = (uint8_t)(capsule_length >> 8U);
    put_le32(payload + 6U, 0U);
    memcpy(payload + 10U, predecessor_hash, 32U);
    put_le32(payload + 42U, 1U);
    memcpy(payload + 46U, target_hash, 32U);
    memcpy(payload + 78U, capsule, capsule_length);
    u5_cota_frame_t response = {0};
    uint32_t sequence = 0U;
    /* Valid signed capsule and live HELLO must not bypass absent peer proof. */
    assert(exchange_trust_request(&f, 14U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 0U && f.trust_auth_calls == 0U);
    f.run.trust_config.peer_authenticated = trust_peer_authenticated;
    assert(exchange_trust_request(&f, 14U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 0U && f.trust_auth_calls == 1U);
    memcpy(payload, "CTA1", 4U);
    assert(exchange_trust_request(&f, 15U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 0U);
    f.trust_authenticated = true;
    f.trust_auth_revoke_at = f.trust_auth_calls + 2U;
    assert(exchange_trust_request(&f, 15U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 0U &&
           f.trust_auth_calls == f.trust_auth_revoke_at);
    f.trust_auth_revoke_at = 0U;
    /* The real target requires its outgoing query to be idle. An inbound
     * authenticated Trust request must precede a NEW background source query. */
    f.trust_requires_quiet = true;
    if (authenticated) {
        f.source_ready = true;
        f.run.source_retry_wait = false;
    }
    memcpy(payload, "CTP1", 4U);
    assert(exchange_trust_request(&f, 14U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 1U && response.operation == 14U && response.payload_length == 112U &&
           memcmp(response.payload, "CTS1", 4U) == 0 && response.payload[4] == 1U &&
           f.trust_writes == 0U && f.run.trust_observation == 0xf1U);

    payload[46] ^= 1U;
    assert(exchange_trust_request(&f, 14U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 0U);
    payload[46] ^= 1U;

    memcpy(payload, "CTA1", 4U);
    f.trust_allowed = false;
    assert(exchange_trust_request(&f, 15U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 0U);
    f.trust_allowed = true;

    assert(exchange_trust_request(&f, 15U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 1U && response.payload[4] == 2U && f.trust_writes == 2U);
    assert(memcmp(response.payload + 80U, capsule_hash, sizeof(capsule_hash)) == 0);

    assert(exchange_trust_request(&f, 15U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 1U && response.payload[4] == 2U && f.trust_writes == 2U);

    memset(payload, 0, sizeof(payload));
    memcpy(payload, "CTF1", 4U);
    payload[4] = (uint8_t)capsule_length;
    payload[5] = (uint8_t)(capsule_length >> 8U);
    put_le32(payload + 6U, 1U);
    memcpy(payload + 10U, target_hash, 32U);
    memcpy(payload + 42U, capsule, capsule_length);
    f.trust_authenticated = false;
    assert(exchange_trust_request(&f, 16U, ++sequence, payload, 42U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 2U);
    f.trust_authenticated = true;
    f.trust_auth_revoke_at = f.trust_auth_calls + 2U;
    assert(exchange_trust_request(&f, 16U, ++sequence, payload, 42U + capsule_length, &response));
    assert(response.flags == 3U && f.trust_writes == 2U);
    f.trust_auth_revoke_at = 0U;
    assert(exchange_trust_request(&f, 16U, ++sequence, payload, 42U + capsule_length, &response));
    assert(response.flags == 1U && response.payload[4] == 3U && f.trust_writes == 2U);

    memcpy(payload, "CTP1", 4U);
    memmove(payload + 78U, payload + 42U, capsule_length);
    payload[4] = (uint8_t)capsule_length;
    payload[5] = (uint8_t)(capsule_length >> 8U);
    put_le32(payload + 6U, 0U);
    memcpy(payload + 10U, predecessor_hash, 32U);
    put_le32(payload + 42U, 1U);
    memcpy(payload + 46U, target_hash, 32U);
    assert(exchange_trust_request(&f, 14U, ++sequence, payload, 78U + capsule_length, &response));
    assert(response.flags == 1U && response.payload[4] == 2U && f.trust_writes == 2U);
    assert(f.trust_gate_calls >= 7U);
}
static size_t hello(uint8_t *wire, uint8_t nonce) {
    uint8_t payload[17];
    memset(payload, nonce, sizeof(payload));
    payload[0] = 2;
    u5_cota_frame_t frame = {
        .operation = 1, .sequence = 1, .payload = payload, .payload_length = 17};
    return u5_cota_encode(&frame, wire, 548);
}
static void inject(fixture_t *f, const uint8_t *wire, size_t n) {
    assert(companion_u5_s3_uart_adapter_dma_push(&f->uart, wire, n) == n);
}
static void test_hello_async_and_replay(void) {
    fixture_t f;
    setup(&f);
    uint8_t wire[548], saved[548];
    size_t n = hello(wire, 0x53);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.owner.state == U5_COTA_OWNER_ACTIVE && f.starts == 0);
    assert(atomic_load(&f.run.owner.complete_frame_count) == 1U &&
           atomic_load(&f.run.owner.hello_accepted_count) == 1U);
    companion_cota_runtime_poll(&f.run, 20);
    assert(f.starts == 1 && f.active_length == U5_COTA_HELLO_RESPONSE_BYTES);
    assert(atomic_load(&f.run.tx_start_success_count) == 1U);
    memcpy(saved, f.active, f.active_length);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 40);
    assert(f.starts == 1 && f.run.tx_count == 2);
    assert(atomic_load(&f.run.owner.complete_frame_count) == 2U &&
           atomic_load(&f.run.owner.hello_accepted_count) == 1U);
    assert(memcmp(saved, f.active, f.active_length) == 0);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 60);
    assert(f.starts == 2 && memcmp(saved, f.active, f.active_length) == 0);
    assert(atomic_load(&f.run.tx_start_success_count) == 2U);
    assert(atomic_load(&f.run.tx_complete_count) == 1U);
    n = hello(wire, 0x54);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 80);
    assert(f.run.recovery && f.uart.cota_quarantined && !f.uart.cota_delivery_enabled);
    assert(memcmp(saved, f.active, f.active_length) == 0);
}
static void test_queue_and_timeouts(void) {
    fixture_t f;
    setup(&f);
    uint8_t data[548];
    memset(data, 0x5a, sizeof(data));
    for (unsigned i = 0; i < 4; i++)
        assert(companion_cota_runtime_queue(&f.run, data, sizeof(data)));
    assert(!companion_cota_runtime_queue(&f.run, data, 1));
    data[0] = 0;
    companion_cota_runtime_poll(&f.run, UINT32_MAX - 100U);
    assert(f.starts == 1 && f.active[0] == 0x5a);
    companion_cota_runtime_poll(&f.run, 148U);
    assert(!f.run.recovery);
    companion_cota_runtime_poll(&f.run, 149U);
    assert(f.run.recovery);
    assert(!companion_cota_runtime_queue(&f.run, data, 1) && f.active[0] == 0x5a);
    assert(!companion_cota_runtime_recovered(&f.run)); /* quarantine not cleared */
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(companion_cota_runtime_recovered(&f.run));
    assert(f.run.tx_count == 0 && f.run.owner.state == U5_COTA_OWNER_HELLO);
}
static void test_maintenance_drain_only_existing_tx(void) {
    fixture_t f;
    setup(&f);
    uint8_t queued[8] = {0x41U}, request[548];
    assert(companion_cota_runtime_queue(&f.run, queued, sizeof(queued)));
    assert(companion_cota_runtime_queue(&f.run, queued, sizeof(queued)));
    inject(&f, request, hello(request, 0x53U));
    const unsigned words = f.words;
    const uint32_t received = (uint32_t)atomic_load(&f.uart.rx_read_index);
    assert(!companion_cota_runtime_drain_tx(&f.run, 0U));
    assert(f.starts == 1U && f.run.tx_count == 2U);
    companion_cota_runtime_tx_complete(&f.run);
    assert(!companion_cota_runtime_drain_tx(&f.run, 20U));
    assert(f.starts == 2U && f.run.tx_count == 1U);
    companion_cota_runtime_tx_complete(&f.run);
    assert(companion_cota_runtime_drain_tx(&f.run, 40U));
    assert(f.words == words && f.admit_publish_calls == 0U && f.trust_writes == 0U &&
           f.run.owner.state == U5_COTA_OWNER_HELLO);
    assert((uint32_t)atomic_load(&f.uart.rx_read_index) == received);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(f.run.owner.state == U5_COTA_OWNER_ACTIVE);

    setup(&f);
    assert(companion_cota_runtime_queue(&f.run, queued, sizeof(queued)));
    atomic_fetch_add(&f.uart.rx_discontinuity_sequence, 1U);
    (void)companion_cota_runtime_drain_tx(&f.run, 0U);
    assert(f.run.recovery && f.starts == 0U);
}
static void test_rng_failure_legacy(void) {
    fixture_t f;
    setup(&f);
    f.wait_rng = true;
    companion_cota_runtime_poll(&f.run, 10);
    companion_cota_runtime_poll(&f.run, 509);
    assert(!f.run.recovery);
    companion_cota_runtime_poll(&f.run, 510);
    assert(f.run.recovery && f.run.entropy_failed);
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(companion_cota_runtime_recovered(&f.run) && !f.uart.cota_delivery_enabled);
    uint8_t beat[COMPANION_UART_HEARTBEAT_FRAME_SIZE];
    size_t n = companion_uart_encode_heartbeat(1, beat, sizeof(beat));
    inject(&f, beat, n);
    companion_cota_runtime_poll(&f.run, 600);
    assert(f.uart.heartbeat.verified);
    setup(&f);
    f.fail_rng = true;
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.recovery && f.run.entropy_failed && f.run.nonce_used == 0);
}
static void test_faults_and_partial(void) {
    fixture_t f;
    setup(&f);
    uint8_t wire[548];
    size_t n = hello(wire, 0x55);
    inject(&f, wire, 12);
    companion_cota_runtime_poll(&f.run, 0);
    companion_cota_runtime_poll(&f.run, 500);
    assert(f.run.recovery);
    setup(&f);
    wire[n - 1] ^= 1;
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.recovery);
    setup(&f);
    companion_cota_runtime_tx_fault(&f.run);
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.recovery && atomic_load(&f.run.tx_fault_count) == 1U);
    setup(&f);
    f.fail_tx = true;
    assert(companion_cota_runtime_queue(&f.run, wire, n));
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.recovery && atomic_load(&f.run.tx_start_failure_count) == 1U);
    setup(&f);
    companion_u5_s3_uart_adapter_irq_fault(&f.uart);
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.recovery);
}
static void test_loss_before_send_and_unhandled_request(void) {
    fixture_t f;
    setup(&f);
    uint8_t wire[548];
    size_t n = hello(wire, 0x61);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 0);
    assert(f.run.tx_count == 1 && f.starts == 0);
    companion_u5_s3_uart_adapter_irq_fault(&f.uart);
    companion_cota_runtime_poll(&f.run, 20);
    assert(f.run.recovery && f.starts == 0);
    setup(&f);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 0);
    u5_cota_frame_t request = {.operation = 3, .sequence = 1, .transaction = 7};
    memcpy(request.session, f.run.owner.hello.session, sizeof(request.session));
    n = u5_cota_encode(&request, wire, sizeof(wire));
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 20);
    assert(!f.run.recovery && f.run.owner.incoming.response_length != 0);
    u5_cota_frame_t response;
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.operation == 3 && response.flags == 3 && response.payload_length == 2 &&
           response.payload[0] == 3 && response.payload[1] == 0);
}
static void test_quiet_and_old_session(void) {
    fixture_t f;
    setup(&f);
    uint8_t wire[548];
    size_t n = hello(wire, 0x52);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 0);
    companion_cota_runtime_invalidate(&f.run);
    assert(!companion_u5_s3_uart_adapter_recovery_due(&f.uart, 0, true));
    assert(!companion_u5_s3_uart_adapter_recovery_due(&f.uart, 249, true));
    assert(companion_u5_s3_uart_adapter_recovery_due(&f.uart, 250, true));
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(companion_cota_runtime_recovered(&f.run));
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 300);
    assert(f.run.recovery); /* last stale HELLO cannot restore session */
}
static void establish_nonce(fixture_t *f, uint8_t nonce) {
    uint8_t wire[548];
    setup(f);
    size_t n = hello(wire, nonce);
    inject(f, wire, n);
    companion_cota_runtime_poll(&f->run, 0);
    companion_cota_runtime_poll(&f->run, 20);
    companion_cota_runtime_tx_complete(&f->run);
    companion_cota_runtime_poll(&f->run, 40);
    assert(!f->run.recovery && f->run.tx_count == 0);
}
static void establish(fixture_t *f) { establish_nonce(f, 0x71); }

static bool read_snapshot(void *context, uint32_t transaction, uint32_t now_ms,
                          companion_u5_cota_snapshot_t *snapshot) {
    fixture_t *f = context;
    ++f->snapshot_calls;
    if (!f->snapshot_available || snapshot == NULL ||
        (transaction == 0U && !f->snapshot_source_available))
        return false;
    snapshot->flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                      COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                      (transaction == 0U && !f->snapshot_source_wrong_active
                           ? 0U
                           : COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE) |
                      (f->snapshot_candidate ? COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING
                                             : COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED);
    snapshot->candidate_running = f->snapshot_candidate;
    snapshot->trial_attempts = f->snapshot_candidate ? 1U : 0U;
    snapshot->security_counter = 8U;
    snapshot->rollback_floor = 7U;
    snapshot->trust_epoch = runtime_test_epoch;
    snapshot->active_transaction = transaction == 0U && !f->snapshot_source_wrong_active ? 0U : 7U;
    snapshot->observed_timestamp_ms = now_ms;
    memset(snapshot->image_sha256, 0x55, sizeof(snapshot->image_sha256));
    memset(snapshot->trust_sha256, 0x66, sizeof(snapshot->trust_sha256));
    if (transaction != 0U || f->snapshot_source_wrong_active)
        memset(snapshot->active_package_sha256, 0x77, sizeof(snapshot->active_package_sha256));
    memcpy(snapshot->hardware, "STM32U575", sizeof("STM32U575"));
    memcpy(snapshot->version, "u5-1.0.0", sizeof("u5-1.0.0"));
    if (f->snapshot_invalid)
        memset(snapshot->trust_sha256, 0, sizeof(snapshot->trust_sha256));
    return true;
}

static uint8_t read_snapshot_error_class(void *context) {
    return ((fixture_t *)context)->snapshot_error_class;
}

static bool read_durable_state(void *context, uint8_t *response, size_t capacity, size_t *length) {
    fixture_t *f = context;
    ++f->durable_state_calls;
    if (!f->durable_state_available || response == NULL ||
        capacity < COMPANION_COTA_DURABLE_STATE_BYTES || length == NULL) {
        return false;
    }
    memcpy(response, f->durable_state, sizeof(f->durable_state));
    *length = sizeof(f->durable_state);
    return true;
}

static bool read_health(void *context, uint32_t transaction, uint32_t now_ms,
                        companion_u5_cota_health_t *health) {
    fixture_t *f = context;
    ++f->health_calls;
    if (!f->health_available || health == NULL || transaction != 7U) {
        return false;
    }
    *health = (companion_u5_cota_health_t){
        .valid_mask = f->health_invalid ? 0U : COMPANION_U5_COTA_HEALTH_FACT_MASK,
        .healthy_mask = f->health_mask,
        .observed_at_ms = f->health_stale ? now_ms - 1001U : now_ms,
        .security_counter = 8U,
        .rollback_floor = 7U,
    };
    memset(health->package_sha256, 0x77, sizeof(health->package_sha256));
    memset(health->image_sha256, 0x55, sizeof(health->image_sha256));
    if (f->health_mismatch) {
        health->package_sha256[0U] ^= 1U;
    }
    return true;
}

static bool prepare_decision(void *context, uint32_t transaction, uint32_t now_ms,
                             const uint8_t proposed[U5_COTA_ADMIT_BODY_BYTES],
                             uint8_t durable[U5_COTA_ADMIT_BODY_BYTES]) {
    fixture_t *f = context;
    ++f->decision_calls;
    if (!f->decision_available || transaction != 7U || now_ms == 0U || proposed == NULL ||
        durable == NULL) {
        return false;
    }
    memcpy(durable, proposed, U5_COTA_ADMIT_BODY_BYTES);
    if (f->decision_corrupt_readback) {
        durable[12U] ^= 1U;
    }
    return true;
}

static void make_decision_body(uint8_t body[U5_COTA_ADMIT_BODY_BYTES]) {
    static const size_t hash_offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    memset(body, 0, U5_COTA_ADMIT_BODY_BYTES);
    memcpy(body, "CJD1", 4U);
    put_le32(body + 4U, 7U);
    put_le32(body + 8U, 9000U);
    put_le32(body + 76U, runtime_test_epoch);
    for (size_t index = 0U; index < sizeof(hash_offsets) / sizeof(hash_offsets[0]); ++index) {
        memset(body + hash_offsets[index], (int)(index + 1U), 32U);
    }
    for (size_t index = 0U; index < 2U; ++index) {
        put_le32(body + 240U + 4U * index, 5U);
        put_le32(body + 248U + 4U * index, 5U);
        put_le32(body + 256U + 4U * index, 6U + (uint32_t)index);
    }
}

static size_t snapshot_request(fixture_t *f, uint8_t *wire, uint32_t sequence, uint32_t transaction,
                               const uint8_t *payload, size_t length) {
    u5_cota_frame_t request = {.operation = 2U,
                               .transaction = transaction,
                               .sequence = sequence,
                               .payload = payload,
                               .payload_length = length};
    memcpy(request.session, f->run.owner.hello.session, sizeof(request.session));
    return u5_cota_encode(&request, wire, U5_COTA_FRAME_BYTES);
}

static void drain_snapshot_reply(fixture_t *f, uint32_t now_ms) {
    companion_cota_runtime_poll(&f->run, now_ms + 1U);
    assert(f->run.tx_active);
    companion_cota_runtime_tx_complete(&f->run);
    companion_cota_runtime_poll(&f->run, now_ms + 2U);
    assert(!f->run.recovery && f->run.tx_count == 0U);
}

static size_t health_request(fixture_t *f, uint8_t *wire, uint32_t sequence, uint32_t transaction,
                             const uint8_t *payload, size_t length) {
    u5_cota_frame_t request = {.operation = 9U,
                               .transaction = transaction,
                               .sequence = sequence,
                               .payload = payload,
                               .payload_length = length};
    memcpy(request.session, f->run.owner.hello.session, sizeof(request.session));
    return u5_cota_encode(&request, wire, U5_COTA_FRAME_BYTES);
}

static size_t decide_request(fixture_t *f, uint8_t *wire, uint32_t sequence, uint32_t transaction,
                             const uint8_t *payload, size_t length) {
    u5_cota_frame_t request = {.operation = 10U,
                               .transaction = transaction,
                               .sequence = sequence,
                               .payload = payload,
                               .payload_length = length};
    memcpy(request.session, f->run.owner.hello.session, sizeof(request.session));
    return u5_cota_encode(&request, wire, U5_COTA_FRAME_BYTES);
}

static void poll_decide_request(fixture_t *f, uint32_t now_ms) {
    /* The shared UART owner drains at most 256 bytes per poll; CJD1 needs two. */
    companion_cota_runtime_poll(&f->run, now_ms);
    companion_cota_runtime_poll(&f->run, now_ms + 1U);
}

static void test_decide_requires_exact_durable_readback(void) {
    /* Independent SHA-256 vector for domain including its NUL and the exact
     * make_decision_body() bytes; do not derive the expected ID with TinyCrypt. */
    static const uint8_t expected_rotated[COMPANION_COTA_DECISION_ID_BYTES] = {
        0x10U, 0x3dU, 0xeeU, 0x69U, 0xd0U, 0xe0U, 0xf4U, 0xd7U, 0x21U, 0xeaU, 0x01U,
        0x8dU, 0x8dU, 0x23U, 0x1cU, 0x07U, 0xeeU, 0xb7U, 0x01U, 0x9aU, 0x8aU, 0xe8U,
        0xb6U, 0xc8U, 0x2dU, 0x7fU, 0xa8U, 0x4dU, 0xe1U, 0xb6U, 0x4fU, 0x3cU};
    static const uint8_t expected_initial[COMPANION_COTA_DECISION_ID_BYTES] = {
        0xbcU, 0x15U, 0x08U, 0xc5U, 0xc5U, 0x6eU, 0x0aU, 0xf5U, 0x53U, 0xf4U, 0xcbU,
        0xa9U, 0x61U, 0xd0U, 0x31U, 0x4dU, 0x2fU, 0x8bU, 0x84U, 0x4eU, 0x9aU, 0x22U,
        0xfcU, 0x8aU, 0x79U, 0x66U, 0x62U, 0xf8U, 0x6dU, 0x33U, 0x45U, 0xb5U};
    uint8_t expected[COMPANION_COTA_DECISION_ID_BYTES];
    memcpy(expected, runtime_test_epoch == 0U ? expected_initial : expected_rotated,
           sizeof(expected));
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES], saved[U5_COTA_FRAME_BYTES];
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES], invalid[U5_COTA_ADMIT_BODY_BYTES];
    u5_cota_frame_t response;
    size_t length, saved_length;
    establish(&f);
    make_decision_body(body);
    assert(!companion_cota_runtime_bind_decision(NULL, prepare_decision, &f));
    assert(!companion_cota_runtime_bind_decision(&f.run, NULL, &f));

    length = decide_request(&f, wire, 1U, 7U, body, sizeof(body));
    inject(&f, wire, length);
    poll_decide_request(&f, 60U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload_length == 2U && response.payload[0] == 4U &&
           f.decision_calls == 0U);
    drain_snapshot_reply(&f, 60U);

    f.decision_available = true;
    assert(companion_cota_runtime_bind_decision(&f.run, prepare_decision, &f));
    assert(!companion_cota_runtime_bind_decision(&f.run, prepare_decision, &f));
    length = decide_request(&f, wire, 2U, 7U, body, sizeof(body));
    inject(&f, wire, length);
    poll_decide_request(&f, 80U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.operation == 10U && response.flags == 1U && response.transaction == 7U &&
           response.payload_length == sizeof(expected) &&
           memcmp(response.payload, expected, sizeof(expected)) == 0 && f.decision_calls == 1U);
    saved_length = f.run.owner.incoming.response_length;
    memcpy(saved, f.run.owner.incoming.response, saved_length);
    drain_snapshot_reply(&f, 80U);
    inject(&f, wire, length);
    poll_decide_request(&f, 100U);
    assert(f.decision_calls == 1U && f.run.owner.incoming.response_length == saved_length &&
           memcmp(saved, f.run.owner.incoming.response, saved_length) == 0);
    drain_snapshot_reply(&f, 100U);

    length = decide_request(&f, wire, 3U, 7U, body, 1U);
    inject(&f, wire, length);
    poll_decide_request(&f, 120U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 1U && f.decision_calls == 1U);
    drain_snapshot_reply(&f, 120U);

    memcpy(invalid, body, sizeof(invalid));
    memset(invalid + 80U, 0, 32U);
    length = decide_request(&f, wire, 4U, 7U, invalid, sizeof(invalid));
    inject(&f, wire, length);
    poll_decide_request(&f, 140U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 1U && f.decision_calls == 1U);
    drain_snapshot_reply(&f, 140U);

    length = decide_request(&f, wire, 5U, 8U, body, sizeof(body));
    inject(&f, wire, length);
    poll_decide_request(&f, 160U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 2U && f.decision_calls == 1U);
    drain_snapshot_reply(&f, 160U);

    f.decision_corrupt_readback = true;
    length = decide_request(&f, wire, 6U, 7U, body, sizeof(body));
    inject(&f, wire, length);
    poll_decide_request(&f, 180U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 2U && f.decision_calls == 2U);
    drain_snapshot_reply(&f, 180U);

    f.decision_corrupt_readback = false;
    f.decision_available = false;
    length = decide_request(&f, wire, 7U, 7U, body, sizeof(body));
    inject(&f, wire, length);
    poll_decide_request(&f, 200U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 4U && f.decision_calls == 3U);
    companion_cota_runtime_invalidate(&f.run);
    assert(f.run.recovery && !f.run.decision_bound && f.run.decision_prepare == NULL &&
           !companion_cota_runtime_bind_decision(&f.run, prepare_decision, &f));
}

static void test_health_codec(void) {
    companion_u5_cota_health_t health = {
        .valid_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK,
        .healthy_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK,
        .observed_at_ms = 15U,
        .security_counter = 8U,
        .rollback_floor = 7U,
    };
    companion_u5_cota_health_t decoded = {0};
    uint8_t wire[COMPANION_U5_COTA_HEALTH_BYTES];
    memset(health.package_sha256, 0x77, sizeof(health.package_sha256));
    memset(health.image_sha256, 0x55, sizeof(health.image_sha256));
    assert(companion_u5_cota_health_encode(&health, wire, sizeof(wire)));
    assert(wire[4U] == 1U && wire[6U] == 0U && wire[7U] == 0U &&
           companion_u5_cota_health_decode(wire, sizeof(wire), &decoded));
    assert(decoded.healthy_mask == health.healthy_mask &&
           memcmp(decoded.image_sha256, health.image_sha256, 32U) == 0);
    wire[6U] = 1U;
    assert(!companion_u5_cota_health_decode(wire, sizeof(wire), &decoded));
    wire[6U] = 0U;
    wire[12U] = 0xffU;
    wire[13U] = 1U;
    assert(!companion_u5_cota_health_decode(wire, sizeof(wire), &decoded));
    assert(!companion_u5_cota_health_decode(wire, sizeof(wire) - 1U, &decoded));
    health.valid_mask = 0U;
    assert(!companion_u5_cota_health_encode(&health, wire, sizeof(wire)));
}

static void test_reverse_health_binding_and_replay(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES], saved[U5_COTA_FRAME_BYTES];
    const uint8_t extra = 1U;
    u5_cota_frame_t response;
    companion_u5_cota_health_t decoded;
    size_t length;
    establish(&f);
    length = health_request(&f, wire, 1U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload_length == 2U && response.payload[0] == 4U);
    drain_snapshot_reply(&f, 60U);
    length = health_request(&f, wire, 2U, 7U, &extra, 1U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 1U);
    drain_snapshot_reply(&f, 80U);

    f.snapshot_available = true;
    f.health_available = true;
    f.health_mask = COMPANION_U5_COTA_HEALTH_FACT_MASK;
    assert(companion_cota_runtime_bind_snapshot(&f.run, read_snapshot, &f));
    assert(companion_cota_runtime_bind_health(&f.run, read_health, &f));
    assert(!companion_cota_runtime_bind_health(&f.run, read_health, &f));
    length = health_request(&f, wire, 3U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 100U);
    assert(f.snapshot_calls == 1U && f.health_calls == 1U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.operation == 9U && response.flags == 1U && response.transaction == 7U &&
           response.payload_length == COMPANION_U5_COTA_HEALTH_BYTES &&
           companion_u5_cota_health_decode(response.payload, response.payload_length, &decoded) &&
           decoded.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK);
    const size_t saved_length = f.run.owner.incoming.response_length;
    memcpy(saved, f.run.owner.incoming.response, saved_length);
    drain_snapshot_reply(&f, 100U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 120U);
    assert(f.snapshot_calls == 1U && f.health_calls == 1U &&
           f.run.owner.incoming.response_length == saved_length &&
           memcmp(saved, f.run.owner.incoming.response, saved_length) == 0);
    drain_snapshot_reply(&f, 120U);

    f.health_mask &= ~COMPANION_U5_COTA_HEALTH_POWER;
    length = health_request(&f, wire, 4U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 140U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 1U &&
           companion_u5_cota_health_decode(response.payload, response.payload_length, &decoded) &&
           (decoded.healthy_mask & COMPANION_U5_COTA_HEALTH_POWER) == 0U);
    drain_snapshot_reply(&f, 140U);

    f.health_mismatch = true;
    length = health_request(&f, wire, 5U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 160U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 2U);
    drain_snapshot_reply(&f, 160U);

    f.health_mismatch = false;
    f.health_invalid = true;
    length = health_request(&f, wire, 6U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 180U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 4U);
    drain_snapshot_reply(&f, 180U);

    f.health_invalid = false;
    f.health_stale = true;
    length = health_request(&f, wire, 7U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 1200U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 4U);
    drain_snapshot_reply(&f, 1200U);

    f.health_stale = false;
    length = health_request(&f, wire, 8U, 8U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 1220U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 2U && f.health_calls == 5U);
}

static void test_reverse_snapshot_unbound_and_malformed(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES];
    const uint8_t extra = 1U;
    u5_cota_frame_t response;
    establish(&f);
    size_t length = snapshot_request(&f, wire, 1U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.operation == 2U && response.flags == 3U && response.payload_length == 2U &&
           response.payload[0] == 4U && response.payload[1] == 0U);
    drain_snapshot_reply(&f, 60U);

    length = snapshot_request(&f, wire, 2U, 7U, &extra, sizeof(extra));
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.flags == 3U && response.payload_length == 2U && response.payload[0] == 1U &&
           response.payload[1] == 0U && f.snapshot_calls == 0U);
    drain_snapshot_reply(&f, 80U);

    length = snapshot_request(&f, wire, 3U, 0U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 100U);
    assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.flags == 3U && response.payload_length == 2U && response.payload[0] == 4U &&
           response.payload[1] == 0U && f.snapshot_calls == 0U);
}

static void test_authenticated_durable_state_route(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t request = {.operation = 17U, .sequence = 1U};
    u5_cota_frame_t response;
    establish(&f);
    memset(f.durable_state, 0x5a, sizeof(f.durable_state));
    f.durable_state_available = true;
    assert(companion_cota_runtime_bind_durable_state(&f.run, read_durable_state, &f));
    assert(!companion_cota_runtime_bind_durable_state(&f.run, read_durable_state, &f));
    memcpy(request.session, f.run.owner.hello.session, sizeof(request.session));
    size_t length = u5_cota_encode(&request, wire, sizeof(wire));
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(!f.run.recovery && f.durable_state_calls == 1U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.operation == 17U && response.flags == 1U && response.transaction == 0U &&
           response.payload_length == COMPANION_COTA_DURABLE_STATE_BYTES &&
           memcmp(response.payload, f.durable_state, sizeof(f.durable_state)) == 0);
    drain_snapshot_reply(&f, 60U);

    request.sequence = 2U;
    request.transaction = 1U;
    length = u5_cota_encode(&request, wire, sizeof(wire));
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(!f.run.recovery && f.durable_state_calls == 1U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload_length == 2U && response.payload[0] == 1U);
}

static void test_first_source_snapshot_and_replay(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES], saved[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t response;
    companion_u5_cota_snapshot_t decoded;
    establish(&f);
    f.snapshot_available = true;
    f.snapshot_source_available = true;
    assert(companion_cota_runtime_bind_snapshot(&f.run, read_snapshot, &f));
    size_t length = snapshot_request(&f, wire, 1U, 0U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(f.snapshot_calls == 1U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 1U && response.transaction == 0U &&
           companion_u5_cota_snapshot_decode(response.payload, response.payload_length, &decoded));
    assert(decoded.flags ==
               (COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT) &&
           decoded.active_transaction == 0U && decoded.trial_attempts == 0U &&
           decoded.active_package_sha256[0] == 0U && decoded.durable_decision_sha256[0] == 0U);
    const size_t saved_length = f.run.owner.incoming.response_length;
    memcpy(saved, f.run.owner.incoming.response, saved_length);
    drain_snapshot_reply(&f, 60U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(f.snapshot_calls == 1U && f.run.owner.incoming.response_length == saved_length &&
           memcmp(saved, f.run.owner.incoming.response, saved_length) == 0);
    drain_snapshot_reply(&f, 80U);

    f.snapshot_source_available = false;
    length = snapshot_request(&f, wire, 2U, 0U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 100U);
    assert(f.snapshot_calls == 2U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 4U);
    drain_snapshot_reply(&f, 100U);

    f.snapshot_source_available = true;
    f.snapshot_candidate = true;
    length = snapshot_request(&f, wire, 3U, 0U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 120U);
    assert(f.snapshot_calls == 3U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 2U);
    drain_snapshot_reply(&f, 120U);

    f.snapshot_candidate = false;
    f.snapshot_source_wrong_active = true;
    length = snapshot_request(&f, wire, 4U, 0U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 140U);
    assert(f.snapshot_calls == 4U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 2U);
}

static void test_reverse_snapshot_binding_and_replay(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES], saved[U5_COTA_FRAME_BYTES];
    u5_cota_frame_t response;
    companion_u5_cota_snapshot_t decoded;
    establish(&f);
    f.snapshot_available = true;
    assert(companion_cota_runtime_bind_snapshot(&f.run, read_snapshot, &f));
    assert(companion_cota_runtime_bind_snapshot_error_class(&f.run, read_snapshot_error_class));
    assert(!companion_cota_runtime_bind_snapshot(&f.run, read_snapshot, &f));
    size_t length = snapshot_request(&f, wire, 1U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(f.snapshot_calls == 1U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response));
    assert(response.operation == 2U && response.flags == 1U && response.transaction == 7U &&
           response.sequence == 1U && response.payload_length == COMPANION_U5_COTA_SNAPSHOT_BYTES &&
           companion_u5_cota_snapshot_decode(response.payload, response.payload_length, &decoded));
    assert(decoded.active_transaction == 7U && !decoded.candidate_running);
    memcpy(saved, f.run.owner.incoming.response, f.run.owner.incoming.response_length);
    const size_t saved_length = f.run.owner.incoming.response_length;
    drain_snapshot_reply(&f, 60U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(f.snapshot_calls == 1U && f.run.owner.incoming.response_length == saved_length &&
           memcmp(saved, f.run.owner.incoming.response, saved_length) == 0);
    drain_snapshot_reply(&f, 80U);

    length = snapshot_request(&f, wire, 2U, 8U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 100U);
    assert(f.snapshot_calls == 2U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload_length == 2U && response.payload[0] == 2U);
    drain_snapshot_reply(&f, 100U);
    f.snapshot_available = false;
    length = snapshot_request(&f, wire, 3U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 120U);
    assert(f.snapshot_calls == 3U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 4U);
    drain_snapshot_reply(&f, 120U);
    f.snapshot_available = true;
    f.snapshot_candidate = true;
    length = snapshot_request(&f, wire, 4U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 140U);
    assert(f.snapshot_calls == 4U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 1U &&
           companion_u5_cota_snapshot_decode(response.payload, response.payload_length, &decoded) &&
           decoded.candidate_running && decoded.trial_attempts == 1U);
    drain_snapshot_reply(&f, 140U);
    f.snapshot_invalid = true;
    length = snapshot_request(&f, wire, 5U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 160U);
    assert(f.snapshot_calls == 5U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.payload[0] == 4U);
    drain_snapshot_reply(&f, 160U);
    f.snapshot_error_class = 2U;
    length = snapshot_request(&f, wire, 6U, 0U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 180U);
    assert(f.snapshot_calls == 6U &&
           u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                          &response) &&
           response.flags == 3U && response.transaction == 0U && response.payload_length == 2U &&
           response.payload[0] == 2U && response.payload[1] == 0U);
    drain_snapshot_reply(&f, 180U);
}

static void test_reverse_snapshot_while_outbound_snapshot_waits(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_FRAME_BYTES], outbound_wire[U5_COTA_FRAME_BYTES];
    uint8_t inbound_response[U5_COTA_FRAME_BYTES];
    const uint8_t unavailable[2] = {4U, 0U};
    u5_cota_frame_t outbound;
    u5_cota_frame_t response;
    uint8_t reason = 0U;
    establish(&f);
    f.snapshot_available = true;
    assert(companion_cota_runtime_bind_snapshot(&f.run, read_snapshot, &f));
    assert(u5_cota_session_owner_snapshot_start(&f.run.owner, 7U, 100U));
    companion_cota_runtime_poll(&f.run, 60U);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(u5_cota_decode(f.active, f.active_length, &outbound));
    assert(outbound.operation == 2U && outbound.flags == 0U && outbound.transaction == 7U &&
           outbound.payload_length == 0U);
    const size_t outbound_length = f.active_length;
    memcpy(outbound_wire, f.active, outbound_length);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 81U);

    size_t length = snapshot_request(&f, wire, 1U, 7U, NULL, 0U);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 100U);
    assert(!f.run.recovery && f.snapshot_calls == 1U &&
           f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT);
    const size_t inbound_length = f.run.owner.incoming.response_length;
    memcpy(inbound_response, f.run.owner.incoming.response, inbound_length);
    companion_cota_runtime_poll(&f.run, 101U);
    assert(u5_cota_decode(f.active, f.active_length, &response) && response.operation == 2U &&
           response.flags == 1U && response.payload_length == COMPANION_U5_COTA_SNAPSHOT_BYTES);

    assert(u5_cota_decode(outbound_wire, outbound_length, &outbound));
    outbound.flags = 3U;
    outbound.payload = unavailable;
    outbound.payload_length = sizeof(unavailable);
    length = u5_cota_encode(&outbound, wire, sizeof(wire));
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 120U);
    assert(!f.run.recovery && f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_ERROR &&
           f.run.owner.incoming.response_length == inbound_length &&
           memcmp(f.run.owner.incoming.response, inbound_response, inbound_length) == 0 &&
           u5_cota_session_owner_snapshot_reject_take(&f.run.owner, 7U, &reason) && reason == 4U &&
           f.snapshot_calls == 1U);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 121U);
    assert(!f.run.recovery && f.run.tx_count == 0U);
}

static size_t admit_request(fixture_t *f, uint8_t *wire) {
    uint8_t payload[U5_COTA_ADMIT_REQUEST_BYTES] = {'C', 'A', 'D', '1', 1U};
    memset(payload + 8U, 0x33, 32U);
    put_le32(payload + 40U, 9000U);
    put_le32(payload + 44U, runtime_test_epoch);
    memset(payload + 48U, 0x22, 32U);
    u5_cota_frame_t frame = {.operation = 3U,
                             .transaction = 7U,
                             .sequence = 1U,
                             .payload = payload,
                             .payload_length = sizeof(payload)};
    memcpy(frame.session, f->run.owner.hello.session, sizeof(frame.session));
    return u5_cota_encode(&frame, wire, 548U);
}

static bool source_ready(void *context) { return ((fixture_t *)context)->source_ready; }

static bool release_source(void *context) {
    fixture_t *f = context;
    if (f->durable_admission)
        return false;
    f->source_ready = true;
    return true;
}

static bool source_prepare(void *context, const companion_u5_cota_snapshot_t *peer,
                           const u5_cota_snapshot_provenance_t *provenance, uint32_t now_ms,
                           companion_cota_runtime_admit_config_t *config) {
    fixture_t *f = context;
    ++f->source_prepare_calls;
    f->source_provenance = *provenance;
    assert(peer->trust_epoch == runtime_test_epoch && provenance->received_at_ms <= now_ms);
    if (!f->source_accept) {
        return false;
    }
    if (peer->version[0] != '\0')
        memcpy(f->policy.current_version[1], peer->version, sizeof(peer->version));
    *config = (companion_cota_runtime_admit_config_t){
        .policy = &f->policy,
        .workspace = &f->workspace,
        .policy_epoch = runtime_test_epoch,
        .read_timeout_ms = 100U,
        .deadline_ms = 5000U,
        .eligible = admit_eligible,
        .build_body = admit_build_body,
        .publish = admit_publish,
        .abort = admit_abort,
        .release_unpersisted = release_source,
        .context = f,
    };
    memset(config->policy_sha256, 0x22, sizeof(config->policy_sha256));
    return true;
}

static void test_source_policy_bootstrap_and_faults(void) {
    for (unsigned mode = 0U; mode < 8U; ++mode) {
        fixture_t f;
        u5_cota_frame_t response;
        uint8_t wire[548], payload[COMPANION_U5_COTA_SNAPSHOT_BYTES];
        size_t length;
        companion_u5_cota_snapshot_t peer = {
            .flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
            .security_counter = 7U,
            .rollback_floor = 7U,
            .trust_epoch = runtime_test_epoch,
            .observed_timestamp_ms = 1U,
            .hardware = "ESP32-S3-N16R8",
            .version = "s3-measured",
        };
        memset(peer.image_sha256, 0x11, sizeof(peer.image_sha256));
        memset(peer.trust_sha256, 0x22, sizeof(peer.trust_sha256));
        establish(&f);
        init_admit_policy(&f);
        assert(!companion_cota_runtime_bind_source_policy(&f.run, NULL, source_prepare, &f));
        assert(!companion_cota_runtime_bind_source_policy(&f.run, source_ready, NULL, &f));
        assert(companion_cota_runtime_bind_source_policy(&f.run, source_ready, source_prepare, &f));
        assert(
            !companion_cota_runtime_bind_source_policy(&f.run, source_ready, source_prepare, &f));
        companion_cota_runtime_poll(&f.run, 50U);
        assert(!f.run.source_requested && !f.run.admit_bound);
        f.source_ready = true;
        f.source_accept = mode != 2U;
        companion_cota_runtime_poll(&f.run, 60U);
        assert(f.run.source_requested);
        companion_cota_runtime_poll(&f.run, 61U);
        companion_cota_runtime_poll(&f.run, 62U);
        assert(f.run.tx_active && u5_cota_decode(f.active, f.active_length, &response));
        assert(response.operation == 2U && response.transaction == 0U && response.flags == 0U &&
               response.payload_length == 0U);
        companion_cota_runtime_tx_complete(&f.run);
        companion_cota_runtime_poll(&f.run, 63U);
        if (mode == 3U) {
            peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                          COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
            peer.flags &= ~COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
            peer.candidate_running = true;
            peer.active_transaction = 7U;
            peer.trial_attempts = 1U;
            memset(peer.active_package_sha256, 0x33, sizeof(peer.active_package_sha256));
        }
        assert(companion_u5_cota_snapshot_encode(&peer, payload, sizeof(payload), &length));
        response.flags = mode == 1U ? 3U : 1U;
        response.payload = payload;
        response.payload_length = length;
        if (mode == 1U) {
            payload[0] = 4U;
            payload[1] = 0U;
            response.payload_length = 2U;
        } else if (mode == 4U) {
            payload[0] ^= 1U;
        } else if (mode == 5U) {
            ++response.sequence;
        } else if (mode == 6U) {
            response.session[0] ^= 1U;
        }
        length = u5_cota_encode(&response, wire, sizeof(wire));
        inject(&f, wire, length);
        if (mode == 7U) {
            assert(u5_cota_session_owner_poll(&f.run.owner, 70U));
            assert(u5_cota_session_owner_poll(&f.run.owner, 71U));
            companion_cota_runtime_poll(&f.run, 6000U);
        } else {
            companion_cota_runtime_poll(&f.run, 70U);
            companion_cota_runtime_poll(&f.run, 71U);
        }
        assert(f.run.admit_bound == (mode == 0U));
        assert(f.run.recovery == (mode >= 4U));
        assert(f.source_prepare_calls == ((mode == 0U || mode == 2U) ? 1U : 0U));
        assert(f.admit_publish_calls == 0U && f.admit_body_calls == 0U && !f.peer_facts.present);
        if (mode == 0U) {
            assert(f.source_provenance.received_at_ms == 71U &&
                   f.source_provenance.request_sequence == response.sequence);
            inject(&f, wire, length);
            companion_cota_runtime_poll(&f.run, 72U);
            companion_cota_runtime_poll(&f.run, 73U);
            assert(!f.run.recovery && f.source_prepare_calls == 1U);
        } else if (mode < 4U) {
            companion_cota_runtime_poll(&f.run, 999U);
            assert(!f.run.source_requested);
            companion_cota_runtime_poll(&f.run, 1071U);
            assert(f.run.source_requested && !f.run.admit_bound);
        }
    }
}

static void test_admit_binding_rejects_incomplete_config(void) {
    /* Every missing policy or callback must keep ADMIT unbound and fail closed. */
    for (unsigned mode = 0U; mode < 10U; ++mode) {
        fixture_t f;
        setup(&f);
        init_admit_policy(&f);
        companion_cota_runtime_admit_config_t config = {
            .policy = &f.policy,
            .workspace = &f.workspace,
            .policy_epoch = runtime_test_epoch,
            .read_timeout_ms = 100U,
            .deadline_ms = 5000U,
            .eligible = admit_eligible,
            .build_body = admit_build_body,
            .publish = admit_publish,
            .abort = admit_abort,
            .context = &f,
        };
        memset(config.policy_sha256, 0x22, sizeof(config.policy_sha256));
        switch (mode) {
        case 0U:
            config.policy = NULL;
            break;
        case 1U:
            config.workspace = NULL;
            break;
        case 2U:
            memset(config.policy_sha256, 0, sizeof(config.policy_sha256));
            break;
        case 3U:
            f.run.peer_facts = NULL;
            break;
        case 4U:
            config.deadline_ms = 0U;
            break;
        case 5U:
            config.read_timeout_ms = 0U;
            break;
        case 6U:
            config.eligible = NULL;
            break;
        case 7U:
            config.build_body = NULL;
            break;
        case 8U:
            config.publish = NULL;
            break;
        default:
            config.abort = NULL;
            break;
        }
        assert(!companion_cota_runtime_bind_admit(&f.run, &config));
        assert(!f.run.admit_bound && !f.run.admit.initialized);
    }
}

static void test_admit_binding_and_incremental_read(void) {
    fixture_t f;
    uint8_t wire[548], read_request[548], invalid_data[512];
    size_t n;
    setup(&f);
    init_admit_policy(&f);
    companion_cota_runtime_admit_config_t config = {
        .policy = &f.policy,
        .workspace = &f.workspace,
        .policy_epoch = runtime_test_epoch,
        .read_timeout_ms = 100U,
        .deadline_ms = 5000U,
        .eligible = admit_eligible,
        .build_body = admit_build_body,
        .publish = admit_publish,
        .abort = admit_abort,
        .context = &f,
    };
    memset(config.policy_sha256, 0x22, sizeof(config.policy_sha256));
    assert(companion_cota_runtime_bind_admit(&f.run, &config));
    assert(!companion_cota_runtime_bind_admit(&f.run, &config));

    n = hello(wire, 0x72);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 0U);
    companion_cota_runtime_poll(&f.run, 20U);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 40U);
    assert(f.run.owner.state == U5_COTA_OWNER_ACTIVE && !f.run.recovery);

    n = admit_request(&f, wire);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(f.admit_eligible_calls == 1U && f.run.admit.selected_valid && f.starts == 1U);
    companion_cota_runtime_poll(&f.run, 80U);
    assert(f.starts == 2U && f.run.admit_read_pending && f.run.admit_offset == 0U);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 100U);
    assert(f.starts == 2U && f.run.admit_read_pending);
    companion_cota_runtime_poll(&f.run, 120U);
    assert(f.starts == 3U && f.run.admit_read_pending);
    memcpy(read_request, f.active, f.active_length);
    u5_cota_frame_t request;
    assert(u5_cota_decode(read_request, f.active_length, &request));
    assert(request.operation == 4U && request.payload_length == 44U && request.payload[40] == 0U &&
           request.payload[41] == 2U);

    memset(invalid_data, 0, sizeof(invalid_data));
    request.flags = 1U;
    request.payload = invalid_data;
    request.payload_length = sizeof(invalid_data);
    n = u5_cota_encode(&request, wire, sizeof(wire));
    inject(&f, wire, n);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 140U);
    companion_cota_runtime_poll(&f.run, 160U);
    companion_cota_runtime_poll(&f.run, 180U);
    assert(!f.run.recovery && f.run.owner.state == U5_COTA_OWNER_ACTIVE);
    assert(f.run.admit.progress.state == U5_COTA_ADMIT_REJECTED &&
           f.run.admit.progress.reason == U5_COTA_ADMIT_PACKAGE_INVALID);
    assert(f.admit_abort_calls == 1U && f.admit_body_calls == 0U && f.admit_publish_calls == 0U);
}
static void test_admit_waits_for_current_snapshot(void) {
    fixture_t f;
    uint8_t wire[548];
    size_t n;
    u5_cota_frame_t request;
    companion_u5_cota_snapshot_t snapshot = {0};
    uint8_t payload[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    size_t payload_length = 0U;
    companion_cota_runtime_admit_config_t config;

    establish(&f);
    init_admit_policy(&f);
    config = (companion_cota_runtime_admit_config_t){
        .policy = &f.policy,
        .workspace = &f.workspace,
        .policy_epoch = runtime_test_epoch,
        .read_timeout_ms = 100U,
        .deadline_ms = 5000U,
        .eligible = admit_eligible,
        .build_body = admit_build_body,
        .publish = admit_publish,
        .abort = admit_abort,
        .context = &f,
    };
    memset(config.policy_sha256, 0x22, sizeof(config.policy_sha256));
    assert(companion_cota_runtime_bind_admit(&f.run, &config));
    assert(
        companion_u5_cota_peer_facts_set_active_session(&f.peer_facts, f.run.owner.hello.session));
    companion_u5_cota_peer_facts_set_now(&f.peer_facts, 160U);

    n = admit_request(&f, wire);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 60U);
    assert(f.run.admit.selected_valid && f.admit_body_calls == 0U);
    memset(f.run.admit_manifest.manifest_sha256, 0x44,
           sizeof(f.run.admit_manifest.manifest_sha256));
    f.run.admit_manifest_ready = true;
    companion_cota_runtime_poll(&f.run, 80U);
    assert(f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT && f.admit_body_calls == 0U);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 100U);
    companion_cota_runtime_poll(&f.run, 120U);
    assert(u5_cota_decode(f.active, f.active_length, &request));
    assert(request.operation == 2U && request.transaction == 7U && request.payload_length == 0U);

    snapshot.flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    snapshot.security_counter = 8U;
    snapshot.rollback_floor = 7U;
    snapshot.trust_epoch = runtime_test_epoch;
    snapshot.observed_timestamp_ms = 1U;
    memset(snapshot.image_sha256, 0x55, sizeof(snapshot.image_sha256));
    memset(snapshot.trust_sha256, 0x66, sizeof(snapshot.trust_sha256));
    memset(snapshot.durable_decision_sha256, 0x77, sizeof(snapshot.durable_decision_sha256));
    memcpy(snapshot.hardware, "ESP32-S3", sizeof("ESP32-S3"));
    memcpy(snapshot.version, "s3-1.0.0", sizeof("s3-1.0.0"));
    assert(companion_u5_cota_snapshot_encode(&snapshot, payload, sizeof(payload), &payload_length));
    request.flags = 1U;
    request.payload = payload;
    request.payload_length = payload_length;
    n = u5_cota_encode(&request, wire, sizeof(wire));
    companion_cota_runtime_tx_complete(&f.run);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 140U);
    assert(f.admit_body_calls == 0U);
    companion_cota_runtime_poll(&f.run, 160U);
    assert(f.admit_body_calls == 1U && f.peer_facts.present);
    assert(f.run.admit.progress.state == U5_COTA_ADMIT_REJECTED &&
           f.run.admit.progress.reason == 5U && !f.run.recovery);
}
static size_t probe(fixture_t *f, uint8_t *wire, uint32_t sequence) {
    static const uint8_t payload[] = {'C', 'P', 'Q', '1'};
    u5_cota_frame_t frame = {.operation = U5_COTA_OP_SESSION_PROBE,
                             .sequence = sequence,
                             .payload = payload,
                             .payload_length = sizeof(payload)};
    memcpy(frame.session, f->run.owner.hello.session, sizeof(frame.session));
    return u5_cota_encode(&frame, wire, 548);
}
static void fix_crc(uint8_t *wire, size_t n) {
    uint32_t crc = u5_cota_crc32(wire, n - 4);
    for (unsigned i = 0; i < 4; ++i)
        wire[n - 4 + i] = (uint8_t)(crc >> (8 * i));
}
static void test_probe_replay_and_isolation(void) {
    fixture_t f;
    establish(&f);
    uint8_t wire[548], saved[40], session[16];
    memcpy(session, f.run.owner.hello.session, sizeof(session));
    u5_cota_reader_t reader = f.run.owner.reader;
    u5_cota_tx_window_t outgoing = f.run.owner.outgoing;
    size_t n = probe(&f, wire, 1);
    assert(n == 40);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 60);
    companion_cota_runtime_poll(&f.run, 80);
    assert(!f.run.recovery && f.active_length == 40);
    u5_cota_frame_t response;
    assert(u5_cota_decode(f.active, f.active_length, &response));
    assert(response.operation == U5_COTA_OP_SESSION_PROBE && response.flags == 1 &&
           response.transaction == 0 && response.sequence == 1 &&
           memcmp(response.payload, "CPR1", 4) == 0);
    memcpy(saved, f.active, sizeof(saved));
    companion_cota_runtime_tx_complete(&f.run);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 100);
    companion_cota_runtime_poll(&f.run, 120);
    assert(!f.run.recovery && memcmp(saved, f.active, sizeof(saved)) == 0);
    companion_cota_runtime_tx_complete(&f.run);
    n = probe(&f, wire, 2);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 140);
    companion_cota_runtime_poll(&f.run, 160);
    assert(!f.run.recovery && u5_cota_decode(f.active, f.active_length, &response));
    assert(response.sequence == 2);
    assert(memcmp(session, f.run.owner.hello.session, sizeof(session)) == 0);
    assert(memcmp(&reader, &f.run.owner.reader, sizeof(reader)) == 0);
    assert(memcmp(&outgoing, &f.run.owner.outgoing, sizeof(outgoing)) == 0);
    /* Neither the read engine nor opposite-direction request state is touched. */
    companion_cota_runtime_tx_complete(&f.run);
    n = probe(&f, wire, 1);
    inject(&f, wire, n);
    companion_cota_runtime_poll(&f.run, 180);
    assert(f.run.recovery); /* old sequence cannot act as a new probe */
}
static void test_probe_invalid_and_reboot(void) {
    for (unsigned mode = 0; mode < 9; ++mode) {
        fixture_t f;
        establish(&f);
        uint8_t wire[548];
        size_t n = probe(&f, wire, 1);
        switch (mode) {
        case 0:
            wire[8] = 1;
            break; /* transaction */
        case 1:
            wire[32] = 'X';
            break;
        case 2:
            wire[5] = 3;
            break; /* error response not defined */
        case 3:
            memset(wire + 12, 0, 16);
            break;
        case 4:
            wire[12] ^= 1;
            break; /* stale/wrong session */
        case 5:
            wire[28] = 2;
            break; /* sequence gap */
        case 6:
            wire[5] = 1;
            wire[34] = 'R';
            break; /* unsolicited response */
        case 7:
            setup(&f);
            break; /* reboot cannot retain old session */
        default:
            wire[n - 1] ^= 1;
            break;
        }
        if (mode != 8)
            fix_crc(wire, n);
        inject(&f, wire, n);
        unsigned before = f.starts;
        companion_cota_runtime_poll(&f.run, 60);
        assert(f.run.recovery && f.starts == before && f.run.owner.incoming.request_length == 0);
    }
}
static unsigned install_reads;
static bool install_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    (void)context;
    (void)offset;
    ++install_reads;
    memset(bytes, 0xff, length);
    return true;
}
static bool install_erase_page(void *context, uint32_t offset) {
    (void)context;
    (void)offset;
    assert(false); /* This test must never reach a write or erase callback. */
    return false;
}
static bool install_erase(void *context, uint32_t address, uint32_t bytes) {
    (void)bytes;
    return install_erase_page(context, address);
}
static bool install_write(void *context, uint32_t address, const uint8_t *bytes, size_t length) {
    (void)bytes;
    (void)length;
    return install_erase_page(context, address);
}
static bool install_fact(void *context) {
    (void)context;
    return true;
}
static bool install_validate(void *context, const companion_u5_cota_image_identity_t *identity) {
    (void)context;
    (void)identity;
    assert(false);
    return false;
}
static companion_u5_cota_trial_boot_state_t
install_trial_boot_state(void *context, const companion_u5_cota_image_identity_t *identity) {
    (void)context;
    (void)identity;
    return COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
}
static void install_reset(void *context) {
    (void)context;
    assert(false);
}
static bool count_resume_lookup(void *context, uint32_t transaction,
                                const companion_u5_cota_snapshot_t *peer,
                                companion_u5_cota_image_identity_t *identity) {
    unsigned *lookups = context;
    assert(transaction == 7U && peer != NULL && identity != NULL);
    ++*lookups;
    return false;
}
static void test_install_resume_auth_and_snapshot_age(void) {
    for (unsigned scenario = 0U; scenario < 3U; ++scenario) {
        fixture_t f;
        unsigned lookups = 0U;
        if (scenario == 0U) {
            establish(&f);
        } else {
            establish_authenticated(&f);
        }
        const companion_u5_cota_install_owner_config_t config = {
            .journal_storage = {.read = install_read,
                                .erase_page = install_erase_page,
                                .program = install_write,
                                .read_image = install_read},
            .staging_backend = {.erase = install_erase,
                                .write = install_write,
                                .read = install_read},
            .stable_power = install_fact,
            .safety_ok = install_fact,
            .validate_boot_image = install_validate,
            .arm_trial = install_validate,
            .trial_boot_state = install_trial_boot_state,
            .request_reset = install_reset,
            .resume_admission = count_resume_lookup,
            .resume_context = &lookups};
        assert(companion_cota_runtime_bind_install(&f.run, &config));
        uint8_t begin[112] = {0};
        memcpy(begin, "CIB1", 4U);
        begin[4] = begin[5] = 1U;
        put_le32(begin + 8U, 496U);
        put_le32(begin + 12U, 2U);
        memset(begin + 16U, 0x35, sizeof(begin) - 16U);
        u5_cota_frame_t response;
        install_reads = 0U;
        const bool replied = exchange_trust_request(&f, 5U, 1U, begin, sizeof(begin), &response);
        if (scenario == 0U) {
            assert(replied && response.flags == 3U && !f.run.install_probe_pending);
        } else {
            assert(!replied && f.run.install_probe_pending &&
                   f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT);
            companion_u5_cota_snapshot_t peer = {.flags = 7U,
                                                 .security_counter = 2U,
                                                 .rollback_floor = 2U,
                                                 .trust_epoch = 1U,
                                                 .observed_timestamp_ms = 1U,
                                                 .hardware = "ESP32-S3-N16R8",
                                                 .version = "s3-measured"};
            uint8_t body[COMPANION_U5_COTA_SNAPSHOT_BYTES], wire[U5_COTA_MAX_FRAME_BYTES];
            size_t size = 0U;
            memset(peer.image_sha256, 0x11, sizeof(peer.image_sha256));
            memset(peer.trust_sha256, 0x22, sizeof(peer.trust_sha256));
            assert(companion_u5_cota_snapshot_encode(&peer, body, sizeof(body), &size));
            u5_cota_auth_frame_t reply = {.operation = 2U,
                                          .flags = 1U,
                                          .transaction = 7U,
                                          .sequence = f.run.owner.snapshot_request_sequence,
                                          .payload = body,
                                          .payload_length = size};
            assert(u5_cota_session_owner_session(&f.run.owner, reply.session));
            size = u5_cota_auth_encode(&reply, f.run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5,
                                       wire, sizeof(wire));
            assert(size != 0U);
            inject(&f, wire, size);
            for (unsigned n = 0U; n < 3U && f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT;
                 ++n) {
                assert(u5_cota_session_owner_poll(&f.run.owner, 1040U));
            }
            assert(f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_READY);
            /* Pause the consumer after the authenticated UART owner timestamps the reply. */
            if (f.run.tx_active) {
                companion_cota_runtime_tx_complete(&f.run);
            }
            companion_cota_runtime_poll(&f.run, 1040U + COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS +
                                                    (scenario == 2U ? 1U : 0U));
            assert(!f.run.install_probe_pending && f.run.owner.incoming.response_length != 0U);
        }
        assert(lookups == (scenario == 1U ? 1U : 0U));
        assert(!f.run.install_admission_bound && !f.run.install.start_requested &&
               install_reads == 0U);
    }
}
static void test_invalidate_suspends_install(void) {
    for (unsigned pending = 0U; pending < 2U; ++pending) {
        fixture_t f;
        setup(&f);
        install_reads = 0U;
        const companion_u5_cota_install_owner_config_t config = {
            .journal_storage = {.read = install_read,
                                .erase_page = install_erase_page,
                                .program = install_write,
                                .read_image = install_read},
            .staging_backend = {.erase = install_erase,
                                .write = install_write,
                                .read = install_read},
            .stable_power = install_fact,
            .safety_ok = install_fact,
            .validate_boot_image = install_validate,
            .arm_trial = install_validate,
            .trial_boot_state = install_trial_boot_state,
            .request_reset = install_reset};
        companion_u5_cota_image_identity_t identity = {.image_bytes = 496U, .security_counter = 1U};
        memset(identity.manifest_sha256, 1, 32U);
        memset(identity.admission_sha256, 2, 32U);
        memset(identity.image_sha256, 3, 32U);
        assert(companion_cota_runtime_bind_install(&f.run, &config));
        assert(companion_u5_cota_install_owner_bind_admission(&f.run.install, 7U, &identity));
        uint8_t request[112] = {0}, response[48], flags;
        size_t length;
        memcpy(request, "CIB1", 4U);
        request[4] = 1U;
        request[5] = 1U;
        put_le32(request + 8U, identity.image_bytes);
        put_le32(request + 12U, identity.security_counter);
        memcpy(request + 16U, identity.manifest_sha256, 32U);
        memcpy(request + 48U, identity.admission_sha256, 32U);
        memcpy(request + 80U, identity.image_sha256, 32U);
        assert(companion_u5_cota_install_owner_handle(&f.run.install, 5U, 7U, request,
                                                      sizeof(request), response, sizeof(response),
                                                      &length, &flags));
        assert(flags == 1U && f.run.install.start_requested && install_reads == 0U);
        if (pending) {
            unsigned steps = 0U;
            while (f.run.install.state == COMPANION_U5_COTA_INSTALL_RECOVERING) {
                assert(++steps < 300U);
                assert(companion_u5_cota_install_owner_poll(&f.run.install));
            }
            assert(f.run.install.state == COMPANION_U5_COTA_INSTALL_BEGIN_PENDING);
        }
        const unsigned reads_before = install_reads;
        companion_cota_runtime_invalidate(&f.run);
        assert(!f.run.install.admission_bound && !f.run.install.start_requested);
        assert(f.run.install.state == COMPANION_U5_COTA_INSTALL_IDLE);
        companion_cota_runtime_poll(&f.run, 20U);
        companion_u5_s3_uart_adapter_reset_receive(&f.uart);
        assert(companion_cota_runtime_recovered(&f.run));
        companion_cota_runtime_poll(&f.run, 40U);
        assert(install_reads == reads_before && !f.run.install.admission_bound);
    }
}
typedef struct {
    uint8_t journal[COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES];
    uint8_t image[16];
    companion_u5_cota_trial_boot_state_t boot_state;
    bool power_blocked, safety_blocked, reset_blocked;
    companion_u5_s3_uart_adapter_t *reset_rx;
    unsigned arms, resets;
} trial_fixture_t;

static trial_fixture_t trial;

static bool trial_read_journal(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    trial_fixture_t *store = context;
    if (offset > sizeof(store->journal) || length > sizeof(store->journal) - offset)
        return false;
    memcpy(bytes, store->journal + offset, length);
    return true;
}
static bool trial_erase_journal(void *context, uint32_t offset) {
    trial_fixture_t *store = context;
    if (offset % COMPANION_U5_OTA_FLASH_PAGE_BYTES != 0U ||
        offset > sizeof(store->journal) - COMPANION_U5_OTA_FLASH_PAGE_BYTES)
        return false;
    memset(store->journal + offset, 0xff, COMPANION_U5_OTA_FLASH_PAGE_BYTES);
    return true;
}
static bool trial_program_journal(void *context, uint32_t offset, const uint8_t *bytes,
                                  size_t length) {
    trial_fixture_t *store = context;
    if (offset > sizeof(store->journal) || length > sizeof(store->journal) - offset ||
        offset % 16U != 0U || length % 16U != 0U)
        return false;
    for (size_t index = 0U; index < length; ++index) {
        if (store->journal[offset + index] != UINT8_MAX)
            return false;
    }
    memcpy(store->journal + offset, bytes, length);
    return true;
}
static bool trial_read_image(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    trial_fixture_t *store = context;
    if (offset > sizeof(store->image) || length > sizeof(store->image) - offset)
        return false;
    memcpy(bytes, store->image + offset, length);
    return true;
}
static bool trial_validate(void *context, const companion_u5_cota_image_identity_t *identity) {
    return context == &trial && identity != NULL;
}
static bool trial_arm(void *context, const companion_u5_cota_image_identity_t *identity) {
    if (context != &trial || identity == NULL)
        return false;
    ++trial.arms;
    return true;
}
static companion_u5_cota_trial_boot_state_t
trial_boot_state(void *context, const companion_u5_cota_image_identity_t *identity) {
    return context == &trial && identity != NULL ? trial.boot_state
                                                 : COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
}
static void trial_reset(void *context) {
    assert(context == &trial);
    ++trial.resets;
}
static bool trial_power(void *context) { return context == &trial && !trial.power_blocked; }
static bool trial_safety(void *context) { return context == &trial && !trial.safety_blocked; }
static bool trial_reset_ready(void *context) {
    if (trial.reset_rx != NULL) {
        atomic_fetch_add_explicit(&trial.reset_rx->rx_activity_sequence, 1U, memory_order_release);
        trial.reset_rx = NULL;
    }
    return context == &trial && !trial.reset_blocked &&
           trial.boot_state == COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET;
}
static void trial_bind(fixture_t *f, const companion_u5_cota_image_identity_t *identity,
                       companion_u5_cota_install_state_t expected) {
    const companion_u5_cota_install_owner_config_t config = {
        .journal_storage = {.context = &trial,
                            .read = trial_read_journal,
                            .erase_page = trial_erase_journal,
                            .program = trial_program_journal,
                            .read_image = trial_read_image},
        .staging_backend = {.context = &trial,
                            .erase = install_erase,
                            .write = install_write,
                            .read = install_read},
        .stable_power = trial_power,
        .safety_ok = trial_safety,
        .validate_boot_image = trial_validate,
        .arm_trial = trial_arm,
        .trial_boot_state = trial_boot_state,
        .request_reset = trial_reset,
        .trial_reset_ready = trial_reset_ready,
        .context = &trial};
    assert(companion_cota_runtime_bind_install(&f->run, &config));
    assert(companion_u5_cota_install_owner_bind_admission(&f->run.install, 7U, identity));
    f->run.install_admission_bound = true;
    for (unsigned step = 0U; f->run.install.state != expected; ++step) {
        assert(step < 300U && companion_u5_cota_install_owner_poll(&f->run.install));
    }
}
static void trial_query(fixture_t *f, const companion_u5_cota_image_identity_t *identity,
                        const uint8_t expected_response[COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES],
                        bool expect_reset) {
    uint8_t payload[112] = {0};
    uint8_t wire[548];
    u5_cota_frame_t response;
    const unsigned resets_before = trial.resets;
    const bool deferred = trial.power_blocked || trial.safety_blocked || trial.reset_blocked ||
                          trial.reset_rx != NULL;
    memcpy(payload, "CIT1", 4U);
    payload[4] = 1U;
    payload[5] = 1U;
    put_le32(payload + 8U, identity->image_bytes);
    put_le32(payload + 12U, identity->security_counter);
    memcpy(payload + 16U, identity->manifest_sha256, 32U);
    memcpy(payload + 48U, identity->admission_sha256, 32U);
    memcpy(payload + 80U, identity->image_sha256, 32U);
    u5_cota_frame_t request = {.operation = 8U,
                               .transaction = 7U,
                               .sequence = 1U,
                               .payload = payload,
                               .payload_length = sizeof(payload)};
    memcpy(request.session, f->run.owner.hello.session, sizeof(request.session));
    size_t length = u5_cota_encode(&request, wire, sizeof(wire));
    assert(length != 0U);
    inject(f, wire, length);
    companion_cota_runtime_poll(&f->run, 60U);
    assert(!f->run.recovery && f->run.install.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED);
    assert(f->run.install_reset_pending == expect_reset && trial.resets == resets_before);
    companion_cota_runtime_poll(&f->run, 80U);
    assert(trial.resets == resets_before);
    assert(u5_cota_decode(f->active, f->active_length, &response));
    assert(response.operation == 8U && response.flags == 1U && response.transaction == 7U &&
           response.sequence == 1U && response.payload_length == 48U &&
           memcmp(response.session, request.session, sizeof(request.session)) == 0 &&
           memcmp(response.payload, expected_response, 48U) == 0);
    companion_cota_runtime_tx_complete(&f->run);
    companion_cota_runtime_poll(&f->run, 100U);
    if (deferred) {
        assert(expect_reset && f->run.install_reset_pending && trial.resets == resets_before);
        trial.power_blocked = trial.safety_blocked = trial.reset_blocked = false;
        companion_cota_runtime_poll(&f->run, 120U);
    }
    assert(!f->run.recovery && !f->run.install_reset_pending &&
           trial.resets == resets_before + (expect_reset ? 1U : 0U));
}
static void test_trial_requery_after_reboot_does_not_reset(void) {
    fixture_t f;
    companion_u5_cota_install_journal_t journal;
    companion_u5_cota_image_identity_t identity = {.image_bytes = 16U, .security_counter = 1U};
    uint8_t expected_response[COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES];
    struct tc_sha256_state_struct hash;
    memset(&trial, 0, sizeof(trial));
    trial.boot_state = COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET;
    memset(trial.journal, 0xff, sizeof(trial.journal));
    memset(trial.image, 0x5a, sizeof(trial.image));
    memset(identity.manifest_sha256, 1, 32U);
    memset(identity.admission_sha256, 2, 32U);
    assert(tc_sha256_init(&hash) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&hash, trial.image, sizeof(trial.image)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(identity.image_sha256, &hash) == TC_CRYPTO_SUCCESS);
    establish_nonce(&f, 0x71);
    trial_bind(&f, &identity, COMPANION_U5_COTA_INSTALL_IDLE);
    assert(companion_u5_cota_install_journal_begin(&f.run.install.config.journal_storage, 7U,
                                                   &identity, &journal));
    assert(companion_u5_cota_install_journal_append(&f.run.install.config.journal_storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY,
                                                    0U, 0U));
    assert(companion_u5_cota_install_journal_commit_progress(
        &f.run.install.config.journal_storage, &journal, identity.image_bytes,
        companion_u5_cota_install_crc32(trial.image, sizeof(trial.image))));
    assert(companion_u5_cota_install_journal_append(&f.run.install.config.journal_storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_FINISHED,
                                                    identity.image_bytes, 0U));
    companion_u5_cota_install_owner_suspend(&f.run.install);
    assert(companion_u5_cota_install_owner_bind_admission(&f.run.install, 7U, &identity));
    for (unsigned step = 0U; f.run.install.state != COMPANION_U5_COTA_INSTALL_FINISHED; ++step) {
        assert(step < 300U && companion_u5_cota_install_owner_poll(&f.run.install));
    }
    assert(companion_u5_cota_image_trial_response_encode(identity.image_bytes,
                                                         identity.image_sha256, expected_response));
    trial_query(&f, &identity, expected_response, true);
    assert(trial.arms == 1U && trial.resets == 1U && f.run.install.journal.trial_armed);

    /* A reconnect can recover armed intent before its acknowledged reset ran. */
    for (unsigned deferred = 0U; deferred < 5U; ++deferred) {
        establish_nonce(&f, (uint8_t)(0x73U + deferred));
        trial_bind(&f, &identity, COMPANION_U5_COTA_INSTALL_TRIAL_ARMED);
        trial.power_blocked = deferred == 1U;
        trial.safety_blocked = deferred == 2U;
        trial.reset_blocked = deferred == 3U;
        trial.reset_rx = deferred == 4U ? &f.uart : NULL;
        trial_query(&f, &identity, expected_response, true);
        assert(trial.arms == 1U);
    }
    const unsigned resets = trial.resets;
    trial.boot_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    establish_nonce(&f, 0x72);
    trial_bind(&f, &identity, COMPANION_U5_COTA_INSTALL_TRIAL_ARMED);
    trial_query(&f, &identity, expected_response, false);
    assert(trial.arms == 1U && trial.resets == resets && f.run.install.journal.trial_armed);
}

static bool trial_resume(void *context, uint32_t transaction,
                         const companion_u5_cota_snapshot_t *peer,
                         companion_u5_cota_image_identity_t *identity) {
    assert(transaction == 7U && peer->candidate_running && peer->active_transaction == 7U);
    *identity = *(const companion_u5_cota_image_identity_t *)context;
    return true;
}

static void test_authenticated_trial_rebind_recovers_before_reply(void) {
    for (unsigned scenario = 0U; scenario < 6U; ++scenario) {
        fixture_t f;
        companion_u5_cota_install_journal_t journal;
        companion_u5_cota_image_identity_t identity = {.image_bytes = 16U, .security_counter = 1U};
        struct tc_sha256_state_struct hash;
        uint8_t payload[112] = {'C', 'I', 'T', '1', 1U, 1U};
        memset(&trial, 0, sizeof(trial));
        memset(trial.journal, UINT8_MAX, sizeof(trial.journal));
        memset(trial.image, 0x5a, sizeof(trial.image));
        trial.boot_state = scenario == 2U ? COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING
                                          : COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET;
        memset(identity.manifest_sha256, 1, 32U);
        memset(identity.admission_sha256, 2, 32U);
        assert(tc_sha256_init(&hash) == TC_CRYPTO_SUCCESS &&
               tc_sha256_update(&hash, trial.image, sizeof(trial.image)) == TC_CRYPTO_SUCCESS &&
               tc_sha256_final(identity.image_sha256, &hash) == TC_CRYPTO_SUCCESS);
        establish_authenticated(&f);
        trial_bind(&f, &identity, COMPANION_U5_COTA_INSTALL_IDLE);
        if (scenario != 4U) {
            assert(companion_u5_cota_install_journal_begin(&f.run.install.config.journal_storage,
                                                           7U, &identity, &journal));
            if (scenario != 5U) {
                assert(companion_u5_cota_install_journal_append(
                    &f.run.install.config.journal_storage, &journal,
                    COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U));
                assert(companion_u5_cota_install_journal_commit_progress(
                    &f.run.install.config.journal_storage, &journal, identity.image_bytes,
                    companion_u5_cota_install_crc32(trial.image, sizeof(trial.image))));
                assert(companion_u5_cota_install_journal_append(
                    &f.run.install.config.journal_storage, &journal,
                    COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, identity.image_bytes, 0U));
            }
            if (scenario == 1U || scenario == 2U) {
                assert(companion_u5_cota_install_journal_append(
                    &f.run.install.config.journal_storage, &journal,
                    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING, identity.image_bytes, 0U));
                assert(companion_u5_cota_install_journal_append(
                    &f.run.install.config.journal_storage, &journal,
                    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED, identity.image_bytes, 0U));
            }
        }
        companion_u5_cota_install_owner_suspend(&f.run.install);
        f.run.install_admission_bound = false;
        f.run.install.config.resume_trial_admission = trial_resume;
        f.run.install.config.resume_context = &identity;
        put_le32(payload + 8U, identity.image_bytes);
        put_le32(payload + 12U, identity.security_counter);
        memcpy(payload + 16U, identity.manifest_sha256, 32U);
        memcpy(payload + 48U, identity.admission_sha256, 32U);
        memcpy(payload + 80U, identity.image_sha256, 32U);
        if (scenario == 3U) {
            payload[80U] ^= 1U;
        }
        u5_cota_frame_t response;
        assert(!exchange_trust_request(&f, 8U, 1U, payload, sizeof(payload), &response));
        assert(f.run.install_probe_pending && !f.run.install_admission_bound &&
               f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT);
        companion_u5_cota_snapshot_t peer = {
            .flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING,
            .security_counter = 2U,
            .rollback_floor = 1U,
            .trust_epoch = runtime_test_epoch,
            .active_transaction = 7U,
            .candidate_running = true,
            .trial_attempts = 1U,
            .observed_timestamp_ms = 1U,
            .hardware = "ESP32-S3-N16R8",
            .version = "s3-candidate",
        };
        uint8_t body[COMPANION_U5_COTA_SNAPSHOT_BYTES], wire[U5_COTA_MAX_FRAME_BYTES];
        size_t size;
        memset(peer.image_sha256, 0x11, sizeof(peer.image_sha256));
        memset(peer.trust_sha256, 0x22, sizeof(peer.trust_sha256));
        memset(peer.active_package_sha256, 0x33, sizeof(peer.active_package_sha256));
        assert(companion_u5_cota_snapshot_encode(&peer, body, sizeof(body), &size));
        u5_cota_auth_frame_t reply = {.operation = 2U,
                                      .flags = 1U,
                                      .transaction = 7U,
                                      .sequence = f.run.owner.snapshot_request_sequence,
                                      .payload = body,
                                      .payload_length = size};
        assert(u5_cota_session_owner_session(&f.run.owner, reply.session));
        size = u5_cota_auth_encode(&reply, f.run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5, wire,
                                   sizeof(wire));
        assert(size != 0U);
        inject(&f, wire, size);
        for (unsigned step = 0U; f.run.owner.incoming.response_length == 0U; ++step) {
            assert(step < 600U && !f.run.recovery);
            if (f.run.tx_active) {
                companion_cota_runtime_tx_complete(&f.run);
            }
            companion_cota_runtime_poll(&f.run, 1040U + step);
        }
        u5_cota_auth_frame_t authenticated;
        assert(u5_cota_auth_decode(f.run.owner.incoming.response,
                                   f.run.owner.incoming.response_length, f.run.owner.key_u5_to_s3,
                                   U5_COTA_AUTH_U5_TO_S3, f.run.owner.authenticated_session,
                                   &authenticated));
        const bool accepted = scenario < 3U;
        assert(authenticated.flags == (accepted ? 1U : 3U));
        assert(!accepted || (authenticated.payload_length == 48U &&
                             f.run.install.state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED));
        if (scenario == 2U) {
            assert(f.run.install.candidate_boot_recorded &&
                   f.run.install.journal.trial_attempts == 1U && !f.run.install_reset_pending);
        } else if (accepted) {
            assert(f.run.install_reset_pending);
        }
        assert(trial.resets == 0U);
    }
}

typedef struct {
    companion_u5_cota_image_identity_t identity;
    companion_u5_cota_image_error_t error;
    unsigned calls;
    uint8_t state;
    companion_u5_s3_uart_adapter_t *rx_during_prepare;
} rollback_fixture_t;
static companion_u5_cota_image_error_t
rollback_prepare(void *context, uint32_t transaction, uint32_t now_ms,
                 const companion_u5_cota_image_identity_t *identity, uint8_t *state) {
    rollback_fixture_t *facts = context;
    ++facts->calls;
    assert(transaction == 7U && now_ms != 0U &&
           companion_u5_cota_image_identity_equal(identity, &facts->identity));
    *state = facts->state;
    if (facts->calls > 1U && facts->rx_during_prepare != NULL) {
        atomic_fetch_add_explicit(&facts->rx_during_prepare->rx_activity_sequence, 1U,
                                  memory_order_release);
    }
    return facts->error;
}
static void test_rollback_replay_drain_source_and_authority(void) {
    for (unsigned mode = 0U; mode < 17U; ++mode) {
        fixture_t f;
        rollback_fixture_t facts = {.identity = {.image_bytes = 16U, .security_counter = 1U},
                                    .state = mode == 7U ? 2U : 1U};
        uint8_t payload[112] = {0}, wire[548], cached[548];
        size_t cached_length;
        u5_cota_frame_t response;
        memset(&trial, 0, sizeof(trial));
        memset(trial.journal, UINT8_MAX, sizeof(trial.journal));
        memset(facts.identity.manifest_sha256, 1, 32U);
        memset(facts.identity.admission_sha256, 2, 32U);
        memset(facts.identity.image_sha256, 3, 32U);
        establish_nonce(&f, 0x73);
        trial_bind(&f, &facts.identity, COMPANION_U5_COTA_INSTALL_IDLE);
        if (mode != 0U) {
            assert(companion_cota_runtime_bind_rollback(&f.run, rollback_prepare, &facts));
        }
        if (mode == 8U) {
            /* Installer faults restrict writes without hiding source/rollback. */
            f.run.install.state = COMPANION_U5_COTA_INSTALL_FAULT;
        }
        if (mode == 9U)
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
        if (mode == 10U)
            facts.rx_during_prepare = &f.uart;
        memcpy(payload, "CIR1", 4U);
        payload[4] = mode == 1U ? 2U : 1U;
        payload[5] = 1U;
        put_le32(payload + 8U, facts.identity.image_bytes);
        put_le32(payload + 12U, facts.identity.security_counter);
        memcpy(payload + 16U, facts.identity.manifest_sha256, 32U);
        memcpy(payload + 48U, facts.identity.admission_sha256, 32U);
        memcpy(payload + 80U, facts.identity.image_sha256, 32U);
        u5_cota_frame_t request = {.operation = 12U,
                                   .transaction = 7U,
                                   .sequence = 1U,
                                   .payload = payload,
                                   .payload_length = sizeof(payload)};
        memcpy(request.session, f.run.owner.hello.session, sizeof(request.session));
        size_t length = u5_cota_encode(&request, wire, sizeof(wire));
        inject(&f, wire, length);
        companion_cota_runtime_poll(&f.run, 60U);
        assert(!f.run.recovery && trial.resets == 0U);
        assert(u5_cota_decode(f.run.owner.incoming.response, f.run.owner.incoming.response_length,
                              &response));
        if (mode == 0U || mode == 9U) {
            assert(response.flags == 3U && response.payload_length == 2U &&
                   response.payload[0] == (mode == 0U ? 3U : 4U));
            assert(!f.run.rollback_reset_pending);
            continue;
        }
        assert(response.flags == 1U && response.payload_length == 48U &&
               memcmp(response.payload, "CRR1", 4U) == 0 && response.payload[4] == facts.state &&
               response.payload[5] == (facts.state == 1U ? 1U : 0U) && response.payload[6] == 3U);
        companion_cota_runtime_poll(&f.run, 80U);
        assert(trial.resets == 0U && facts.calls == 1U && f.run.tx_active);
        cached_length = f.active_length;
        memcpy(cached, f.active, cached_length);
        if (mode == 2U) {
            companion_cota_runtime_tx_fault(&f.run);
        } else if (mode == 3U) {
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_POWER;
        } else if (mode == 12U) {
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_SAFETY;
        } else if (mode == 13U) {
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_BUSY;
        } else if (mode == 14U) {
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE;
        } else if (mode == 15U) {
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_BINDING;
        } else if (mode == 16U) {
            facts.state = 2U;
        } else if (mode == 4U) {
            atomic_fetch_add_explicit(&f.uart.rx_discontinuity_sequence, 1U, memory_order_release);
        } else if (mode == 5U) {
            uint8_t new_hello[548];
            inject(&f, new_hello, hello(new_hello, 0x74));
        } else if (mode == 6U || mode == 1U) {
            /* A cached duplicate delays reset until its entire reply drains. */
            inject(&f, wire, length);
            companion_cota_runtime_poll(&f.run, 90U);
            assert(facts.calls == 1U && f.run.tx_count == 2U);
        }
        companion_cota_runtime_tx_complete(&f.run);
        if (mode == 11U)
            f.uart.frame_length = 1U;
        companion_cota_runtime_poll(&f.run, 100U);
        if (mode == 3U || mode == 10U || (mode >= 12U && mode <= 14U)) {
            assert(trial.resets == 0U && f.run.rollback_reset_pending);
            facts.error = COMPANION_U5_COTA_IMAGE_ERROR_NONE;
            facts.rx_during_prepare = NULL;
            companion_cota_runtime_poll(&f.run, 120U);
        }
        if (mode == 11U) {
            assert(trial.resets == 0U && f.run.rollback_reset_pending);
            f.uart.frame_length = 0U;
            companion_cota_runtime_poll(&f.run, 120U);
        }
        if (mode == 6U || mode == 1U) {
            assert(trial.resets == 0U && f.run.tx_active &&
                   memcmp(cached, f.active, cached_length) == 0);
            companion_cota_runtime_tx_complete(&f.run);
            companion_cota_runtime_poll(&f.run, 120U);
        }
        const unsigned expected = mode == 3U || mode == 6U || mode == 8U || mode == 10U ||
                                          mode == 11U || (mode >= 12U && mode <= 14U)
                                      ? 1U
                                      : 0U;
        assert(trial.resets == expected && !f.run.rollback_reset_pending);
        if (mode == 2U || mode == 4U || mode == 5U)
            assert(f.run.recovery);
        if (mode == 6U || mode == 1U || mode == 7U || mode == 8U) {
            const unsigned calls = facts.calls;
            inject(&f, wire, length);
            companion_cota_runtime_poll(&f.run, 140U);
            companion_cota_runtime_poll(&f.run, 160U);
            assert(facts.calls == calls && trial.resets == expected);
            companion_cota_runtime_tx_complete(&f.run);
            companion_cota_runtime_poll(&f.run, 180U);
            assert(trial.resets == expected);
        }
    }
}
static bool read_runtime_pair(void *context, u5_cota_pair_record_t *record) {
    *record = ((fixture_t *)context)->pair_record;
    return true;
}

static void setup_paired(fixture_t *f) {
    setup(f);
    memset(f->pair_record.pair_key, 0x41, sizeof(f->pair_record.pair_key));
    memset(f->pair_record.s3_mac, 0x21, sizeof(f->pair_record.s3_mac));
    memset(f->pair_record.u5_uid, 0x31, sizeof(f->pair_record.u5_uid));
    f->pair_record.generation = 3U;
    assert(companion_cota_runtime_bind_pair_record(&f->run, read_runtime_pair, f));
    init_admit_policy(f);
    f->source_ready = true;
    assert(companion_cota_runtime_bind_source_policy(&f->run, source_ready, source_prepare, f));
}

static void authenticate_peer(fixture_t *f, uint32_t base_ms, uint8_t hello_nonce,
                              const char *peer_version) {
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES], payload[42] = {0}, transcript[78], proof[32];
    uint8_t nonce[16], session[16], rx_key[32], tx_key[32];
    const unsigned prepares = f->source_prepare_calls;
    size_t length = hello(wire, hello_nonce);
    inject(f, wire, length);
    companion_cota_runtime_poll(&f->run, base_ms);
    companion_cota_runtime_poll(&f->run, base_ms + 20U);
    companion_cota_runtime_tx_complete(&f->run);
    companion_cota_runtime_poll(&f->run, base_ms + 40U);
    /* HELLO must not start source reconciliation before CPA/CPC authentication. */
    assert(!f->run.recovery && !f->run.source_requested && f->run.tx_count == 0U &&
           f->run.owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE);
    assert(!u5_cota_session_owner_snapshot_start(&f->run.owner, 0U, 100U));
    assert(!u5_cota_session_owner_session(&f->run.owner, session));
    memset(nonce, 0x51, sizeof(nonce));
    memcpy(payload, "CPA1", 4U);
    put_le32(payload + 4U, f->pair_record.generation);
    memcpy(payload + 8U, f->pair_record.s3_mac, 6U);
    memcpy(payload + 14U, f->pair_record.u5_uid, 12U);
    memcpy(payload + 26U, nonce, sizeof(nonce));
    u5_cota_frame_t request = {.operation = U5_COTA_OP_PAIR_AUTH,
                               .sequence = 1U,
                               .payload = payload,
                               .payload_length = sizeof(payload)};
    memcpy(request.session, f->run.owner.hello.session, sizeof(request.session));
    length = u5_cota_encode(&request, wire, sizeof(wire));
    inject(f, wire, length);
    companion_cota_runtime_poll(&f->run, base_ms + 60U);
    companion_cota_runtime_poll(&f->run, base_ms + 80U);
    assert(!f->run.recovery && !f->run.source_requested);
    u5_cota_frame_t reply;
    assert(u5_cota_decode(f->active, f->active_length, &reply) &&
           memcmp(reply.payload, "CPB1", 4U) == 0);
    assert(u5_cota_auth_transcript(request.session, f->pair_record.s3_mac, f->pair_record.u5_uid,
                                   f->pair_record.generation, nonce, reply.payload + 26U, 1U, 1U,
                                   transcript));
    assert(u5_cota_auth_proof(f->pair_record.pair_key, true, transcript, proof));
    assert(u5_cota_auth_derive(f->pair_record.pair_key, transcript, session, rx_key, tx_key));
    memcpy(payload, "CPC1", 4U);
    memcpy(payload + 4U, proof, sizeof(proof));
    request.sequence = 2U;
    request.payload_length = 36U;
    length = u5_cota_encode(&request, wire, sizeof(wire));
    companion_cota_runtime_tx_complete(&f->run);
    inject(f, wire, length);
    companion_cota_runtime_poll(&f->run, base_ms + 100U);
    companion_cota_runtime_poll(&f->run, base_ms + 120U);
    assert(!f->run.recovery && f->run.owner.pair_authenticated &&
           f->run.source_requested == (peer_version != NULL));
    assert(memcmp(f->run.owner.authenticated_session, session, sizeof(session)) == 0);
    assert(u5_cota_decode(f->active, f->active_length, &reply) &&
           memcmp(reply.payload, "CPD1", 4U) == 0);
    companion_cota_runtime_tx_complete(&f->run);
    companion_cota_runtime_poll(&f->run, base_ms + 140U);
    if (peer_version == NULL) {
        assert(f->run.admit_bound && !f->run.tx_active && f->source_prepare_calls == prepares);
        return;
    }
    u5_cota_auth_frame_t authenticated;
    assert(u5_cota_auth_decode(f->active, f->active_length, tx_key, U5_COTA_AUTH_U5_TO_S3, session,
                               &authenticated));
    assert(authenticated.operation == 2U && authenticated.transaction == 0U);
    companion_u5_cota_snapshot_t peer = {.flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                                                  COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                                  COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
                                         .security_counter = 7U,
                                         .rollback_floor = 7U,
                                         .trust_epoch = runtime_test_epoch,
                                         .observed_timestamp_ms = 1U,
                                         .hardware = "ESP32-S3-N16R8"};
    assert(strlen(peer_version) < sizeof(peer.version));
    strcpy(peer.version, peer_version);
    uint8_t snapshot[COMPANION_U5_COTA_SNAPSHOT_BYTES];
    memset(peer.image_sha256, 0x11, sizeof(peer.image_sha256));
    memset(peer.trust_sha256, 0x22, sizeof(peer.trust_sha256));
    assert(companion_u5_cota_snapshot_encode(&peer, snapshot, sizeof(snapshot), &length));
    authenticated.flags = 1U;
    authenticated.payload = snapshot;
    authenticated.payload_length = length;
    length = u5_cota_auth_encode(&authenticated, rx_key, U5_COTA_AUTH_S3_TO_U5, wire, sizeof(wire));
    companion_cota_runtime_tx_complete(&f->run);
    inject(f, wire, length);
    companion_cota_runtime_poll(&f->run, base_ms + 160U);
    companion_cota_runtime_poll(&f->run, base_ms + 180U);
    assert(!f->run.recovery && f->source_prepare_calls == prepares + 1U &&
           memcmp(f->source_provenance.session, session, sizeof(session)) == 0);
    f->source_ready = false;
}

static void establish_authenticated(fixture_t *f) {
    setup_paired(f);
    authenticate_peer(f, 0U, 0x71U, "s3-measured");
}

static void test_durable_admission_keeps_paired_reconnect_alive(void) {
    fixture_t f;
    setup_paired(&f);
    f.source_accept = true;
    authenticate_peer(&f, 0U, 0x71U, "original-receiver");
    f.durable_admission = true;
    companion_cota_runtime_invalidate(&f.run);
    companion_u5_s3_uart_adapter_reset_receive(&f.uart);
    assert(companion_cota_runtime_recovered(&f.run) && f.run.admit_bound);
    authenticate_peer(&f, 220U, 0x72U, NULL);
    assert(!f.run.admit.selected_valid && f.admit_eligible_calls == 0U &&
           f.admit_publish_calls == 0U);
}

/* Bytes 0..415 of the signed tx7 package. The rest of its first READ is zero padding. */
static const char tx7_header_envelope[] =
    "434f544101002000008654002000000080010000002000000000000000000000d2845826a20126045820defe082ba1"
    "c2"
    "f231bed3f2b66890f79134099fdec8fc0ad5e876fc9e27d7ee1ca0590110a60101027827636f74612d696e7374616c"
    "6c"
    "2d726573756d652d6d617463682d7369676e2d3230323631313238036772656c656173650466737461626c65050106"
    "82"
    "a80101026953544d333255353735036975352d312e302e3236046975352d312e302e323705182506192000071a0007"
    "55"
    "04085820e7565fd688f77084d3d06d9e789c6659961858145d405308d9c537e37ae2600da80102026e45535033322d"
    "53"
    "332d4e3136523803781873332d636f74612d63322d6731343832376532396466363904781873332d636f74612d6333"
    "2d"
    "673134383237653239646636390503061a00077600071a004d1000085820e1c13466a801c3a2f61bd8886587ebeb93"
    "3d"
    "181874fc2b26240fb536c0e5665258404ef83a6a30d3c126251e5cd11ce8bb4f8e5466294a38a275b6025866234d8e"
    "40"
    "5e4270ac75355101dddeee70935e415a841d0ada3826ab9cfd95a8a9d51b362c";

static void inject_auth(fixture_t *f, u5_cota_auth_frame_t *frame) {
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES];
    memcpy(frame->session, f->run.owner.authenticated_session, sizeof(frame->session));
    const size_t length = u5_cota_auth_encode(frame, f->run.owner.key_s3_to_u5,
                                              U5_COTA_AUTH_S3_TO_U5, wire, sizeof(wire));
    assert(length != 0U);
    inject(f, wire, length);
}

static u5_cota_auth_frame_t next_tx(fixture_t *f, uint32_t *now, uint8_t operation) {
    for (unsigned i = 0U; i < 10U && !f->run.tx_active; ++i)
        companion_cota_runtime_poll(&f->run, ++*now);
    u5_cota_auth_frame_t frame;
    assert(f->run.tx_active && !f->run.recovery &&
           u5_cota_auth_decode(f->active, f->active_length, f->run.owner.key_u5_to_s3,
                               U5_COTA_AUTH_U5_TO_S3, f->run.owner.authenticated_session, &frame) &&
           frame.operation == operation && frame.transaction == 7U);
    return frame;
}

static void test_tx7_source_change_without_u5_reset(void) {
    fixture_t f;
    uint8_t first[512] = {0}, cad[U5_COTA_ADMIT_REQUEST_BYTES] = {'C', 'A', 'D', '1'};
    setup_paired(&f);
    f.source_accept = true;
    strcpy(f.policy.environment, "release");
    strcpy(f.policy.channel, "stable");
    strcpy(f.policy.hardware[1], "ESP32-S3-N16R8");
    strcpy(f.policy.current_version[0], "u5-1.0.26");
    f.policy.rollback_floor[0] = 36U;
    f.policy.rollback_floor[1] = 2U;
    f.policy.keys[0].id_bytes = 32U;
    assert(decode_hex("0487e1bcf02265e12bc8215c88310c66de48cd62133a0d4aff2a8a4547ba5dad7fa"
                      "319d479094c2d5f9153b39ca0f488457c89efc66f168ee6444d82fcff4ce14e",
                      f.policy.keys[0].public_key, sizeof(f.policy.keys[0].public_key)) == 65U);
    assert(decode_hex("defe082ba1c2f231bed3f2b66890f79134099fdec8fc0ad5e876fc9e27d7ee1c",
                      f.policy.keys[0].id, 32U) == 32U);
    assert(decode_hex(tx7_header_envelope, first, sizeof(first)) == 416U);
    assert(decode_hex("fe9ae1c7c0669fea72b15f8b9772b71f93068570d4307934f86c81510a37c0e2", cad + 8U,
                      32U) == 32U);
    put_le32(cad + 40U, 5539328U);
    put_le32(cad + 44U, runtime_test_epoch);
    memset(cad + 48U, 0x22, 32U);
    const char *versions[] = {"s3-cota-c2-g16b4913f8edc", "s3-cota-c2-g14827e29df69"};
    uint8_t previous_session[U5_COTA_SESSION_BYTES] = {0};
    for (unsigned pass = 0U; pass < 2U; ++pass) {
        uint32_t now = pass * 1000U;
        authenticate_peer(&f, now, (uint8_t)(0x71U + pass), versions[pass]);
        assert(f.run.admit_bound && strcmp(f.policy.current_version[1], versions[pass]) == 0);
        assert(
            memcmp(previous_session, f.run.owner.authenticated_session, sizeof(previous_session)));
        memcpy(previous_session, f.run.owner.authenticated_session, sizeof(previous_session));
        now += 200U;
        cad[4] = 1U;
        u5_cota_auth_frame_t request = {.transaction = 7U,
                                        .operation = 3U,
                                        .sequence = 1U,
                                        .payload = cad,
                                        .payload_length = sizeof(cad)};
        inject_auth(&f, &request);
        u5_cota_auth_frame_t tx = next_tx(&f, &now, 3U);
        assert(tx.flags == 1U && tx.payload_length == U5_COTA_ADMIT_RESPONSE_BYTES &&
               tx.payload[5] == U5_COTA_ADMIT_CHECKING);
        companion_cota_runtime_tx_complete(&f.run);
        companion_cota_runtime_poll(&f.run, ++now);
        tx = next_tx(&f, &now, 4U);
        assert(tx.flags == 0U && tx.payload_length == 44U && tx.payload[36] == 0U &&
               tx.payload[37] == 0U && tx.payload[40] == 0U && tx.payload[41] == 2U);
        tx.flags = 1U;
        tx.payload = first;
        tx.payload_length = sizeof(first);
        inject_auth(&f, &tx);
        companion_cota_runtime_tx_complete(&f.run);
        for (unsigned i = 0U; i < 6U; ++i)
            companion_cota_runtime_poll(&f.run, ++now);
        assert(!f.run.recovery && f.admit_publish_calls == 0U);
        if (pass == 0U) {
            cad[4] = 2U;
            ++request.sequence;
            inject_auth(&f, &request);
            tx = next_tx(&f, &now, 3U);
            assert(tx.flags == 1U && tx.payload_length == U5_COTA_ADMIT_RESPONSE_BYTES &&
                   memcmp(tx.payload, "CAR1", 4U) == 0 && tx.payload[4] == 2U &&
                   tx.payload[5] == U5_COTA_ADMIT_REJECTED &&
                   tx.payload[6] == U5_COTA_ADMIT_SOURCE_STATE &&
                   memcmp(tx.payload + 80U, (uint8_t[4]){0}, 4U) == 0 &&
                   atomic_load(&f.run.last_admit_rejection) == U5_COTA_ADMIT_SOURCE_STATE);
            companion_cota_runtime_invalidate(&f.run);
            companion_u5_s3_uart_adapter_reset_receive(&f.uart);
            assert(companion_cota_runtime_recovered(&f.run) && !f.run.admit_bound &&
                   !f.run.admit.initialized && f.run.admit_config.policy == NULL);
        } else {
            tx = next_tx(&f, &now, 4U);
            assert(tx.flags == 0U && tx.payload_length == 44U &&
                   memcmp(tx.payload + 36U, (uint8_t[4]){0, 2, 0, 0}, 4U) == 0 &&
                   f.run.admit.progress.checked == 512U && f.run.admit_stream.metadata_verified);
        }
    }
    puts("tx7 signed first READ: maintenance CAR1 action=2 state=3 reason=3 checked=0; "
         "same U5, new authenticated receiver: metadata verified, next READ offset=512");
}

static void test_authenticated_runtime_routes_and_reader(void) {
    fixture_t f;
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES], payload[512], copied[512];
    establish_authenticated(&f);
    assert(companion_cota_runtime_bind_snapshot(&f.run, read_snapshot, &f));
    f.snapshot_available = f.snapshot_source_available = true;
    u5_cota_auth_frame_t request = {.operation = 2U, .sequence = 1U};
    memcpy(request.session, f.run.owner.authenticated_session, sizeof(request.session));
    size_t length = u5_cota_auth_encode(&request, f.run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5,
                                        wire, sizeof(wire));
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 200U);
    companion_cota_runtime_poll(&f.run, 220U);
    u5_cota_auth_frame_t reply;
    assert(!f.run.recovery && f.snapshot_calls == 1U &&
           u5_cota_auth_decode(f.active, f.active_length, f.run.owner.key_u5_to_s3,
                               U5_COTA_AUTH_U5_TO_S3, request.session, &reply) &&
           reply.operation == 2U && reply.flags == 1U);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 240U);
    memset(payload, 0x33, 32U);
    assert(u5_cota_session_owner_select_read(&f.run.owner, 7U, payload, 9000U));
    assert(u5_cota_session_owner_read_start(&f.run.owner, 0U, sizeof(copied), 100U));
    companion_cota_runtime_poll(&f.run, 260U);
    companion_cota_runtime_poll(&f.run, 280U);
    assert(u5_cota_auth_decode(f.active, f.active_length, f.run.owner.key_u5_to_s3,
                               U5_COTA_AUTH_U5_TO_S3, request.session, &reply));
    assert(reply.operation == 4U && reply.payload_length == 44U);
    reply.flags = 1U;
    memset(payload, 0x72, sizeof(payload));
    reply.payload = payload;
    reply.payload_length = sizeof(payload);
    length = u5_cota_auth_encode(&reply, f.run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5, wire,
                                 sizeof(wire));
    assert(length == U5_COTA_MAX_FRAME_BYTES);
    companion_cota_runtime_tx_complete(&f.run);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 300U);
    companion_cota_runtime_poll(&f.run, 320U);
    companion_cota_runtime_poll(&f.run, 340U);
    assert(!f.run.recovery &&
           u5_cota_session_owner_read_take(&f.run.owner, copied, sizeof(copied)));
    assert(memcmp(copied, payload, sizeof(copied)) == 0);
    /* Authenticated ADMIT must bind the current V2 session, not the HELLO session. */
    init_admit_policy(&f);
    f.source_accept = true;
    companion_cota_runtime_admit_config_t config;
    companion_u5_cota_snapshot_t peer = {.trust_epoch = runtime_test_epoch};
    assert(source_prepare(&f, &peer, &f.source_provenance, 360U, &config));
    assert(companion_cota_runtime_bind_admit(&f.run, &config));
    uint8_t legacy[548];
    size_t legacy_length = admit_request(&f, legacy);
    u5_cota_frame_t admit;
    assert(u5_cota_decode(legacy, legacy_length, &admit));
    request.operation = 3U;
    request.transaction = admit.transaction;
    request.sequence = 2U;
    request.payload = admit.payload;
    request.payload_length = admit.payload_length;
    length = u5_cota_auth_encode(&request, f.run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5, wire,
                                 sizeof(wire));
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 360U);
    companion_cota_runtime_poll(&f.run, 380U);
    assert(!f.run.recovery && f.run.admit.selected_valid &&
           memcmp(f.run.admit.session, request.session, sizeof(request.session)) == 0);
    assert(f.admit_eligible_calls == 1U);
    /* A valid CRC cannot rescue a modified authenticated business request. */
    wire[52U] ^= 1U;
    fix_crc(wire, length);
    inject(&f, wire, length);
    companion_cota_runtime_poll(&f.run, 400U);
    assert(f.run.recovery && f.admit_eligible_calls == 1U && f.admit_publish_calls == 0U);
}

static void test_split_authenticated_read_reply(bool stale_sequence, bool stall_until_retry) {
    fixture_t f;
    uint8_t payload[U5_COTA_PAYLOAD_BYTES], wire[U5_COTA_MAX_FRAME_BYTES];
    uint8_t received[U5_COTA_PAYLOAD_BYTES];
    u5_cota_auth_frame_t reply;
    establish_authenticated(&f);
    memset(payload, 0x73, sizeof(payload));
    assert(u5_cota_session_owner_select_read(&f.run.owner, 7U, payload, 9000U));
    assert(u5_cota_session_owner_read_start(&f.run.owner, 0U, sizeof(payload), 1000U));
    companion_cota_runtime_poll(&f.run, 260U);
    companion_cota_runtime_poll(&f.run, 280U);
    assert(f.run.tx_active &&
           u5_cota_auth_decode(f.active, f.active_length, f.run.owner.key_u5_to_s3,
                               U5_COTA_AUTH_U5_TO_S3, f.run.owner.authenticated_session, &reply) &&
           reply.operation == 4U);
    companion_cota_runtime_tx_complete(&f.run);
    reply.flags = 1U;
    if (stale_sequence) {
        ++reply.sequence;
    }
    reply.payload = payload;
    reply.payload_length = sizeof(payload);
    const size_t length = u5_cota_auth_encode(&reply, f.run.owner.key_s3_to_u5,
                                              U5_COTA_AUTH_S3_TO_U5, wire, sizeof(wire));
    assert(length == sizeof(wire));
    const size_t first_segment = 128U;
    inject(&f, wire, first_segment);
    companion_cota_runtime_poll(&f.run, 300U);
    assert(f.run.partial_active);
    companion_cota_runtime_poll(&f.run, 800U);
    if (stale_sequence) {
        assert(f.run.recovery);
        return;
    }
    assert(!f.run.recovery && f.run.owner.outgoing.attempts == 1U);
    if (stall_until_retry) {
        companion_cota_runtime_poll(&f.run, 1280U);
        assert(f.run.recovery);
        return;
    }
    inject(&f, wire + first_segment, length - first_segment);
    for (uint32_t now = 950U; now <= 990U; now += 20U) {
        companion_cota_runtime_poll(&f.run, now);
    }
    assert(!f.run.recovery && f.run.owner.outgoing.attempts == 1U &&
           u5_cota_session_owner_read_take(&f.run.owner, received, sizeof(received)) &&
           memcmp(received, payload, sizeof(payload)) == 0);
}

static void test_snapshot_retry_burst_before_durable_query(void) {
    fixture_t f;
    u5_cota_auth_frame_t snapshot, reply;
    uint8_t burst[160];
    const uint8_t unavailable[] = {4U, 0U};
    establish_authenticated(&f);
    memset(f.durable_state, 0x5a, sizeof(f.durable_state));
    f.durable_state_available = true;
    assert(companion_cota_runtime_bind_durable_state(&f.run, read_durable_state, &f));
    assert(u5_cota_session_owner_snapshot_start(&f.run.owner, 4U, 1000U));
    companion_cota_runtime_poll(&f.run, 1180U);
    companion_cota_runtime_poll(&f.run, 1200U);
    assert(u5_cota_auth_decode(f.active, f.active_length, f.run.owner.key_u5_to_s3,
                               U5_COTA_AUTH_U5_TO_S3, f.run.owner.authenticated_session,
                               &snapshot) &&
           snapshot.operation == 2U && snapshot.sequence == 2U && snapshot.transaction == 4U);
    companion_cota_runtime_tx_complete(&f.run);
    companion_cota_runtime_poll(&f.run, 2200U);
    companion_cota_runtime_poll(&f.run, 2220U);
    assert(f.run.tx_active && f.run.owner.outgoing.attempts == 2U);
    companion_cota_runtime_tx_complete(&f.run);

    snapshot.flags = 3U;
    snapshot.payload = unavailable;
    snapshot.payload_length = sizeof(unavailable);
    const size_t snapshot_bytes = u5_cota_auth_encode(&snapshot, f.run.owner.key_s3_to_u5,
                                                      U5_COTA_AUTH_S3_TO_U5, burst, sizeof(burst));
    assert(snapshot_bytes == 54U);
    memcpy(burst + snapshot_bytes, burst, snapshot_bytes);
    u5_cota_auth_frame_t durable = {.operation = 17U, .sequence = 1U};
    memcpy(durable.session, snapshot.session, sizeof(durable.session));
    const size_t duplicate_end = 2U * snapshot_bytes;
    assert(u5_cota_auth_encode(&durable, f.run.owner.key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5,
                               burst + duplicate_end, sizeof(burst) - duplicate_end) == 52U);
    assert(companion_u5_s3_uart_adapter_dma_push(&f.uart, burst, sizeof(burst)) == sizeof(burst));
    const uint32_t generation = f.run.owner.generation;
    (void)companion_u5_s3_uart_adapter_drain(&f.uart, 3000U, 32U);
    companion_cota_runtime_poll(&f.run, 3000U);
    uint8_t reason = 0U;
    assert(u5_cota_session_owner_snapshot_reject_take(&f.run.owner, 4U, &reason) &&
           reason == unavailable[0]);
    /* The decision target polls from the previous start time. Its next
     * request can begin immediately after a delayed reply was consumed. */
    assert(u5_cota_session_owner_snapshot_start(&f.run.owner, 4U, 1000U));
    for (uint32_t now = 3020U; now <= 3080U; now += 20U) {
        (void)companion_u5_s3_uart_adapter_drain(&f.uart, now, 32U);
        companion_cota_runtime_poll(&f.run, now);
        assert(!f.run.recovery && f.run.owner.generation == generation &&
               f.run.owner.snapshot_state == U5_COTA_SNAPSHOT_WAIT &&
               f.run.owner.snapshot_received_at_ms == 0U);
        if (f.run.tx_active && f.active_length == 52U)
            companion_cota_runtime_tx_complete(&f.run);
    }
    assert(f.durable_state_calls == 1U && f.run.tx_active &&
           u5_cota_auth_decode(f.active, f.active_length, f.run.owner.key_u5_to_s3,
                               U5_COTA_AUTH_U5_TO_S3, f.run.owner.authenticated_session, &reply));
    assert(reply.operation == 17U && reply.flags == 1U && reply.sequence == durable.sequence &&
           reply.payload_length == sizeof(f.durable_state));

    snapshot.sequence = 3U;
    const size_t next_bytes = u5_cota_auth_encode(&snapshot, f.run.owner.key_s3_to_u5,
                                                  U5_COTA_AUTH_S3_TO_U5, burst, sizeof(burst));
    assert(next_bytes == snapshot_bytes);
    companion_cota_runtime_tx_complete(&f.run);
    inject(&f, burst, next_bytes);
    companion_cota_runtime_poll(&f.run, 3100U);
    assert(!f.run.recovery && f.run.owner.snapshot_received_at_ms == 3100U &&
           u5_cota_session_owner_snapshot_reject_take(&f.run.owner, 4U, &reason) &&
           reason == unavailable[0]);
}

static void test_application_traffic_after_pair_auth(void) {
    fixture_t f;
    assert(!companion_cota_runtime_application_available(NULL));
    memset(&f, 0, sizeof(f));
    assert(!companion_cota_runtime_application_available(&f.run));
    establish_authenticated(&f);
    assert(f.run.owner.state == U5_COTA_OWNER_ACTIVE && f.run.owner.pair_authenticated);
    assert(companion_cota_runtime_application_available(&f.run));
    f.run.admit.progress.state = U5_COTA_ADMIT_CHECKING;
    assert(!companion_cota_runtime_application_available(&f.run));
    f.run.admit.progress.state = U5_COTA_ADMIT_VERIFIED;
    assert(companion_cota_runtime_application_available(&f.run));
    for (unsigned state = COMPANION_U5_COTA_INSTALL_PREPARING;
         state <= COMPANION_U5_COTA_INSTALL_BEGIN_PENDING; ++state) {
        f.run.install.state = (companion_u5_cota_install_state_t)state;
        assert(!companion_cota_runtime_application_available(&f.run));
    }
    f.run.install.state = COMPANION_U5_COTA_INSTALL_IDLE;
    f.run.install_reset_pending = true;
    assert(!companion_cota_runtime_application_available(&f.run));
    f.run.install_reset_pending = false;
    f.run.rollback_reset_pending = true;
    assert(!companion_cota_runtime_application_available(&f.run));
    f.run.rollback_reset_pending = false;
    f.uart.cota_quarantined = true;
    assert(!companion_cota_runtime_application_available(&f.run));
    f.uart.cota_quarantined = false;
    atomic_fetch_add_explicit(&f.uart.rx_discontinuity_sequence, 1U, memory_order_relaxed);
    assert(!companion_cota_runtime_application_available(&f.run));
    establish_authenticated(&f);
    companion_cota_runtime_invalidate(&f.run);
    assert(!companion_cota_runtime_application_available(&f.run));
}

int main(void) {
    test_application_traffic_after_pair_auth();
    test_tx7_source_change_without_u5_reset();
    test_durable_admission_keeps_paired_reconnect_alive();
    test_authenticated_runtime_routes_and_reader();
    test_split_authenticated_read_reply(false, false);
    test_split_authenticated_read_reply(true, false);
    test_split_authenticated_read_reply(false, true);
    test_snapshot_retry_burst_before_durable_query();
    const uint32_t epochs[] = {3U, 0U};
    for (unsigned index = 0U; index < 2U; ++index) {
        runtime_test_epoch = epochs[index];
        test_health_codec();
        test_reverse_health_binding_and_replay();
        test_decide_requires_exact_durable_readback();
        test_reverse_snapshot_unbound_and_malformed();
        test_authenticated_durable_state_route();
        test_first_source_snapshot_and_replay();
        test_reverse_snapshot_binding_and_replay();
        test_reverse_snapshot_while_outbound_snapshot_waits();
        test_trial_requery_after_reboot_does_not_reset();
        test_authenticated_trial_rebind_recovers_before_reply();
        test_rollback_replay_drain_source_and_authority();
        test_invalidate_suspends_install();
        test_install_resume_auth_and_snapshot_age();
        test_admit_binding_rejects_incomplete_config();
        test_admit_binding_and_incremental_read();
        test_admit_waits_for_current_snapshot();
        test_source_policy_bootstrap_and_faults();
        test_probe_replay_and_isolation();
        test_probe_invalid_and_reboot();
        test_hello_async_and_replay();
        test_queue_and_timeouts();
        test_maintenance_drain_only_existing_tx();
        test_rng_failure_legacy();
        test_faults_and_partial();
        test_quiet_and_old_session();
        test_loss_before_send_and_unhandled_request();
        test_trust_operation_runtime(false, false);
        test_trust_operation_runtime(true, false);
        test_trust_operation_runtime(true, true);
    }
    printf("U5 runtime: async TX/RNG/recovery/probe/bidirectional SNAPSHOT, installer cancellation "
           "and trial "
           "requery PASS; host "
           "storage=%zu\n",
           sizeof(companion_cota_runtime_t));
    return 0;
}
