#include "ota_target_backend.h"
#include "cbor.h"
#include "cota_successor_binding.h"

#include <windows.h>
#include <bcrypt.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum {
    U5_OFFSET = 8192U,
    U5_BYTES = 5000U,
    S3_OFFSET = 13312U,
    S3_BYTES = 3U * COMPANION_COTA_VERIFY_STEP_BYTES + 317U,
    PACKAGE_BYTES = S3_OFFSET + S3_BYTES
};

typedef struct {
    BCRYPT_ALG_HANDLE algorithm;
    BCRYPT_HASH_HANDLE hash;
} host_sha_t;

_Static_assert(sizeof(host_sha_t) <= sizeof(mbedtls_sha256_context), "host SHA context bounds");

typedef struct {
    uint8_t package[PACKAGE_BYTES], flash[S3_BYTES];
    companion_cota_policy_t policy;
    companion_cota_workspace_t workspace;
    companion_s3_ota_target_backend_t backend;
    companion_joint_ota_t coordinator;
    companion_s3_ota_target_facts_t facts;
    esp_partition_t running, target;
    const esp_partition_t *boot;
    esp_app_desc_t running_desc;
    size_t written, readback_bytes, source_bytes;
    uint32_t fail_source_offset, fail_partition_offset, now, expires;
    unsigned source_calls, partition_calls, begin_calls, write_calls, end_calls, abort_calls;
    unsigned boot_calls, gate_calls, facts_calls, reject_gate_call, wait_gate_call;
    bool allow, authorization_busy, peer_available, facts_available, live_handle, signature_ok;
    bool peer_unsafe;
    unsigned unsafe_gate_call, scheduler_wait_gate_call;
    bool begin_failure, write_failure, end_failure, abort_failure, description_failure;
    bool hash_start_failure, hash_update_failure, hash_finish_failure;
    bool revoke_on_source_read, revoke_on_partition_read, boot_failure;
} fixture_t;

static fixture_t fixture;
static unsigned active_hashes, cases;

static host_sha_t host_sha_get(const mbedtls_sha256_context *context) {
    host_sha_t state;
    memcpy(&state, context, sizeof(state));
    return state;
}

void mbedtls_sha256_init(mbedtls_sha256_context *context) { memset(context, 0, sizeof(*context)); }

void mbedtls_sha256_free(mbedtls_sha256_context *context) {
    const host_sha_t state = host_sha_get(context);
    if (state.hash != NULL) {
        assert(BCryptDestroyHash(state.hash) >= 0 && active_hashes != 0U);
        --active_hashes;
    }
    if (state.algorithm != NULL) {
        assert(BCryptCloseAlgorithmProvider(state.algorithm, 0) >= 0);
    }
    memset(context, 0, sizeof(*context));
}

int mbedtls_sha256_starts(mbedtls_sha256_context *context, int is224) {
    host_sha_t state = {0};
    if (fixture.hash_start_failure || is224 != 0 ||
        BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) {
        return -1;
    }
    const NTSTATUS status = BCryptCreateHash(state.algorithm, &state.hash, NULL, 0, NULL, 0, 0);
    memcpy(context, &state, sizeof(state));
    if (status < 0) {
        return -1;
    }
    ++active_hashes;
    return 0;
}

int mbedtls_sha256_update(mbedtls_sha256_context *context, const uint8_t *input, size_t bytes) {
    const host_sha_t state = host_sha_get(context);
    if (fixture.hash_update_failure || bytes > UINT32_MAX || state.hash == NULL) {
        return -1;
    }
    return BCryptHashData(state.hash, (PUCHAR)input, (ULONG)bytes, 0) >= 0 ? 0 : -1;
}

int mbedtls_sha256_finish(mbedtls_sha256_context *context, uint8_t output[32]) {
    const host_sha_t state = host_sha_get(context);
    return !fixture.hash_finish_failure && state.hash != NULL &&
                   BCryptFinishHash(state.hash, output, 32U, 0) >= 0
               ? 0
               : -1;
}

int mbedtls_sha256(const uint8_t *input, size_t bytes, uint8_t output[32], int is224) {
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    const int result = mbedtls_sha256_starts(&context, is224) != 0 ||
                               mbedtls_sha256_update(&context, input, bytes) != 0 ||
                               mbedtls_sha256_finish(&context, output) != 0
                           ? -1
                           : 0;
    mbedtls_sha256_free(&context);
    return result;
}

#include "hash-region.inc"

bool companion_cota_verify_es256(const uint8_t *public_key, size_t public_key_bytes,
                                 const uint8_t *digest, size_t digest_bytes,
                                 const uint8_t *signature, size_t signature_bytes) {
    assert(public_key != NULL && public_key_bytes == 65U && digest != NULL && digest_bytes == 32U &&
           signature != NULL && signature_bytes == 64U);
    return fixture.signature_ok;
}

static companion_s3_ota_target_gate_t gate(void *context, bool activating) {
    fixture_t *f = context;
    assert(f == &fixture);
    ++f->gate_calls;
    assert(f->backend.state != COMPANION_S3_OTA_TARGET_FAULT);
    if (activating) {
        assert(f->coordinator.record.stage == COMPANION_JOINT_OTA_S3_TRIAL);
    }
    if (!f->allow || f->now >= f->expires || f->gate_calls == f->reject_gate_call) {
        return COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED;
    }
    if (f->authorization_busy) {
        return COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION;
    }
    if (f->peer_unsafe || f->gate_calls == f->unsafe_gate_call) {
        return COMPANION_S3_OTA_GATE_PEER_UNSAFE;
    }
    if (f->gate_calls == f->scheduler_wait_gate_call) {
        return COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER;
    }
    return f->peer_available && f->gate_calls != f->wait_gate_call
               ? COMPANION_S3_OTA_GATE_ALLOWED
               : COMPANION_S3_OTA_GATE_WAIT_PEER;
}

static bool read_facts(void *context, companion_s3_ota_target_facts_t *facts) {
    fixture_t *f = context;
    assert(f == &fixture);
    ++f->facts_calls;
    *facts = f->facts;
    return f->facts_available;
}

static bool read_package(void *context, uint32_t offset, uint8_t *out, size_t bytes) {
    fixture_t *f = context;
    assert(f == &fixture && out != NULL && bytes != 0U);
    assert(bytes <= COMPANION_COTA_VERIFY_STEP_BYTES && offset <= PACKAGE_BYTES &&
           bytes <= PACKAGE_BYTES - offset);
    ++f->source_calls;
    f->source_bytes += bytes;
    if (f->revoke_on_source_read) {
        f->allow = false;
    }
    if (offset == f->fail_source_offset) {
        return false;
    }
    memcpy(out, f->package + offset, bytes);
    return true;
}

const esp_partition_t *esp_ota_get_running_partition(void) { return &fixture.running; }
const esp_partition_t *esp_ota_get_boot_partition(void) { return fixture.boot; }
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *start) {
    assert(start == NULL);
    return &fixture.target;
}

esp_err_t esp_ota_get_partition_description(const esp_partition_t *partition,
                                            esp_app_desc_t *description) {
    assert(partition != NULL && description != NULL);
    if (fixture.description_failure) {
        return ESP_FAIL;
    }
    if (partition == &fixture.running) {
        *description = fixture.running_desc;
    } else {
        assert(partition == &fixture.target);
        memcpy(description,
               fixture.flash + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t),
               sizeof(*description));
    }
    return ESP_OK;
}

esp_err_t esp_ota_begin(const esp_partition_t *partition, size_t bytes, esp_ota_handle_t *handle) {
    assert(partition == &fixture.target && bytes == OTA_WITH_SEQUENTIAL_WRITES && handle != NULL);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_BEGINNING && !fixture.live_handle);
    assert(!fixture.backend.verifier.active && active_hashes == 0U);
    ++fixture.begin_calls;
    if (fixture.begin_failure) {
        return ESP_FAIL;
    }
    fixture.live_handle = true;
    *handle = 0xc07aU;
    return ESP_OK;
}

esp_err_t esp_ota_write(esp_ota_handle_t handle, const void *data, size_t bytes) {
    assert(handle == 0xc07aU && fixture.live_handle && data == fixture.workspace.payload);
    assert(bytes != 0U && bytes <= COMPANION_COTA_VERIFY_STEP_BYTES);
    assert(fixture.written <= S3_BYTES && bytes <= S3_BYTES - fixture.written);
    assert(fixture.allow && fixture.now < fixture.expires);
    ++fixture.write_calls;
    if (fixture.write_failure) {
        return ESP_FAIL;
    }
    memcpy(fixture.flash + fixture.written, data, bytes);
    fixture.written += bytes;
    return ESP_OK;
}

esp_err_t esp_ota_end(esp_ota_handle_t handle) {
    assert(handle == 0xc07aU && fixture.live_handle && fixture.written == S3_BYTES);
    assert(fixture.allow && fixture.now < fixture.expires);
    ++fixture.end_calls;
    fixture.live_handle = false;
    return fixture.end_failure ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_ota_abort(esp_ota_handle_t handle) {
    assert(handle == 0xc07aU && fixture.live_handle);
    ++fixture.abort_calls;
    if (fixture.abort_failure) {
        return ESP_FAIL;
    }
    fixture.live_handle = false;
    return ESP_OK;
}

esp_err_t esp_partition_read(const esp_partition_t *partition, size_t offset, void *out,
                             size_t bytes) {
    assert(partition == &fixture.target && out != NULL && bytes != 0U);
    assert(bytes <= COMPANION_COTA_VERIFY_STEP_BYTES && offset <= S3_BYTES &&
           bytes <= S3_BYTES - offset);
    ++fixture.partition_calls;
    fixture.readback_bytes += bytes;
    if (fixture.revoke_on_partition_read) {
        fixture.allow = false;
    }
    if (offset == fixture.fail_partition_offset) {
        return ESP_FAIL;
    }
    memcpy(out, fixture.flash + offset, bytes);
    return ESP_OK;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *partition) {
    assert(partition == &fixture.target && !fixture.live_handle);
    ++fixture.boot_calls;
    if (fixture.boot_failure) {
        return ESP_FAIL;
    }
    fixture.boot = partition;
    return ESP_OK;
}

#define ENCODE(call) assert((call) == CborNoError)

static void encode_package(uint32_t version, const char *release) {
    uint8_t payload[4096], protected[64], envelope[4096], digest[32], signature[64] = {1U};
    CborEncoder root, map, images, image, array, empty;
    const char *hardware[2] = {"STM32U575", "ESP32-S3-N16R8"};
    const char *from[2] = {"u5-old", "s3-old"};
    const char *to[2] = {"u5-new", "s3-new"};
    const uint32_t offsets[2] = {U5_OFFSET, S3_OFFSET}, sizes[2] = {U5_BYTES, S3_BYTES};
    const uint8_t kid = 1U;
    cbor_encoder_init(&root, payload, sizeof(payload), 0);
    ENCODE(cbor_encoder_create_map(&root, &map, 6U));
    ENCODE(cbor_encode_uint(&map, 1U));
    ENCODE(cbor_encode_uint(&map, version));
    ENCODE(cbor_encode_uint(&map, 2U));
    ENCODE(cbor_encode_text_stringz(&map, release));
    ENCODE(cbor_encode_uint(&map, 3U));
    ENCODE(cbor_encode_text_stringz(&map, "development"));
    ENCODE(cbor_encode_uint(&map, 4U));
    ENCODE(cbor_encode_text_stringz(&map, "development"));
    ENCODE(cbor_encode_uint(&map, 5U));
    ENCODE(cbor_encode_uint(&map, 1U));
    ENCODE(cbor_encode_uint(&map, 6U));
    ENCODE(cbor_encoder_create_array(&map, &images, 2U));
    for (unsigned i = 0U; i < 2U; ++i) {
        ENCODE(cbor_encoder_create_map(&images, &image, 8U));
        ENCODE(cbor_encode_uint(&image, 1U));
        ENCODE(cbor_encode_uint(&image, i + 1U));
        ENCODE(cbor_encode_uint(&image, 2U));
        ENCODE(cbor_encode_text_stringz(&image, hardware[i]));
        ENCODE(cbor_encode_uint(&image, 3U));
        ENCODE(cbor_encode_text_stringz(&image, from[i]));
        ENCODE(cbor_encode_uint(&image, 4U));
        ENCODE(cbor_encode_text_stringz(&image, to[i]));
        ENCODE(cbor_encode_uint(&image, 5U));
        ENCODE(cbor_encode_uint(&image, 3U));
        ENCODE(cbor_encode_uint(&image, 6U));
        ENCODE(cbor_encode_uint(&image, offsets[i]));
        ENCODE(cbor_encode_uint(&image, 7U));
        ENCODE(cbor_encode_uint(&image, sizes[i]));
        ENCODE(cbor_encode_uint(&image, 8U));
        assert(mbedtls_sha256(fixture.package + offsets[i], sizes[i], digest, 0) == 0);
        ENCODE(cbor_encode_byte_string(&image, digest, sizeof(digest)));
        ENCODE(cbor_encoder_close_container_checked(&images, &image));
    }
    ENCODE(cbor_encoder_close_container_checked(&map, &images));
    ENCODE(cbor_encoder_close_container_checked(&root, &map));
    const size_t payload_bytes = cbor_encoder_get_buffer_size(&root, payload);
    assert(mbedtls_sha256(payload, payload_bytes, fixture.coordinator.record.manifest_sha256, 0) ==
           0);
    cbor_encoder_init(&root, protected, sizeof(protected), 0);
    ENCODE(cbor_encoder_create_map(&root, &map, 2U));
    ENCODE(cbor_encode_uint(&map, 1U));
    ENCODE(cbor_encode_int(&map, -7));
    ENCODE(cbor_encode_uint(&map, 4U));
    ENCODE(cbor_encode_byte_string(&map, &kid, 1U));
    ENCODE(cbor_encoder_close_container_checked(&root, &map));
    const size_t protected_bytes = cbor_encoder_get_buffer_size(&root, protected);
    cbor_encoder_init(&root, envelope, sizeof(envelope), 0);
    ENCODE(cbor_encode_tag(&root, 18U));
    ENCODE(cbor_encoder_create_array(&root, &array, 4U));
    ENCODE(cbor_encode_byte_string(&array, protected, protected_bytes));
    ENCODE(cbor_encoder_create_map(&array, &empty, 0U));
    ENCODE(cbor_encoder_close_container_checked(&array, &empty));
    ENCODE(cbor_encode_byte_string(&array, payload, payload_bytes));
    ENCODE(cbor_encode_byte_string(&array, signature, sizeof(signature)));
    ENCODE(cbor_encoder_close_container_checked(&root, &array));
    const size_t envelope_bytes = cbor_encoder_get_buffer_size(&root, envelope);
    memcpy(fixture.package, "COTA\1\0\40\0", 8U);
    const uint32_t fields[4] = {PACKAGE_BYTES, 32U, (uint32_t)envelope_bytes, U5_OFFSET};
    for (unsigned i = 0U; i < 4U; ++i) {
        for (unsigned j = 0U; j < 4U; ++j) {
            fixture.package[8U + 4U * i + j] = (uint8_t)(fields[i] >> (8U * j));
        }
    }
    assert(envelope_bytes <= sizeof(envelope));
    memcpy(fixture.package + 32U, envelope, envelope_bytes);
}

static void defaults(void) {
    assert(active_hashes == 0U && !fixture.live_handle);
    memset(&fixture, 0, sizeof(fixture));
    memset(fixture.package + U5_OFFSET, 0x31, U5_BYTES);
    memset(fixture.package + S3_OFFSET, 0x42, S3_BYTES);
    memset(fixture.flash, 0xff, sizeof(fixture.flash));
    const esp_image_header_t header = {.magic = ESP_IMAGE_HEADER_MAGIC,
                                       .segment_count = 1U,
                                       .chip_id = ESP_CHIP_ID_ESP32S3,
                                       .hash_appended = 1U};
    const esp_image_segment_header_t segment = {.data_len = S3_BYTES - sizeof(header) -
                                                            sizeof(esp_image_segment_header_t)};
    const esp_app_desc_t desc = {
        .magic_word = ESP_APP_DESC_MAGIC_WORD, .secure_version = 3U, .version = "s3-new"};
    memcpy(fixture.package + S3_OFFSET, &header, sizeof(header));
    memcpy(fixture.package + S3_OFFSET + sizeof(header), &segment, sizeof(segment));
    memcpy(fixture.package + S3_OFFSET + sizeof(header) + sizeof(segment), &desc, sizeof(desc));
    fixture.policy = (companion_cota_policy_t){.environment = "development",
                                               .channel = "development",
                                               .hardware = {"STM32U575", "ESP32-S3-N16R8"},
                                               .current_version = {"u5-old", "s3-old"},
                                               .rollback_floor = {2U, 2U}};
    fixture.policy.keys[0].enabled = true;
    fixture.policy.keys[0].id[0] = 1U;
    fixture.policy.keys[0].id_bytes = 1U;
    fixture.policy.keys[0].public_key[0] = 4U;
    fixture.coordinator.initialized = true;
    fixture.coordinator.record.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    fixture.coordinator.record.transaction_id = 7U;
    fixture.facts = (companion_s3_ota_target_facts_t){true, true, true};
    fixture.facts_available = fixture.allow = fixture.peer_available = fixture.signature_ok = true;
    fixture.expires = 100U;
    fixture.fail_source_offset = fixture.fail_partition_offset = UINT32_MAX;
    fixture.running = (esp_partition_t){.address = 0x410000U,
                                        .size = S3_BYTES,
                                        .type = ESP_PARTITION_TYPE_APP,
                                        .subtype = ESP_PARTITION_SUBTYPE_APP_OTA_0};
    fixture.target = fixture.running;
    fixture.target.address = 0x910000U;
    fixture.target.subtype = ESP_PARTITION_SUBTYPE_APP_OTA_1;
    fixture.boot = &fixture.running;
    fixture.running_desc = (esp_app_desc_t){
        .magic_word = ESP_APP_DESC_MAGIC_WORD, .secure_version = 2U, .version = "s3-old"};
    encode_package(1U, "stream-release");
    assert(companion_s3_ota_target_backend_init(&fixture.backend, &fixture.facts, gate, read_facts,
                                                &fixture));
}

static companion_s3_ota_target_result_t begin(void) {
    return companion_s3_ota_target_stage_begin(&fixture.backend, &fixture.coordinator, read_package,
                                               &fixture, PACKAGE_BYTES, &fixture.policy,
                                               &fixture.workspace);
}

static companion_s3_ota_target_result_t step(void) {
    const companion_s3_ota_target_state_t state = fixture.backend.state;
    const unsigned source = fixture.source_calls, reads = fixture.partition_calls;
    const unsigned writes = fixture.write_calls;
    const size_t source_bytes = fixture.source_bytes, read_bytes = fixture.readback_bytes;
    const companion_s3_ota_target_result_t result =
        companion_s3_ota_target_stage_step(&fixture.backend, &fixture.coordinator);
    assert(fixture.write_calls - writes <= 1U && fixture.partition_calls - reads <= 1U);
    assert(fixture.source_bytes - source_bytes <= COMPANION_COTA_VERIFY_STEP_BYTES);
    assert(fixture.readback_bytes - read_bytes <= COMPANION_COTA_VERIFY_STEP_BYTES);
    if (state != COMPANION_S3_OTA_TARGET_BEGINNING) {
        assert(fixture.source_calls - source <= 1U);
    }
    if (state == COMPANION_S3_OTA_TARGET_VERIFYING) {
        assert(fixture.begin_calls == 0U && fixture.write_calls == 0U);
    }
    assert(fixture.boot_calls == 0U);
    if (fixture.backend.state == COMPANION_S3_OTA_TARGET_READY) {
        assert(fixture.readback_bytes >= S3_BYTES && fixture.written == S3_BYTES);
        assert(fixture.end_calls == 1U && active_hashes == 0U && !fixture.live_handle);
    }
    return result;
}

static void reach(companion_s3_ota_target_state_t state) {
    assert(begin().accepted);
    unsigned steps = 0U;
    while (fixture.backend.state != state) {
        assert(++steps < 32U);
        assert(step().accepted);
    }
}

static void expect_fault(companion_s3_ota_target_reason_t reason) {
    const companion_s3_ota_target_result_t result = step();
    assert(!result.accepted && result.reason == reason);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_FAULT && active_hashes == 0U);
    assert(!fixture.live_handle && !fixture.backend.active && !fixture.backend.hashing &&
           !fixture.backend.verifier.active);
    assert(!companion_s3_ota_target_backend_init(&fixture.backend, &fixture.facts, gate, read_facts,
                                                 &fixture));
    assert(companion_s3_ota_target_abort(&fixture.backend).accepted);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_FAULT && !begin().accepted);
    ++cases;
}

static void test_lifecycle_and_cancellation(void) {
    defaults();
    assert(!companion_s3_ota_target_stage_step(NULL, &fixture.coordinator).accepted);
    assert(!step().accepted && fixture.backend.state == COMPANION_S3_OTA_TARGET_IDLE);
    reach(COMPANION_S3_OTA_TARGET_READY);
    assert(fixture.begin_calls == 1U && fixture.write_calls == 4U &&
           fixture.partition_calls == 4U && fixture.source_calls == 16U);
    assert(memcmp(fixture.flash, fixture.package + S3_OFFSET, S3_BYTES) == 0);
    assert(!companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator).accepted);
    fixture.coordinator.record.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    fixture.allow = false;
    assert(!companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator).accepted);
    assert(fixture.boot_calls == 0U);
    fixture.allow = true;
    fixture.peer_available = false;
    assert(companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator).reason ==
           COMPANION_S3_OTA_TARGET_WAIT_GATE);
    assert(fixture.boot_calls == 0U && fixture.backend.state == COMPANION_S3_OTA_TARGET_READY);
    fixture.peer_available = true;
    assert(companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator).accepted);
    assert(fixture.boot_calls == 1U && fixture.backend.state == COMPANION_S3_OTA_TARGET_ACTIVATED);
    assert(!companion_s3_ota_target_abort(&fixture.backend).accepted);
    ++cases;

    for (companion_s3_ota_target_state_t state = COMPANION_S3_OTA_TARGET_VERIFYING;
         state <= COMPANION_S3_OTA_TARGET_READY; ++state) {
        defaults();
        reach(state);
        assert(companion_s3_ota_target_abort(&fixture.backend).accepted);
        assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_IDLE && !fixture.live_handle &&
               active_hashes == 0U && fixture.backend.read == NULL &&
               fixture.backend.workspace == NULL);
        assert(begin().accepted);
        assert(companion_s3_ota_target_abort(&fixture.backend).accepted);
        ++cases;
    }
}

static void test_per_slice_guards(void) {
    for (companion_s3_ota_target_state_t state = COMPANION_S3_OTA_TARGET_VERIFYING;
         state <= COMPANION_S3_OTA_TARGET_READING_BACK; ++state) {
        for (unsigned fault = 0U; fault < 9U; ++fault) {
            defaults();
            reach(state);
            companion_s3_ota_target_reason_t reason = COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED;
            switch (fault) {
            case 0U:
                fixture.allow = false;
                reason = COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED;
                break;
            case 1U:
                fixture.now = fixture.expires;
                reason = COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED;
                break;
            case 2U:
                ++fixture.coordinator.record.transaction_id;
                break;
            case 3U:
                fixture.coordinator.record.stage = COMPANION_JOINT_OTA_S3_TRIAL;
                break;
            case 4U:
                fixture.coordinator.record.manifest_sha256[0] ^= 1U;
                break;
            case 5U:
                fixture.coordinator.faulted = true;
                break;
            case 6U:
                fixture.facts_available = false;
                reason = COMPANION_S3_OTA_TARGET_NOT_BOUND;
                break;
            case 7U:
                fixture.facts.secure_boot_facts_verified = false;
                reason = COMPANION_S3_OTA_TARGET_NOT_BOUND;
                break;
            default:
                fixture.facts.physical_binding_released = false;
                reason = COMPANION_S3_OTA_TARGET_NOT_BOUND;
                break;
            }
            const unsigned operations =
                fixture.begin_calls + fixture.write_calls + fixture.end_calls;
            expect_fault(reason);
            assert(operations == fixture.begin_calls + fixture.write_calls + fixture.end_calls);
        }
    }
    defaults();
    reach(COMPANION_S3_OTA_TARGET_BEGINNING);
    fixture.reject_gate_call = fixture.gate_calls + 2U;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
    assert(fixture.begin_calls == 0U);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.revoke_on_source_read = true;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
    assert(fixture.write_calls == 0U && fixture.abort_calls == 1U);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_READING_BACK);
    while (fixture.backend.offset + COMPANION_COTA_VERIFY_STEP_BYTES < S3_BYTES) {
        assert(step().accepted);
    }
    fixture.revoke_on_partition_read = true;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
}

static void finish_after_peer_refresh(void) {
    while (fixture.backend.state != COMPANION_S3_OTA_TARGET_READY) {
        assert(step().accepted);
    }
    assert(memcmp(fixture.flash, fixture.package + S3_OFFSET, S3_BYTES) == 0);
    ++cases;
}

static void expect_gate_wait(companion_s3_ota_target_gate_t gate_reason) {
    const companion_s3_ota_target_state_t state = fixture.backend.state;
    const uint32_t offset = fixture.backend.offset;
    const unsigned operations = fixture.begin_calls + fixture.write_calls + fixture.end_calls;
    const bool live_handle = fixture.live_handle;
    const unsigned hashes = active_hashes;
    const companion_s3_ota_target_result_t result = step();
    assert(!result.accepted && result.reason == COMPANION_S3_OTA_TARGET_WAIT_GATE &&
           result.gate_reason == gate_reason);
    assert(fixture.backend.state == state && fixture.backend.offset == offset &&
           fixture.live_handle == live_handle && active_hashes == hashes);
    assert(operations == fixture.begin_calls + fixture.write_calls + fixture.end_calls &&
           fixture.abort_calls == 0U);
}

static void test_peer_refresh_preserves_staging(void) {
    defaults();
    fixture.authorization_busy = true;
    const companion_s3_ota_target_result_t initial_wait = begin();
    assert(!initial_wait.accepted && initial_wait.reason == COMPANION_S3_OTA_TARGET_WAIT_GATE &&
           initial_wait.gate_reason == COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_IDLE && fixture.source_calls == 0U &&
           fixture.begin_calls == 0U && fixture.write_calls == 0U && fixture.abort_calls == 0U);
    fixture.authorization_busy = false;
    assert(begin().accepted);
    finish_after_peer_refresh();
    ++cases;

    defaults();
    fixture.peer_available = false;
    assert(begin().reason == COMPANION_S3_OTA_TARGET_WAIT_GATE);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_IDLE && fixture.source_calls == 0U);
    for (companion_s3_ota_target_state_t state = COMPANION_S3_OTA_TARGET_VERIFYING;
         state <= COMPANION_S3_OTA_TARGET_READING_BACK; ++state) {
        defaults();
        reach(state);
        fixture.peer_available = false;
        expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER);
        fixture.peer_available = true;
        finish_after_peer_refresh();
    }
    defaults();
    reach(COMPANION_S3_OTA_TARGET_BEGINNING);
    fixture.wait_gate_call = fixture.gate_calls + 2U;
    expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER);
    finish_after_peer_refresh();
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    assert(step().accepted);
    fixture.wait_gate_call = fixture.gate_calls + 2U;
    expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER);
    finish_after_peer_refresh();
    defaults();
    reach(COMPANION_S3_OTA_TARGET_READING_BACK);
    while (fixture.backend.offset + COMPANION_COTA_VERIFY_STEP_BYTES < S3_BYTES) {
        assert(step().accepted);
    }
    fixture.wait_gate_call = fixture.gate_calls + 2U;
    expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER);
    finish_after_peer_refresh();
    assert(fixture.readback_bytes == S3_BYTES + S3_BYTES % COMPANION_COTA_VERIFY_STEP_BYTES);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.peer_available = false;
    expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER);
    fixture.now = fixture.expires;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
    assert(fixture.abort_calls == 1U);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.authorization_busy = true;
    expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION);
    fixture.authorization_busy = false;
    finish_after_peer_refresh();
}

static void test_unsafe_peer_waits_only_before_sdk_begin(void) {
    defaults();
    fixture.peer_unsafe = true;
    const companion_s3_ota_target_result_t initial = begin();
    assert(!initial.accepted && initial.gate_reason == COMPANION_S3_OTA_GATE_PEER_UNSAFE &&
           fixture.backend.state == COMPANION_S3_OTA_TARGET_IDLE && fixture.source_calls == 0U);

    defaults();
    reach(COMPANION_S3_OTA_TARGET_VERIFYING);
    fixture.peer_unsafe = true;
    const unsigned checked = fixture.source_calls;
    for (unsigned i = 0; i < 3U; ++i) {
        expect_gate_wait(COMPANION_S3_OTA_GATE_PEER_UNSAFE);
        assert(fixture.source_calls == checked);
    }
    fixture.peer_unsafe = false;
    finish_after_peer_refresh();

    defaults();
    reach(COMPANION_S3_OTA_TARGET_BEGINNING);
    fixture.unsafe_gate_call = fixture.gate_calls + 2U;
    expect_gate_wait(COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    assert(fixture.begin_calls == 0U);
    finish_after_peer_refresh();

    defaults();
    reach(COMPANION_S3_OTA_TARGET_VERIFYING);
    fixture.peer_unsafe = true;
    expect_gate_wait(COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    fixture.now = fixture.expires;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
    assert(fixture.begin_calls == 0U && fixture.abort_calls == 0U);

    for (companion_s3_ota_target_state_t state = COMPANION_S3_OTA_TARGET_WRITING;
         state <= COMPANION_S3_OTA_TARGET_READING_BACK; ++state) {
        defaults();
        reach(state);
        const unsigned writes = fixture.write_calls, ends = fixture.end_calls;
        fixture.peer_unsafe = true;
        expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
        assert(fixture.write_calls == writes && fixture.end_calls == ends &&
               fixture.abort_calls == (state == COMPANION_S3_OTA_TARGET_READING_BACK ? 0U : 1U));
    }
}

static void test_scheduler_wait_during_write_preserves_exact_offset(void) {
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    assert(step().accepted && fixture.backend.offset > 0U);
    const uint32_t offset = fixture.backend.offset;
    for (unsigned i = 0; i < 3U; ++i) {
        fixture.scheduler_wait_gate_call = fixture.gate_calls + 2U;
        expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER);
        assert(fixture.backend.offset == offset);
    }
    finish_after_peer_refresh();
    assert(fixture.begin_calls == 1U && fixture.write_calls == 4U);

    defaults();
    reach(COMPANION_S3_OTA_TARGET_FINISHING);
    fixture.scheduler_wait_gate_call = fixture.gate_calls + 1U;
    expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER);
    fixture.now = fixture.expires;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
    assert(fixture.end_calls == 0U && fixture.boot_calls == 0U && fixture.abort_calls == 1U);
}

static void test_recurring_scheduler_loss_through_activation(void) {
    defaults();
    fixture.expires = 900000U;
    assert(begin().accepted);
    for (companion_s3_ota_target_state_t state = COMPANION_S3_OTA_TARGET_VERIFYING;
         state <= COMPANION_S3_OTA_TARGET_READING_BACK; ++state) {
        assert(fixture.backend.state == state);
        fixture.now += 27000U;
        for (unsigned sample = 0U; sample < 3U; ++sample) {
            /* Exercise the late gate at SDK begin, mid-write and the final readback slice. */
            const unsigned gate = fixture.gate_calls +
                                  (state == COMPANION_S3_OTA_TARGET_VERIFYING ||
                                           state == COMPANION_S3_OTA_TARGET_FINISHING
                                       ? 1U
                                       : 2U);
            if (state < COMPANION_S3_OTA_TARGET_WRITING) {
                fixture.unsafe_gate_call = gate;
                expect_gate_wait(COMPANION_S3_OTA_GATE_PEER_UNSAFE);
            } else {
                fixture.scheduler_wait_gate_call = gate;
                expect_gate_wait(COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER);
            }
            fixture.now += 1000U;
        }
        unsigned steps = 0U;
        while (fixture.backend.state == state) {
            assert(++steps < 32U && step().accepted);
        }
        if (state == COMPANION_S3_OTA_TARGET_BEGINNING) {
            assert(step().accepted && fixture.backend.offset == COMPANION_COTA_VERIFY_STEP_BYTES);
        } else if (state == COMPANION_S3_OTA_TARGET_FINISHING) {
            for (unsigned slice = 0U; slice < 3U; ++slice) {
                assert(step().accepted);
            }
            assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_READING_BACK &&
                   fixture.backend.offset == 3U * COMPANION_COTA_VERIFY_STEP_BYTES);
        }
    }
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_READY);
    assert(fixture.begin_calls == 1U && fixture.end_calls == 1U && fixture.write_calls == 4U &&
           fixture.abort_calls == 0U && memcmp(fixture.flash, fixture.package + S3_OFFSET, S3_BYTES) == 0);

    fixture.coordinator.record.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    fixture.peer_unsafe = true;
    fixture.now += 27000U;
    for (unsigned sample = 0U; sample < 3U; ++sample) {
        const companion_s3_ota_target_result_t result =
            companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator);
        assert(!result.accepted && result.gate_reason == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
        assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_READY && fixture.boot_calls == 0U &&
               fixture.boot == &fixture.running);
        fixture.now += 1000U;
    }
    fixture.peer_unsafe = false;
    assert(companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator).accepted);
    assert(fixture.boot_calls == 1U && fixture.boot == &fixture.target);
    ++cases;
}

static void test_package_and_native_guards(void) {
    defaults();
    fixture.signature_ok = false;
    assert(begin().package_reason == COMPANION_COTA_SIGNATURE_REJECTED);
    assert(fixture.begin_calls == 0U && active_hashes == 0U);
    ++cases;
    defaults();
    fixture.coordinator.record.transaction_id = 0U;
    assert(begin().reason == COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    assert(active_hashes == 0U && fixture.begin_calls == 0U);
    ++cases;
    for (unsigned fault = 0U; fault < 3U; ++fault) {
        defaults();
        assert(begin().accepted);
        fixture.package[fault == 0U   ? U5_OFFSET
                        : fault == 1U ? S3_OFFSET + S3_BYTES - 1U
                                      : 5000U] ^= 1U;
        companion_s3_ota_target_result_t result = {0};
        for (unsigned i = 0U; fixture.backend.state == COMPANION_S3_OTA_TARGET_VERIFYING && i < 8U;
             ++i) {
            result = step();
        }
        assert(!result.accepted && result.package_reason == COMPANION_COTA_IMAGE_REJECTED);
        assert(fixture.begin_calls == 0U && active_hashes == 0U);
        ++cases;
    }
    for (unsigned fault = 0U; fault < 6U; ++fault) {
        defaults();
        reach(COMPANION_S3_OTA_TARGET_BEGINNING);
        switch (fault) {
        case 0U:
            fixture.package[S3_OFFSET] = 0U;
            break;
        case 1U:
            fixture.running_desc.secure_version = 3U;
            break;
        case 2U:
            fixture.running_desc.version[0] = 'x';
            break;
        case 3U:
            fixture.description_failure = true;
            break;
        case 4U:
            fixture.package[S3_OFFSET + 32U + 16U] = 'x';
            break;
        default:
            fixture.package[S3_OFFSET + 32U + 4U] = 4U;
            break;
        }
        expect_fault(COMPANION_S3_OTA_TARGET_IMAGE_REJECTED);
        assert(fixture.begin_calls == 0U);
    }
    for (unsigned fault = 0U; fault < 4U; ++fault) {
        defaults();
        reach(COMPANION_S3_OTA_TARGET_BEGINNING);
        switch (fault) {
        case 0U:
            fixture.target.address = fixture.running.address;
            break;
        case 1U:
            --fixture.target.size;
            break;
        case 2U:
            fixture.target.type = ESP_PARTITION_TYPE_DATA;
            break;
        default:
            fixture.boot = &fixture.target;
            break;
        }
        expect_fault(COMPANION_S3_OTA_TARGET_PARTITION_REJECTED);
        assert(fixture.begin_calls == 0U);
    }
}

static bool hash_bytes(const uint8_t *data, size_t bytes, uint8_t digest[32]) {
    return mbedtls_sha256(data, bytes, digest, 0) == 0;
}

static companion_cota_successor_anchor_t successor_fixture(uint8_t digest[32]) {
    defaults();
    const companion_cota_successor_anchor_t anchor = {
        .predecessor_transaction = 6U,
        .transaction = 7U,
        .trust_epoch = 1U,
        .pair_generation = 2U,
        .rollback_floor = {2U, 2U},
        .u5_uid = {1U},
        .s3_mac = {2U},
        .pair_key_id = {3U},
        .trust_sha256 = {4U},
        .predecessor_package_sha256 = {5U},
        .predecessor_decision_sha256 = {6U},
        .source_sha256 = {{7U}, {8U}},
    };
    char release[COMPANION_COTA_SUCCESSOR_ID_BYTES];
    uint8_t u5[32], s3[32];
    assert(hash_bytes(fixture.package + U5_OFFSET, U5_BYTES, u5));
    assert(hash_bytes(fixture.package + S3_OFFSET, S3_BYTES, s3));
    assert(companion_cota_successor_id(&anchor, u5, s3, hash_bytes, release));
    memset(fixture.package, 0, U5_OFFSET);
    encode_package(COMPANION_COTA_SUCCESSOR_MANIFEST_VERSION, release);
    assert(hash_bytes(fixture.package, sizeof(fixture.package), digest));
    return anchor;
}

static companion_s3_ota_target_result_t begin_successor(
    const companion_cota_successor_anchor_t *anchor, const uint8_t digest[32]) {
    return companion_s3_ota_target_stage_begin_successor(
        &fixture.backend, &fixture.coordinator, read_package, &fixture, PACKAGE_BYTES, digest,
        &fixture.policy, anchor, &fixture.workspace);
}

static void test_successor_staging(void) {
    uint8_t digest[32], empty[32] = {0};
    companion_cota_successor_anchor_t anchor = successor_fixture(digest);
    assert(begin().package_reason == COMPANION_COTA_BAD_CBOR);
    assert(begin_successor(NULL, digest).reason == COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    assert(begin_successor(&anchor, empty).reason == COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    fixture.coordinator.record.stage = COMPANION_JOINT_OTA_VERIFIED;
    assert(begin_successor(&anchor, digest).reason == COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    fixture.coordinator.record.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    ++fixture.coordinator.record.transaction_id;
    assert(begin_successor(&anchor, digest).reason == COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    --fixture.coordinator.record.transaction_id;
    anchor.predecessor_decision_sha256[0] ^= 1U;
    assert(begin_successor(&anchor, digest).package_reason == COMPANION_COTA_POLICY_REJECTED);
    anchor.predecessor_decision_sha256[0] ^= 1U;
    fixture.coordinator.record.manifest_sha256[0] ^= 1U;
    assert(begin_successor(&anchor, digest).reason == COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    fixture.coordinator.record.manifest_sha256[0] ^= 1U;
    fixture.signature_ok = false;
    assert(begin_successor(&anchor, digest).package_reason == COMPANION_COTA_SIGNATURE_REJECTED);
    assert(fixture.begin_calls == 0U && active_hashes == 0U);
    ++cases;

    anchor = successor_fixture(digest);
    digest[0] ^= 1U;
    assert(begin_successor(&anchor, digest).accepted);
    companion_s3_ota_target_result_t result = {0};
    for (unsigned i = 0; fixture.backend.state == COMPANION_S3_OTA_TARGET_VERIFYING && i < 8U;
         ++i) {
        result = step();
    }
    assert(!result.accepted && result.package_reason == COMPANION_COTA_PACKAGE_HASH_REJECTED &&
           fixture.begin_calls == 0U && active_hashes == 0U);
    ++cases;

    anchor = successor_fixture(digest);
    assert(begin_successor(&anchor, digest).accepted);
    while (fixture.backend.state != COMPANION_S3_OTA_TARGET_WRITING) {
        assert(step().accepted);
    }
    assert(step().accepted && fixture.written == COMPANION_COTA_VERIFY_STEP_BYTES);
    fixture.allow = false;
    expect_fault(COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED);
    assert(fixture.write_calls == 1U && fixture.boot == &fixture.running);

    /* Model a reboot with the same protected WAIT_POWER identity and a
     * partially staged inactive partition. Nothing restores the old grant. */
    fixture.backend = (companion_s3_ota_target_backend_t){0};
    fixture.written = 0U;
    assert(companion_s3_ota_target_backend_init(&fixture.backend, &fixture.facts, gate, read_facts,
                                               &fixture));
    assert(!begin_successor(&anchor, digest).accepted && fixture.begin_calls == 1U);
    fixture.begin_calls = fixture.write_calls = 0U;
    fixture.allow = true;
    assert(begin_successor(&anchor, digest).accepted);
    finish_after_peer_refresh();
    assert(fixture.boot == &fixture.running && fixture.coordinator.record.stage ==
                                                   COMPANION_JOINT_OTA_WAIT_POWER);
    assert(!companion_s3_ota_target_activate(&fixture.backend, &fixture.coordinator).accepted);
}

static void test_sdk_and_hash_faults(void) {
    defaults();
    reach(COMPANION_S3_OTA_TARGET_VERIFYING);
    fixture.fail_source_offset = 0U;
    expect_fault(COMPANION_S3_OTA_TARGET_PACKAGE_REJECTED);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_BEGINNING);
    fixture.begin_failure = true;
    expect_fault(COMPANION_S3_OTA_TARGET_BEGIN_FAILED);
    assert(fixture.abort_calls == 0U);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.fail_source_offset = S3_OFFSET;
    expect_fault(COMPANION_S3_OTA_TARGET_SOURCE_READ_FAILED);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.write_failure = true;
    expect_fault(COMPANION_S3_OTA_TARGET_WRITE_FAILED);
    assert(fixture.abort_calls == 1U);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_FINISHING);
    fixture.end_failure = true;
    expect_fault(COMPANION_S3_OTA_TARGET_FINISH_FAILED);
    assert(fixture.abort_calls == 0U && fixture.end_calls == 1U);
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.abort_failure = true;
    assert(companion_s3_ota_target_abort(&fixture.backend).reason ==
           COMPANION_S3_OTA_TARGET_ABORT_FAILED);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_FAULT && fixture.backend.active &&
           fixture.live_handle && !step().accepted && active_hashes == 0U);
    fixture.abort_failure = false;
    assert(companion_s3_ota_target_abort(&fixture.backend).accepted && !fixture.live_handle);
    assert(fixture.backend.state == COMPANION_S3_OTA_TARGET_FAULT);
    ++cases;
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.abort_failure = fixture.write_failure = true;
    assert(step().reason == COMPANION_S3_OTA_TARGET_WRITE_FAILED);
    assert(fixture.backend.active && fixture.live_handle && active_hashes == 0U);
    fixture.abort_failure = false;
    assert(companion_s3_ota_target_abort(&fixture.backend).accepted && !fixture.live_handle);
    ++cases;
    for (unsigned fault = 0U; fault < 6U; ++fault) {
        defaults();
        reach(fault == 0U ? COMPANION_S3_OTA_TARGET_FINISHING
                          : COMPANION_S3_OTA_TARGET_READING_BACK);
        switch (fault) {
        case 0U:
            fixture.hash_start_failure = true;
            break;
        case 1U:
            fixture.hash_update_failure = true;
            break;
        case 2U:
            fixture.fail_partition_offset = 0U;
            break;
        default:
            while (fixture.backend.offset + COMPANION_COTA_VERIFY_STEP_BYTES < S3_BYTES) {
                assert(step().accepted);
            }
            if (fault == 3U)
                fixture.hash_finish_failure = true;
            if (fault == 4U)
                fixture.description_failure = true;
            if (fault == 5U)
                fixture.flash[S3_BYTES - 1U] ^= 1U;
            break;
        }
        expect_fault(COMPANION_S3_OTA_TARGET_READBACK_FAILED);
    }
    defaults();
    reach(COMPANION_S3_OTA_TARGET_WRITING);
    fixture.package[S3_OFFSET + S3_BYTES - 1U] ^= 1U;
    while (fixture.backend.state != COMPANION_S3_OTA_TARGET_READING_BACK) {
        assert(step().accepted);
    }
    while (fixture.backend.offset + COMPANION_COTA_VERIFY_STEP_BYTES < S3_BYTES) {
        assert(step().accepted);
    }
    expect_fault(COMPANION_S3_OTA_TARGET_READBACK_FAILED);
    assert(fixture.boot_calls == 0U);
}

int main(void) {
    uint8_t digest[32];
    const uint8_t abc_sha256[32] = {0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
                                    0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
                                    0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
                                    0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
    assert(mbedtls_sha256((const uint8_t *)"abc", 3U, digest, 0) == 0 &&
           memcmp(digest, abc_sha256, sizeof(digest)) == 0 && active_hashes == 0U);
    test_lifecycle_and_cancellation();
    test_per_slice_guards();
    test_peer_refresh_preserves_staging();
    test_unsafe_peer_waits_only_before_sdk_begin();
    test_scheduler_wait_during_write_preserves_exact_offset();
    test_recurring_scheduler_loss_through_activation();
    test_package_and_native_guards();
    test_successor_staging();
    test_sdk_and_hash_faults();
    assert(active_hashes == 0U && !fixture.live_handle);
    printf("PASS: %u cooperative staging/guard/fault cases; actual backend and CBOR verifier; "
           "real Windows SHA-256; SDK/native validation/ES256 mocked\n",
           cases);
    printf(
        "BOUND: verifier/write/readback slices <= %u bytes; one SDK write per step; "
        "no erase before full verification, READY before full readback, or early boot selection\n",
        COMPANION_COTA_VERIFY_STEP_BYTES);
    return 0;
}
