#include "u5_cota_admission_target.h"
#include "u5_cota_snapshot.h"

#include "u5_cota_trust_policy_target.h"
#include "u5_ota_image_confirmation_target.h"
#include "u5_ota_partitions.h"
#include "u5_ota_rollback_counter_target.h"
#include "stm32u5xx_hal.h"

#include <stdio.h>
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (0)

static const uint8_t key_a[COMPANION_U5_COTA_PUBLIC_KEY_BYTES] = {
    0x04U, 0x7cU, 0xf2U, 0x7bU, 0x18U, 0x8dU, 0x03U, 0x4fU, 0x7eU, 0x8aU, 0x52U, 0x38U, 0x03U,
    0x04U, 0xb5U, 0x1aU, 0xc3U, 0xc0U, 0x89U, 0x69U, 0xe2U, 0x77U, 0xf2U, 0x1bU, 0x35U, 0xa6U,
    0x0bU, 0x48U, 0xfcU, 0x47U, 0x66U, 0x99U, 0x78U, 0x07U, 0x77U, 0x55U, 0x10U, 0xdbU, 0x8eU,
    0xd0U, 0x40U, 0x29U, 0x3dU, 0x9aU, 0xc6U, 0x9fU, 0x74U, 0x30U, 0xdbU, 0xbaU, 0x7dU, 0xadU,
    0xe6U, 0x3cU, 0xe9U, 0x82U, 0x29U, 0x9eU, 0x04U, 0xb7U, 0x9dU, 0x22U, 0x78U, 0x73U, 0xd1U};

typedef struct {
    uint8_t records[COMPANION_U5_COTA_TRUST_SLOT_COUNT][COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    bool read_fail;
    bool erase_fail;
    bool program_fail;
} trust_mock_t;

typedef struct {
    uint8_t records[2][COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES];
    bool read_fail;
    bool erase_fail;
    bool program_fail;
} rollback_mock_t;

typedef struct {
    uint8_t records[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT]
                   [COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    bool read_fail;
    bool erase_fail;
    bool program_fail;
    bool corrupt_program;
    size_t program_limit;
    bool interrupt_program;
    unsigned program_count;
} admission_mock_t;

typedef struct {
    companion_u5_cota_workspace_t workspace;
    companion_u5_cota_policy_t policy;
    companion_u5_cota_manifest_t manifest;
    companion_u5_cota_image_facts_t local;
    companion_u5_cota_image_facts_t peer;
    trust_mock_t trust;
    rollback_mock_t rollback;
    admission_mock_t admission;
    companion_u5_cota_trust_storage_t trust_storage;
    companion_u5_ota_rollback_storage_t rollback_storage;
    companion_u5_cota_admission_storage_t admission_storage;
    bool local_fail;
    bool peer_fail;
    bool baseline_fail;
    uint32_t pretrial_baseline_mask;
} fixture_t;

static fixture_t fixture;
static uint32_t fixture_epoch = 7U;
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
static int *recovery_swap;
static companion_u5_ota_image_state_t *recovery_image_state;
static unsigned recovery_confirmations;
#endif

static bool durable_image_state(void *context, companion_u5_ota_image_state_t *state) {
    if (context == NULL || state == NULL) {
        return false;
    }
    *state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    return true;
}

static int durable_swap_type(void *context) { return context == NULL ? -1 : *(const int *)context; }

static bool test_durable_state_response(void) {
    companion_u5_cota_admission_target_t admission = {0};
    companion_u5_cota_snapshot_target_t snapshot = {0};
    companion_u5_cota_install_owner_t owner = {0};
    uint8_t response[COMPANION_COTA_DURABLE_STATE_BYTES];
    size_t length = 0U;
    int swap_type = 3;
    snapshot.initialized = true;
    snapshot.admission = &admission;
    snapshot.candidate_owner = &owner;
    snapshot.read_image_state = durable_image_state;
    snapshot.image_state_context = &swap_type;
    snapshot.read_swap_type = durable_swap_type;
    snapshot.swap_type_context = &swap_type;
    snapshot.diagnostic = COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_OWNER;
    admission.journal_result = COMPANION_U5_COTA_ADMISSION_LOAD_VALID;
    admission.journal.body[4U] = 0x78U;
    admission.journal.body[5U] = 0x56U;
    admission.journal.body[6U] = 0x34U;
    admission.journal.body[7U] = 0x12U;
    snapshot.candidate_recovery.result = COMPANION_U5_COTA_INSTALL_LOAD_VALID;
    snapshot.candidate_recovery.selected.transaction = 0x89abcdefU;
    CHECK(!companion_u5_cota_snapshot_target_bind_swap_type(&snapshot, durable_swap_type,
                                                            &swap_type));
    CHECK(companion_u5_cota_snapshot_target_read_durable_state(&snapshot, response,
                                                               sizeof(response), &length));
    CHECK(length == sizeof(response) && memcmp(response, "U5DS", 4U) == 0 && response[4U] == 1U);
    CHECK(response[5U] == COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_OWNER && response[8U] == 3U &&
          response[12U] == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED);
    CHECK(response[13U] == COMPANION_U5_COTA_ADMISSION_LOAD_VALID && response[14U] == 1U &&
          response[16U] == 0x78U && response[17U] == 0x56U && response[18U] == 0x34U &&
          response[19U] == 0x12U);
    CHECK(response[20U] == COMPANION_U5_COTA_INSTALL_LOAD_VALID && response[21U] == 1U &&
          response[22U] == 0xefU && response[23U] == 0xcdU && response[24U] == 0xabU &&
          response[25U] == 0x89U);
    snapshot.diagnostic = COMPANION_U5_COTA_SNAPSHOT_DIAG_SNAPSHOT_VALIDATION;
    CHECK(companion_u5_cota_snapshot_target_read_durable_state(&snapshot, response,
                                                               sizeof(response), &length));
    CHECK(response[5U] == 19U);
    for (uint8_t detail = COMPANION_U5_COTA_SNAPSHOT_DIAG_REQUEST_CONTEXT_INVALID;
         detail <= COMPANION_U5_COTA_SNAPSHOT_DIAG_JOINT_DECISION_BINDING; ++detail) {
        snapshot.diagnostic = detail;
        CHECK(companion_u5_cota_snapshot_target_read_durable_state(&snapshot, response,
                                                                   sizeof(response), &length));
        CHECK(response[5U] == 0U && snapshot.diagnostic == detail);
    }
    length = 0U;
    CHECK(!companion_u5_cota_snapshot_target_read_durable_state(&snapshot, response,
                                                                sizeof(response) - 1U, &length));
    CHECK(length == 0U);
    return true;
}

typedef struct {
    bool allowed;
    unsigned calls;
} decision_authority_t;

static bool authorize_decision(void *context, const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                               const companion_u5_cota_admission_state_t *current) {
    decision_authority_t *authority = context;
    if (authority == NULL) {
        return false;
    }
    ++authority->calls;
    return authority->allowed && current != NULL && current->initialized && body != NULL &&
           memcmp(body, current->body, U5_COTA_ADMIT_BODY_BYTES) == 0;
}

static bool trust_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    trust_mock_t *mock = context;
    if (mock == NULL || mock->read_fail || record == NULL || slot >= 2U ||
        size != COMPANION_U5_COTA_TRUST_RECORD_BYTES) {
        return false;
    }
    memcpy(record, mock->records[slot], size);
    return true;
}

static bool trust_erase(void *context, uint8_t slot) {
    trust_mock_t *mock = context;
    if (mock == NULL || mock->erase_fail || slot >= 2U) {
        return false;
    }
    memset(mock->records[slot], UINT8_MAX, sizeof(mock->records[slot]));
    return true;
}

static bool trust_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    trust_mock_t *mock = context;
    if (mock == NULL || mock->program_fail || record == NULL || slot >= 2U ||
        size != COMPANION_U5_COTA_TRUST_RECORD_BYTES) {
        return false;
    }
    memcpy(mock->records[slot], record, size);
    return true;
}

static bool rollback_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    rollback_mock_t *mock = context;
    if (mock == NULL || mock->read_fail || record == NULL || slot >= 2U ||
        size != COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES) {
        return false;
    }
    memcpy(record, mock->records[slot], size);
    return true;
}

static bool rollback_erase(void *context, uint8_t slot) {
    rollback_mock_t *mock = context;
    if (mock == NULL || mock->erase_fail || slot >= 2U) {
        return false;
    }
    memset(mock->records[slot], UINT8_MAX, sizeof(mock->records[slot]));
    return true;
}

static bool rollback_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    rollback_mock_t *mock = context;
    if (mock == NULL || mock->program_fail || record == NULL || slot >= 2U ||
        size != COMPANION_U5_OTA_ROLLBACK_RECORD_BYTES) {
        return false;
    }
    memcpy(mock->records[slot], record, size);
    return true;
}

static bool admission_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    admission_mock_t *mock = context;
    if (mock == NULL || mock->read_fail || record == NULL || slot >= 2U ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    memcpy(record, mock->records[slot], size);
    return true;
}

static bool admission_erase(void *context, uint8_t slot) {
    admission_mock_t *mock = context;
    if (mock == NULL || mock->erase_fail || slot >= 2U) {
        return false;
    }
    memset(mock->records[slot], UINT8_MAX, sizeof(mock->records[slot]));
    return true;
}

static bool admission_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    admission_mock_t *mock = context;
    if (mock == NULL || mock->program_fail || record == NULL || slot >= 2U ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    if (mock->interrupt_program) {
        CHECK(mock->program_limit <= size);
        memcpy(mock->records[slot], record, mock->program_limit);
        return false;
    }
    memcpy(mock->records[slot], record, size);
    if (mock->corrupt_program) {
        mock->records[slot][COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET] ^= 1U;
    }
    ++mock->program_count;
    return true;
}

static bool read_local(void *context, companion_u5_cota_image_facts_t *facts) {
    fixture_t *state = context;
    if (state == NULL || facts == NULL || state->local_fail) {
        return false;
    }
    *facts = state->local;
    return true;
}

static bool read_peer(void *context, const companion_u5_cota_manifest_t *manifest,
                      companion_u5_cota_image_facts_t *facts) {
    fixture_t *state = context;
    (void)manifest;
    if (state == NULL || facts == NULL || state->peer_fail) {
        return false;
    }
    *facts = state->peer;
    return true;
}

static bool read_pretrial_baseline(const void *context, uint32_t *mask) {
    const fixture_t *state = context;
    if (state == NULL || state->baseline_fail || mask == NULL ||
        state->pretrial_baseline_mask == 0U) {
        return false;
    }
    *mask = state->pretrial_baseline_mask;
    return true;
}

static bool fill_key_id(companion_u5_cota_key_t *key) {
    struct tc_sha256_state_struct sha;
    return key != NULL && tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, key->public_key, sizeof(key->public_key)) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(key->id, &sha) == TC_CRYPTO_SUCCESS;
}

static void fill_bytes(uint8_t *bytes, size_t length, uint8_t seed) {
    for (size_t index = 0U; index < length; ++index) {
        bytes[index] = (uint8_t)(seed + (uint8_t)index);
    }
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static companion_u5_cota_snapshot_t trial_peer_snapshot(const uint8_t *body) {
    companion_u5_cota_snapshot_t peer = {
        .flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                 COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                 COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING,
        .security_counter = read_le32(body + 260U),
        .rollback_floor = read_le32(body + 252U),
        .trust_epoch = read_le32(body + 76U),
        .active_transaction = read_le32(body + 4U),
        .candidate_running = true,
        .trial_attempts = 1U,
        .observed_timestamp_ms = 100U,
        .hardware = "ESP32-S3-N16R8",
        .version = "s3-4.5.7",
    };
    memcpy(peer.image_sha256, body + 208U, 32U);
    memcpy(peer.trust_sha256, body + 80U, 32U);
    memcpy(peer.active_package_sha256, body + 12U, 32U);
    return peer;
}

static void set_fact(companion_u5_cota_image_facts_t *facts, const char *hardware,
                     const char *version, uint8_t hash_seed) {
    memset(facts, 0, sizeof(*facts));
    memcpy(facts->hardware, hardware, strlen(hardware) + 1U);
    memcpy(facts->version, version, strlen(version) + 1U);
    fill_bytes(facts->image_hash, sizeof(facts->image_hash), hash_seed);
    facts->security_counter = 5U;
    facts->rollback_floor = 5U;
    facts->confirmed = true;
    facts->valid = true;
}

static bool prepare_fixture(void) {
    companion_u5_cota_trust_snapshot_t snapshot;

    memset(&fixture, 0, sizeof(fixture));
    fixture.pretrial_baseline_mask = 0x1fU;
    memset(fixture.trust.records, UINT8_MAX, sizeof(fixture.trust.records));
    memset(fixture.rollback.records, UINT8_MAX, sizeof(fixture.rollback.records));
    memset(fixture.admission.records, UINT8_MAX, sizeof(fixture.admission.records));

    memset(&snapshot, 0, sizeof(snapshot));
    memcpy(snapshot.environment, "development", sizeof("development"));
    snapshot.epoch = fixture_epoch;
    snapshot.keys[0].enabled = true;
    memcpy(snapshot.keys[0].public_key, key_a, sizeof(key_a));
    if (!fill_key_id(&snapshot.keys[0])) {
        return false;
    }
    snapshot.keys[0].id_bytes = sizeof(snapshot.keys[0].id);
    if (!companion_u5_cota_trust_record_encode(&snapshot, 3U, fixture.trust.records[0],
                                               sizeof(fixture.trust.records[0])) ||
        !companion_u5_ota_rollback_record_encode(5U, 4U, fixture.rollback.records[0],
                                                 sizeof(fixture.rollback.records[0]))) {
        return false;
    }

    memcpy(fixture.policy.environment, "development", sizeof("development"));
    memcpy(fixture.policy.channel, "development", sizeof("development"));
    memcpy(fixture.policy.hardware[0], "STM32U575", sizeof("STM32U575"));
    memcpy(fixture.policy.hardware[1], "ESP32-S3", sizeof("ESP32-S3"));
    memcpy(fixture.policy.current_version[0], "u5-1.2.3", sizeof("u5-1.2.3"));
    memcpy(fixture.policy.current_version[1], "s3-4.5.6", sizeof("s3-4.5.6"));
    fixture.policy.rollback_floor[0] = 5U;
    fixture.policy.rollback_floor[1] = 5U;
    fixture.policy.keys[0] = snapshot.keys[0];

    set_fact(&fixture.local, "STM32U575", "u5-1.2.3", 0x20U);
    set_fact(&fixture.peer, "ESP32-S3", "s3-4.5.6", 0x60U);

    memset(&fixture.manifest, 0, sizeof(fixture.manifest));
    memcpy(fixture.manifest.release_id, "release-7", sizeof("release-7"));
    memcpy(fixture.manifest.environment, "development", sizeof("development"));
    memcpy(fixture.manifest.channel, "development", sizeof("development"));
    memcpy(fixture.manifest.images[0].hardware, "STM32U575", sizeof("STM32U575"));
    memcpy(fixture.manifest.images[0].from_version, "u5-1.2.3", sizeof("u5-1.2.3"));
    memcpy(fixture.manifest.images[0].to_version, "u5-1.2.4", sizeof("u5-1.2.4"));
    fixture.manifest.images[0].security_counter = 6U;
    fixture.manifest.images[0].bytes = 512U;
    fill_bytes(fixture.manifest.images[0].sha256, sizeof(fixture.manifest.images[0].sha256), 0x90U);
    memcpy(fixture.manifest.images[1].hardware, "ESP32-S3", sizeof("ESP32-S3"));
    memcpy(fixture.manifest.images[1].from_version, "s3-4.5.6", sizeof("s3-4.5.6"));
    memcpy(fixture.manifest.images[1].to_version, "s3-4.5.7", sizeof("s3-4.5.7"));
    fixture.manifest.images[1].security_counter = 7U;
    fill_bytes(fixture.manifest.images[1].sha256, sizeof(fixture.manifest.images[1].sha256), 0xb0U);
    fill_bytes(fixture.manifest.manifest_sha256, sizeof(fixture.manifest.manifest_sha256), 0xd0U);

    fixture.trust_storage = (companion_u5_cota_trust_storage_t){
        .context = &fixture.trust,
        .read = trust_read,
        .erase = trust_erase,
        .program = trust_program,
    };
    fixture.rollback_storage = (companion_u5_ota_rollback_storage_t){
        .context = &fixture.rollback,
        .read = rollback_read,
        .erase = rollback_erase,
        .program = rollback_program,
    };
    fixture.admission_storage = (companion_u5_cota_admission_storage_t){
        .context = &fixture.admission,
        .read = admission_read,
        .erase = admission_erase,
        .program = admission_program,
    };
    return true;
}

static void put_le16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void put_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool test_mcuboot_header_layout(void) {
    uint8_t header[32] = {0};
    uint8_t protected_tlv[4] = {0};
    uint8_t regular_tlv[4] = {0};
    companion_u5_cota_mcuboot_header_view_t view;
    uint32_t signed_image_bytes;

    put_le32(header, UINT32_C(0x96f3b83d));
    put_le32(header + 4U, UINT32_C(0x08020000));
    put_le16(header + 8U, 32U);
    put_le16(header + 10U, 16U);
    put_le32(header + 12U, UINT32_C(0x00012345));
    put_le32(header + 16U, UINT32_C(0x00000001));
    header[20U] = 7U;
    header[21U] = 8U;
    put_le16(header + 22U, 0x1234U);
    put_le32(header + 24U, UINT32_C(0x89abcdef));

    CHECK(companion_u5_cota_admission_target_parse_mcuboot_header(header, &view));
    CHECK(view.header_size == 32U && view.protected_tlv_size == 16U);
    CHECK(view.image_size == UINT32_C(0x00012345));
    CHECK(view.version_major == 7U && view.version_minor == 8U);
    CHECK(view.version_revision == 0x1234U && view.version_build == UINT32_C(0x89abcdef));
    put_le16(protected_tlv, UINT16_C(0x6908));
    put_le16(protected_tlv + 2U, 16U);
    put_le16(regular_tlv, UINT16_C(0x6907));
    put_le16(regular_tlv + 2U, 72U);
    CHECK(companion_u5_cota_admission_target_signed_image_bytes(&view, protected_tlv, regular_tlv,
                                                                0x20000U, &signed_image_bytes));
    CHECK(signed_image_bytes == 32U + UINT32_C(0x00012345) + 16U + 72U);
    regular_tlv[0] ^= 1U;
    CHECK(!companion_u5_cota_admission_target_signed_image_bytes(&view, protected_tlv, regular_tlv,
                                                                 0x20000U, &signed_image_bytes));
    regular_tlv[0] ^= 1U;
    put_le16(regular_tlv + 2U, 3U);
    CHECK(!companion_u5_cota_admission_target_signed_image_bytes(&view, protected_tlv, regular_tlv,
                                                                 0x20000U, &signed_image_bytes));
    put_le16(regular_tlv + 2U, 72U);
    put_le16(protected_tlv + 2U, 12U);
    CHECK(!companion_u5_cota_admission_target_signed_image_bytes(&view, protected_tlv, regular_tlv,
                                                                 0x20000U, &signed_image_bytes));
    header[0] ^= 1U;
    CHECK(!companion_u5_cota_admission_target_parse_mcuboot_header(header, &view));
    return true;
}

typedef struct {
    uint8_t bytes[2048];
    size_t length;
    size_t largest_read;
    size_t bytes_this_step;
    uint32_t fail_offset;
    bool fail_read;
} primary_mock_t;

static primary_mock_t primary_mock;

static bool primary_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    primary_mock_t *mock = context;
    if (mock == NULL || bytes == NULL || length == 0U || offset > mock->length ||
        length > mock->length - offset || (mock->fail_read && offset == mock->fail_offset)) {
        return false;
    }
    if (length > mock->largest_read) {
        mock->largest_read = length;
    }
    mock->bytes_this_step += length;
    memcpy(bytes, mock->bytes + offset, length);
    return true;
}

static void prepare_primary_mock(void) {
    const uint32_t payload_bytes = 1200U;
    const uint32_t protected_offset = 32U + payload_bytes;
    const uint32_t regular_offset = protected_offset + 12U;
    memset(&primary_mock, 0, sizeof(primary_mock));
    primary_mock.length = regular_offset + 4U;
    put_le32(primary_mock.bytes, UINT32_C(0x96f3b83d));
    put_le16(primary_mock.bytes + 8U, 32U);
    put_le16(primary_mock.bytes + 10U, 12U);
    put_le32(primary_mock.bytes + 12U, payload_bytes);
    primary_mock.bytes[20U] = 1U;
    primary_mock.bytes[21U] = 2U;
    put_le16(primary_mock.bytes + 22U, 3U);
    for (uint32_t index = 32U; index < protected_offset; ++index) {
        primary_mock.bytes[index] = (uint8_t)(index * 17U);
    }
    put_le16(primary_mock.bytes + protected_offset, UINT16_C(0x6908));
    put_le16(primary_mock.bytes + protected_offset + 2U, 12U);
    put_le16(primary_mock.bytes + protected_offset + 4U, UINT16_C(0x0050));
    put_le16(primary_mock.bytes + protected_offset + 6U, 4U);
    put_le32(primary_mock.bytes + protected_offset + 8U, 7U);
    put_le16(primary_mock.bytes + regular_offset, UINT16_C(0x6907));
    put_le16(primary_mock.bytes + regular_offset + 2U, 4U);
}

static bool read_image_state(void *context, companion_u5_ota_image_state_t *state) {
    if (context == NULL || state == NULL) {
        return false;
    }
    *state = *(companion_u5_ota_image_state_t *)context;
    return true;
}

typedef struct {
    uint8_t journal[COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES];
    uint8_t secondary[2048];
    bool power;
    bool safe;
    bool fail_program;
    uint32_t read_bytes;
    unsigned programs;
} install_mock_t;

static install_mock_t install_mock;

static bool install_journal_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    install_mock_t *mock = context;
    if (mock == NULL || bytes == NULL || offset > sizeof(mock->journal) ||
        length > sizeof(mock->journal) - offset) {
        return false;
    }
    mock->read_bytes += (uint32_t)length;
    memcpy(bytes, mock->journal + offset, length);
    return true;
}

static bool install_journal_erase(void *context, uint32_t offset) {
    install_mock_t *mock = context;
    if (mock == NULL || offset % COMPANION_U5_OTA_FLASH_PAGE_BYTES != 0U ||
        offset > sizeof(mock->journal) - COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
        return false;
    }
    memset(mock->journal + offset, UINT8_MAX, COMPANION_U5_OTA_FLASH_PAGE_BYTES);
    return true;
}

static bool install_journal_program(void *context, uint32_t offset, const uint8_t *bytes,
                                    size_t length) {
    install_mock_t *mock = context;
    if (mock == NULL || mock->fail_program || bytes == NULL || offset % 16U != 0U ||
        length % 16U != 0U || offset > sizeof(mock->journal) ||
        length > sizeof(mock->journal) - offset) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        if (mock->journal[offset + index] != UINT8_MAX) {
            return false;
        }
        mock->journal[offset + index] &= bytes[index];
    }
    ++mock->programs;
    return true;
}

static bool install_image_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    install_mock_t *mock = context;
    if (mock == NULL || bytes == NULL || offset > sizeof(mock->secondary) ||
        length > sizeof(mock->secondary) - offset) {
        return false;
    }
    memcpy(bytes, mock->secondary + offset, length);
    return true;
}

static bool install_stub_erase(void *context, uint32_t address, uint32_t bytes) {
    (void)context;
    (void)address;
    (void)bytes;
    return false;
}

static bool install_stub_write(void *context, uint32_t address, const uint8_t *bytes,
                               size_t length) {
    (void)context;
    (void)address;
    (void)bytes;
    (void)length;
    return false;
}

static bool install_stub_read(void *context, uint32_t address, uint8_t *bytes, size_t length) {
    (void)context;
    (void)address;
    (void)bytes;
    (void)length;
    return false;
}

static bool install_power(void *context) { return ((install_mock_t *)context)->power; }

static bool install_safety(void *context) { return ((install_mock_t *)context)->safe; }

static bool install_validate(void *context, const companion_u5_cota_image_identity_t *identity) {
    (void)context;
    (void)identity;
    return false;
}

static bool install_arm(void *context, const companion_u5_cota_image_identity_t *identity) {
    (void)context;
    (void)identity;
    return false;
}

static companion_u5_cota_trial_boot_state_t
install_trial_state(void *context, const companion_u5_cota_image_identity_t *identity) {
    (void)context;
    (void)identity;
    return COMPANION_U5_COTA_TRIAL_BOOT_INVALID;
}

static void install_reset(void *context) { (void)context; }

static companion_u5_cota_install_owner_config_t candidate_owner_config(void) {
    return (companion_u5_cota_install_owner_config_t){
        .journal_storage = {.context = &install_mock,
                            .read = install_journal_read,
                            .erase_page = install_journal_erase,
                            .program = install_journal_program,
                            .read_image = install_image_read},
        .staging_backend = {.context = &install_mock,
                            .erase = install_stub_erase,
                            .write = install_stub_write,
                            .read = install_stub_read},
        .stable_power = install_power,
        .safety_ok = install_safety,
        .validate_boot_image = install_validate,
        .arm_trial = install_arm,
        .trial_boot_state = install_trial_state,
        .request_reset = install_reset,
        .context = &install_mock,
    };
}

static bool seed_candidate_journal(const companion_u5_cota_install_storage_t *storage,
                                   uint32_t transaction,
                                   const companion_u5_cota_image_identity_t *identity) {
    companion_u5_cota_install_journal_t journal;
    uint32_t offset = 0U;
    if (!companion_u5_cota_install_journal_begin(storage, transaction, identity, &journal) ||
        !companion_u5_cota_install_journal_append(
            storage, &journal, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U)) {
        return false;
    }
    while (offset < identity->image_bytes) {
        const uint32_t left = identity->image_bytes - offset;
        const uint32_t count = left > COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES
                                   ? COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES
                                   : left;
        if (!companion_u5_cota_install_journal_commit_progress(
                storage, &journal, offset + count,
                companion_u5_cota_install_crc32(install_mock.secondary + offset, count))) {
            return false;
        }
        offset += count;
    }
    return companion_u5_cota_install_journal_append(storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_FINISHED,
                                                    identity->image_bytes, 0U) &&
           companion_u5_cota_install_journal_append(storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING,
                                                    identity->image_bytes, 0U) &&
           companion_u5_cota_install_journal_append(storage, &journal,
                                                    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED,
                                                    identity->image_bytes, 0U);
}

static bool test_bounded_primary_measurement(void) {
    companion_u5_cota_primary_measurement_t measurement;
    companion_u5_cota_mcuboot_header_view_t header;
    struct tc_sha256_state_struct sha;
    uint8_t expected[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t measured[COMPANION_U5_COTA_HASH_BYTES];
    uint32_t bytes = 0U;
    uint32_t counter = 0U;
    unsigned steps = 0U;

    prepare_primary_mock();
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    CHECK(!companion_u5_cota_primary_measurement_result(&measurement, &bytes, measured, &counter,
                                                        &header));
    while (measurement.state != COMPANION_U5_COTA_MEASURE_READY && steps < 10U) {
        primary_mock.bytes_this_step = 0U;
        CHECK(companion_u5_cota_primary_measurement_step(&measurement));
        CHECK(primary_mock.bytes_this_step <= 512U);
        ++steps;
    }
    CHECK(measurement.state == COMPANION_U5_COTA_MEASURE_READY);
    CHECK(steps >= 5U && primary_mock.largest_read == 512U);
    CHECK(companion_u5_cota_primary_measurement_result(&measurement, &bytes, measured, &counter,
                                                       &header));
    CHECK(bytes == primary_mock.length && counter == 7U && header.version_major == 1U);
    CHECK(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_update(&sha, primary_mock.bytes, primary_mock.length) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_final(expected, &sha) == TC_CRYPTO_SUCCESS);
    CHECK(memcmp(measured, expected, sizeof(measured)) == 0);
    CHECK(companion_u5_cota_primary_measurement_step(&measurement));

    prepare_primary_mock();
    primary_mock.bytes[32U + 1200U + 4U] = 0x51U;
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));
    CHECK(measurement.state == COMPANION_U5_COTA_MEASURE_FAILED);

    prepare_primary_mock();
    put_le16(primary_mock.bytes + 32U + 1200U + 6U, 5U);
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));

    prepare_primary_mock();
    const uint32_t second_counter = 32U + 1200U + 12U;
    primary_mock.length += 8U;
    put_le16(primary_mock.bytes + 10U, 20U);
    put_le16(primary_mock.bytes + 32U + 1200U + 2U, 20U);
    put_le16(primary_mock.bytes + second_counter, UINT16_C(0x0050));
    put_le16(primary_mock.bytes + second_counter + 2U, 4U);
    put_le32(primary_mock.bytes + second_counter + 4U, 8U);
    put_le16(primary_mock.bytes + second_counter + 8U, UINT16_C(0x6907));
    put_le16(primary_mock.bytes + second_counter + 10U, 4U);
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));

    prepare_primary_mock();
    primary_mock.fail_read = true;
    primary_mock.fail_offset = 32U + 1200U + 4U;
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));

    prepare_primary_mock();
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    primary_mock.fail_read = true;
    primary_mock.fail_offset = 0U;
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));

    prepare_primary_mock();
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    while (measurement.state != COMPANION_U5_COTA_MEASURE_VERIFY) {
        CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    }
    primary_mock.bytes[0U] ^= 1U;
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));
    CHECK(!companion_u5_cota_primary_measurement_result(&measurement, &bytes, measured, &counter,
                                                        &header));

    prepare_primary_mock();
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    while (measurement.state != COMPANION_U5_COTA_MEASURE_VERIFY) {
        CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    }
    primary_mock.bytes[32U + 1200U + 4U] = 0x51U;
    CHECK(!companion_u5_cota_primary_measurement_step(&measurement));
    return true;
}

static bool init_target(companion_u5_cota_admission_target_t *target, bool with_peer) {
    const companion_u5_cota_admission_target_config_t config = {
        .trust_storage = &fixture.trust_storage,
        .rollback_storage = &fixture.rollback_storage,
        .admission_storage = &fixture.admission_storage,
        .policy = &fixture.policy,
        .workspace = &fixture.workspace,
        .read_local_facts = read_local,
        .local_context = &fixture,
        .read_peer_facts = with_peer ? read_peer : NULL,
        .peer_context = &fixture,
        .read_pretrial_baseline = read_pretrial_baseline,
        .pretrial_baseline_context = &fixture,
        .deadline_ms = 60000U,
        .read_timeout_ms = 1000U,
    };
    memset(target, 0, sizeof(*target));
    return companion_u5_cota_admission_target_init(target, &config);
}

static bool test_first_source_policy_bootstrap(void) {
    for (unsigned release = 0U; release < 2U; ++release) {
        for (unsigned mode = 0U; mode < 38U; ++mode) {
            companion_u5_cota_admission_target_t target = {0};
            companion_u5_cota_snapshot_target_t snapshot_target;
            companion_u5_cota_install_owner_t install_owner = {0};
            int swap_type = 1;
            companion_u5_cota_source_policy_context_t source = {
                .admission = &target,
                .snapshot = &snapshot_target,
            };
            companion_cota_runtime_admit_config_t runtime = {0};
            companion_u5_ota_image_state_t image_state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
            companion_u5_cota_snapshot_t peer = {
                .flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                         COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                         COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
                .security_counter = 5U,
                .rollback_floor = 5U,
                .trust_epoch = fixture_epoch,
                .observed_timestamp_ms = 1U,
                .hardware = "ESP32-S3-N16R8",
                .version = "actual-s3-head",
            };
            companion_u5_cota_snapshot_t local;
            u5_cota_snapshot_provenance_t provenance = {
                .request_sequence = 7U,
                .received_at_ms = 100U,
            };
            companion_u5_cota_trust_state_t trust;
            trust_mock_t original_trust;
            rollback_mock_t original_rollback;
            admission_mock_t original_admission;
            CHECK(prepare_fixture());
            prepare_primary_mock();
            put_le32(primary_mock.bytes + 32U + 1200U + 8U, 5U);
            if (release != 0U) {
                CHECK(companion_u5_cota_trust_load(&fixture.trust_storage, &trust));
                memset(trust.snapshot.environment, 0, sizeof(trust.snapshot.environment));
                memcpy(trust.snapshot.environment, "release", sizeof("release"));
                CHECK(companion_u5_cota_trust_record_encode(&trust.snapshot, 3U,
                                                            fixture.trust.records[0],
                                                            sizeof(fixture.trust.records[0])));
            }
            const companion_u5_cota_admission_target_config_t config = {
                .trust_storage = &fixture.trust_storage,
                .rollback_storage = &fixture.rollback_storage,
                .admission_storage = &fixture.admission_storage,
                .workspace = &fixture.workspace,
                .read_local_facts = read_local,
                .local_context = &fixture,
                .read_peer_facts = read_peer,
                .peer_context = &fixture,
                .read_pretrial_baseline = read_pretrial_baseline,
                .pretrial_baseline_context = &fixture,
                .deadline_ms = 60000U,
                .read_timeout_ms = 1000U,
            };
            CHECK(companion_u5_cota_admission_target_init(&target, &config));
            CHECK(target.status == COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE && !target.bindable);
            CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &target, primary_read,
                                                         &primary_mock, read_image_state,
                                                         &image_state));
            CHECK(!companion_u5_cota_source_policy_ready(&source));
            for (unsigned step = 0U; step < 10U; ++step) {
                primary_mock.bytes_this_step = 0U;
                companion_u5_cota_snapshot_target_step(&snapshot_target);
                CHECK(primary_mock.bytes_this_step <= 512U);
            }
            CHECK(companion_u5_cota_source_policy_ready(&source));
            CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &local));
            CHECK(local.security_counter == 5U && local.trust_epoch == fixture_epoch &&
                  local.active_transaction == 0U && !target.bindable);
            CHECK(companion_u5_cota_trust_snapshot_hash(&target.trust.snapshot, peer.trust_sha256));
            memset(peer.image_sha256, 0x66, sizeof(peer.image_sha256));
            memset(provenance.session, 0x33, sizeof(provenance.session));
            if (mode >= 31U) {
                uint8_t body[U5_COTA_ADMIT_BODY_BYTES] = {0};
                companion_u5_cota_admission_state_t written;
                memcpy(body, "CJD1", 4U);
                put_le32(body + 4U, 2U);
                put_le32(body + 8U, 9000U);
                memset(body + 12U, 0x79, 32U);
                memset(body + 44U, 0x45, 32U);
                put_le32(body + 76U, fixture_epoch);
                memcpy(body + 80U, peer.trust_sha256, 32U);
                memcpy(body + 112U, local.image_sha256, 32U);
                memcpy(body + 144U, peer.image_sha256, 32U);
                memset(body + 176U, 0x37, 32U);
                memset(body + 208U, 0x23, 32U);
                put_le32(body + 240U, 5U);
                put_le32(body + 244U, 5U);
                put_le32(body + 248U, 5U);
                put_le32(body + 252U, 5U);
                put_le32(body + 256U, 6U);
                put_le32(body + 260U, 7U);
                if (mode == 33U)
                    body[112U] ^= 1U;
                if (mode == 36U)
                    body[80U] ^= 1U;
                CHECK(companion_u5_cota_admission_write_with_baseline(&fixture.admission_storage,
                                                                      body, 1U, &written));
                memset(&target, 0, sizeof(target));
                CHECK(companion_u5_cota_admission_target_init(&target, &config));
                CHECK(target.journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
                if (mode != 37U) {
                    snapshot_target.candidate_owner = &install_owner;
                    snapshot_target.candidate_recovery.result =
                        mode == 35U ? COMPANION_U5_COTA_INSTALL_LOAD_VALID
                                    : COMPANION_U5_COTA_INSTALL_LOAD_EMPTY;
                }
                swap_type = mode == 34U ? 2 : 1;
                CHECK(companion_u5_cota_snapshot_target_bind_swap_type(
                    &snapshot_target, durable_swap_type, &swap_type));
                if (mode == 32U)
                    peer.image_sha256[0] ^= 1U;
                CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &local));
                if (mode == 31U) {
                    companion_u5_cota_snapshot_t pending;
                    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 2U, 100U,
                                                                  &pending));
                }
            }
            switch (mode) {
            case 0U:
            case 31U:
            case 32U:
            case 33U:
            case 34U:
            case 35U:
            case 36U:
            case 37U:
                break;
            case 1U:
                ++peer.trust_epoch;
                break;
            case 2U:
                peer.trust_sha256[0] ^= 1U;
                break;
            case 3U:
                peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE;
                peer.active_transaction = 7U;
                memset(peer.active_package_sha256, 1, sizeof(peer.active_package_sha256));
                break;
            case 4U:
                memcpy(peer.hardware, "other-board", sizeof("other-board"));
                break;
            case 5U:
                ++peer.security_counter;
                break;
            case 6U:
                provenance.received_at_ms = 6102U;
                break;
            case 7U:
                provenance.received_at_ms = 101U;
                break;
            case 8U:
                memset(provenance.session, 0, sizeof(provenance.session));
                break;
            case 9U:
                provenance.request_sequence = 0U;
                break;
            case 10U:
                image_state = COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE;
                break;
            case 11U:
                fixture.admission.read_fail = true;
                break;
            case 12U:
                fixture.trust.read_fail = true;
                break;
            case 13U:
                fixture.rollback.read_fail = true;
                break;
            case 14U:
                CHECK(companion_u5_cota_trust_record_encode(&target.trust.snapshot, 4U,
                                                            fixture.trust.records[0],
                                                            sizeof(fixture.trust.records[0])));
                break;
            case 15U:
                CHECK(companion_u5_ota_rollback_record_encode(5U, 5U, fixture.rollback.records[0],
                                                              sizeof(fixture.rollback.records[0])));
                break;
            case 16U:
                snapshot_target.measurement.security_counter = 6U;
                break;
            case 17U:
                snapshot_target.measurement.state = COMPANION_U5_COTA_MEASURE_FAILED;
                break;
            case 18U:
                snapshot_target.candidate_fault = true;
                break;
            case 19U:
                memset(fixture.admission.records, 0, sizeof(fixture.admission.records));
                break;
            case 20U:
                target.read_peer_facts = NULL;
                break;
            case 21U:
                memset(peer.version, 'X', sizeof(peer.version));
                break;
            case 22U:
                peer.candidate_running = true;
                peer.trial_attempts = 1U;
                peer.active_transaction = 7U;
                peer.flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
                              COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
                peer.flags &= ~COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
                memset(peer.active_package_sha256, 1, sizeof(peer.active_package_sha256));
                break;
            case 23U:
                trust = target.trust;
                memset(trust.snapshot.environment, 0, sizeof(trust.snapshot.environment));
                memcpy(trust.snapshot.environment, release != 0U ? "development" : "release",
                       release != 0U ? sizeof("development") : sizeof("release"));
                CHECK(companion_u5_cota_trust_record_encode(&trust.snapshot, trust.generation,
                                                            fixture.trust.records[0],
                                                            sizeof(fixture.trust.records[0])));
                CHECK(companion_u5_cota_trust_snapshot_hash(&trust.snapshot, peer.trust_sha256));
                CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &local));
                break;
            case 24U:
                trust = target.trust;
                trust.snapshot.keys[1] = trust.snapshot.keys[0];
                trust.snapshot.keys[0] = (companion_u5_cota_key_t){0};
                CHECK(companion_u5_cota_trust_record_encode(&trust.snapshot, trust.generation,
                                                            fixture.trust.records[0],
                                                            sizeof(fixture.trust.records[0])));
                CHECK(companion_u5_cota_trust_snapshot_hash(&trust.snapshot, peer.trust_sha256));
                CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &local));
                break;
            case 26U:
            case 27U:
            case 28U:
            case 29U:
            case 30U:
                trust = target.trust;
                trust.snapshot.epoch += mode == 27U ? 2U : 1U;
                if (mode == 29U) {
                    trust.snapshot.keys[1] = trust.snapshot.keys[0];
                    trust.snapshot.keys[0] = (companion_u5_cota_key_t){0};
                }
                if (mode == 30U) {
                    memset(trust.snapshot.environment, 0, sizeof(trust.snapshot.environment));
                    memcpy(trust.snapshot.environment, release != 0U ? "development" : "release",
                           release != 0U ? sizeof("development") : sizeof("release"));
                }
                CHECK(companion_u5_cota_trust_record_encode(
                    &trust.snapshot, trust.generation + (mode == 28U ? 2U : 1U),
                    fixture.trust.records[0], sizeof(fixture.trust.records[0])));
                peer.trust_epoch = trust.snapshot.epoch;
                CHECK(companion_u5_cota_trust_snapshot_hash(&trust.snapshot, peer.trust_sha256));
                CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &local) ==
                      (mode == 26U));
                if (mode == 26U) {
                    CHECK(local.trust_epoch == fixture_epoch + 1U);
                    CHECK(memcmp(local.trust_sha256, peer.trust_sha256,
                                 sizeof(local.trust_sha256)) == 0);
                    CHECK(target.trust.snapshot.epoch == fixture_epoch);
                }
                break;
            default:
                target.source_policy_allowed = false;
                CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &local));
                break;
            }
            original_trust = fixture.trust;
            original_rollback = fixture.rollback;
            original_admission = fixture.admission;
            const bool should_bind = mode == 0U || mode == 26U || mode == 31U;
            CHECK(companion_u5_cota_source_policy_prepare(&source, &peer, &provenance, 100U,
                                                          &runtime) == should_bind);
            CHECK(target.bindable == should_bind);
            CHECK(memcmp(&original_trust, &fixture.trust, sizeof(original_trust)) == 0 &&
                  memcmp(&original_rollback, &fixture.rollback, sizeof(original_rollback)) == 0 &&
                  memcmp(&original_admission, &fixture.admission, sizeof(original_admission)) == 0);
            if (should_bind) {
                CHECK(runtime.policy == &target.policy &&
                      runtime.policy_epoch == fixture_epoch + (mode == 26U ? 1U : 0U));
                CHECK(strcmp(target.policy.environment,
                             release != 0U ? "release" : "development") == 0);
                CHECK(strcmp(target.policy.channel, release != 0U ? "stable" : "development") == 0);
                CHECK(strcmp(target.policy.current_version[0], "u5-1.2.3") == 0 &&
                      strcmp(target.policy.current_version[1], "actual-s3-head") == 0);
                CHECK(target.policy.rollback_floor[0] == 5U &&
                      target.policy.rollback_floor[1] == 5U);
                CHECK(memcmp(target.policy.keys, target.trust.snapshot.keys,
                             sizeof(target.policy.keys)) == 0);
                CHECK(memcmp(target.local_facts.image_hash, local.image_sha256,
                             sizeof(local.image_sha256)) == 0);
                CHECK(!companion_u5_cota_source_policy_ready(&source));
                CHECK(runtime.release_unpersisted != NULL);
                if (mode == 0U) {
                    CHECK(runtime.release_unpersisted(runtime.context));
                    CHECK(!target.bindable && target.policy.current_version[1][0] == '\0' &&
                          companion_u5_cota_source_policy_ready(&source));
                    memcpy(peer.version, "new-s3-receiver", sizeof("new-s3-receiver"));
                    ++provenance.session[0];
                    provenance.received_at_ms = 101U;
                    CHECK(companion_u5_cota_source_policy_prepare(&source, &peer, &provenance, 101U,
                                                                  &runtime));
                    CHECK(target.bindable &&
                          strcmp(target.policy.current_version[1], "new-s3-receiver") == 0);
                    CHECK(memcmp(original_admission.records, fixture.admission.records,
                                 sizeof(original_admission.records)) == 0);
                }
                if (mode == 31U) {
                    CHECK(!runtime.release_unpersisted(runtime.context) && target.bindable &&
                          target.journal.initialized);
                    companion_u5_cota_snapshot_t rebound;
                    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, 2U, 101U,
                                                                 &rebound));
                    CHECK(rebound.active_transaction == 2U);
                    u5_cota_admit_selection_t exact = {
                        .transaction = 2U,
                        .bytes = 9000U,
                        .epoch = fixture_epoch,
                    };
                    memset(exact.package, 0x79, sizeof(exact.package));
                    memcpy(exact.policy, peer.trust_sha256, sizeof(exact.policy));
                    CHECK(runtime.eligible(runtime.context, &exact));
                    ++exact.transaction;
                    CHECK(!runtime.eligible(runtime.context, &exact));
                    --exact.transaction;
                    exact.package[0] ^= 1U;
                    CHECK(!runtime.eligible(runtime.context, &exact));
                }
                if (mode == 26U) {
                    CHECK(target.trust.snapshot.epoch == fixture_epoch + 1U);
                    trust = target.trust;
                    ++trust.snapshot.epoch;
                    CHECK(companion_u5_cota_trust_record_encode(
                        &trust.snapshot, trust.generation + 1U, fixture.trust.records[0],
                        sizeof(fixture.trust.records[0])));
                    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 101U,
                                                                  &local));
                    CHECK(target.trust.snapshot.epoch == fixture_epoch + 1U);
                    CHECK(!companion_u5_cota_source_policy_prepare(&source, &peer, &provenance,
                                                                   101U, &runtime));
                }
            } else {
                CHECK(runtime.policy == NULL);
            }
        }
    }
    return true;
}

static void make_selection(const companion_cota_runtime_admit_config_t *runtime,
                           u5_cota_admit_selection_t *selection) {
    memset(selection, 0, sizeof(*selection));
    selection->transaction = 0x1234U;
    selection->bytes = 9000U;
    selection->epoch = runtime->policy_epoch;
    fill_bytes(selection->package, sizeof(selection->package), 0x10U);
    memcpy(selection->policy, runtime->policy_sha256, sizeof(selection->policy));
}

static bool test_ready_body_and_journal_replay(void) {
    companion_u5_cota_admission_target_t target;
    companion_u5_cota_admission_target_t replay;
    companion_cota_runtime_admit_config_t runtime;
    companion_cota_runtime_admit_config_t replay_runtime;
    u5_cota_admit_selection_t selection;
    u5_cota_admit_selection_t replay_selection;
    companion_u5_cota_admission_state_t journal;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t replay_body[U5_COTA_ADMIT_BODY_BYTES];
    unsigned writes;

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_is_ready(&target));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_READY);
    CHECK(target.journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY);
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    CHECK(runtime.policy == &target.policy && runtime.workspace == &fixture.workspace);
    make_selection(&runtime, &selection);
    selection.epoch ^= 1U;
    CHECK(!runtime.eligible(runtime.context, &selection));
    selection.epoch ^= 1U;
    selection.policy[0] ^= 1U;
    CHECK(!runtime.eligible(runtime.context, &selection));
    selection.policy[0] ^= 1U;
    CHECK(runtime.eligible(runtime.context, &selection));
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(target.pending_valid);
    CHECK(companion_u5_cota_admission_body_validate(body));
    CHECK(memcmp(body, "CJD1", 4U) == 0);
    CHECK(read_le32(body + 4U) == selection.transaction);
    CHECK(read_le32(body + 8U) == selection.bytes);
    CHECK(memcmp(body + 12U, selection.package, 32U) == 0);
    CHECK(memcmp(body + 44U, fixture.manifest.manifest_sha256, 32U) == 0);
    CHECK(read_le32(body + 76U) == selection.epoch);
    CHECK(memcmp(body + 80U, selection.policy, 32U) == 0);
    CHECK(memcmp(body + 112U, fixture.local.image_hash, 32U) == 0);
    CHECK(memcmp(body + 144U, fixture.peer.image_hash, 32U) == 0);
    CHECK(memcmp(body + 176U, fixture.manifest.images[0].sha256, 32U) == 0);
    CHECK(memcmp(body + 208U, fixture.manifest.images[1].sha256, 32U) == 0);
    CHECK(read_le32(body + 240U) == 5U && read_le32(body + 244U) == 5U);
    CHECK(read_le32(body + 248U) == 5U && read_le32(body + 252U) == 5U);
    CHECK(read_le32(body + 256U) == 6U && read_le32(body + 260U) == 7U);
    CHECK(runtime.publish(runtime.context, &selection, body, sizeof(body)));
    CHECK(!target.pending_valid);
    CHECK(target.journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(companion_u5_cota_admission_load(&fixture.admission_storage, &journal) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(journal.initialized && journal.generation == 1U && journal.slot == 0U);
    CHECK(journal.peripheral_baseline_valid && journal.peripheral_baseline_mask == 0x1fU);
    CHECK(journal.verified_image_bytes == fixture.manifest.images[0].bytes &&
          journal.verified_image_bytes != selection.bytes);
    CHECK(memcmp(journal.body, body, sizeof(body)) == 0);
    writes = fixture.admission.program_count;

    CHECK(init_target(&replay, true));
    CHECK(companion_u5_cota_admission_target_is_ready(&replay));
    CHECK(companion_u5_cota_admission_target_runtime_config(&replay, &replay_runtime));
    make_selection(&replay_runtime, &replay_selection);
    fixture.pretrial_baseline_mask = 0x01U;
    CHECK(replay_runtime.eligible(replay_runtime.context, &replay_selection));
    CHECK(replay_runtime.build_body(replay_runtime.context, &replay_selection, &fixture.manifest,
                                    replay_body));
    CHECK(replay_runtime.publish(replay_runtime.context, &replay_selection, replay_body,
                                 sizeof(replay_body)));
    CHECK(fixture.admission.program_count == writes);
    CHECK(memcmp(replay_body, body, sizeof(body)) == 0);
    CHECK(replay.journal.peripheral_baseline_mask == 0x1fU);
    CHECK(replay.journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(companion_u5_cota_admission_record_encode_with_baseline(
        body, 1U, 0x1fU, fixture.admission.records[0], sizeof(fixture.admission.records[0])));
    fixture.admission.interrupt_program = true;
    for (size_t cut = 0U; cut <= COMPANION_U5_COTA_ADMISSION_RECORD_BYTES; cut += 16U) {
        memset(fixture.admission.records[1], UINT8_MAX, sizeof(fixture.admission.records[1]));
        fixture.admission.program_limit = cut;
        CHECK(init_target(&replay, true));
        CHECK(companion_u5_cota_admission_target_runtime_config(&replay, &replay_runtime));
        CHECK(replay_runtime.build_body(&replay, &selection, &fixture.manifest, replay_body));
        CHECK(!replay_runtime.publish(&replay, &selection, replay_body, sizeof(replay_body)));
        CHECK(companion_u5_cota_admission_load(&fixture.admission_storage, &journal) ==
              COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
        CHECK(memcmp(journal.body, body, sizeof(body)) == 0 && journal.peripheral_baseline_valid &&
              journal.peripheral_baseline_mask == 0x1fU && !journal.decision_present);
        if (cut < COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
            CHECK(journal.slot == 0U && journal.generation == 1U &&
                  journal.verified_image_bytes == 0U);
        } else {
            CHECK(journal.slot == 1U && journal.generation == 2U &&
                  journal.verified_image_bytes == fixture.manifest.images[0].bytes);
        }
    }
    fixture.admission.interrupt_program = false;
    /* The final quadword reached flash even though the writer lost its acknowledgement. */
    CHECK(init_target(&replay, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&replay, &replay_runtime));
    CHECK(replay_runtime.build_body(&replay, &selection, &fixture.manifest, replay_body));
    writes = fixture.admission.program_count;
    CHECK(replay_runtime.publish(&replay, &selection, replay_body, sizeof(replay_body)));
    CHECK(replay.journal.generation == 2U && replay.journal.slot == 1U &&
          fixture.admission.program_count == writes);
    memset(fixture.admission.records[1], UINT8_MAX, sizeof(fixture.admission.records[1]));
    CHECK(init_target(&replay, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&replay, &replay_runtime));
    CHECK(replay_runtime.build_body(&replay, &selection, &fixture.manifest, replay_body));
    CHECK(replay_runtime.publish(&replay, &selection, replay_body, sizeof(replay_body)));
    CHECK(replay.journal.generation == 2U && replay.journal.slot == 1U &&
          replay.journal.verified_image_bytes == fixture.manifest.images[0].bytes &&
          replay.journal.peripheral_baseline_mask == 0x1fU);
    fixture.admission.records[1][COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET + 4U] ^= 1U;
    CHECK(companion_u5_cota_admission_load(&fixture.admission_storage, &journal) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(journal.generation == 1U && journal.verified_image_bytes == 0U);
    return true;
}

static bool test_versioned_pretrial_baseline_record(void) {
    companion_u5_cota_admission_target_t target;
    companion_cota_runtime_admit_config_t runtime;
    companion_u5_cota_admission_state_t selected;
    u5_cota_admit_selection_t selection;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t legacy[COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    uint8_t baseline[COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    uint8_t erased_slot[COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    uint32_t generation;
    uint8_t decoded[U5_COTA_ADMIT_BODY_BYTES];

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(companion_u5_cota_admission_record_encode(body, 1U, legacy, sizeof(legacy)));
    CHECK(companion_u5_cota_admission_record_encode_with_baseline(body, 1U, 0x1fU, baseline,
                                                                  sizeof(baseline)));
    CHECK(!companion_u5_cota_admission_record_encode_with_baseline(body, 1U, 0U, baseline,
                                                                   sizeof(baseline)));
    CHECK(companion_u5_cota_admission_record_encode_with_baseline(body, 1U, 0x1fU, baseline,
                                                                  sizeof(baseline)));
    CHECK(companion_u5_cota_admission_record_decode(baseline, sizeof(baseline), decoded,
                                                    &generation));
    CHECK(generation == 1U && memcmp(decoded, body, sizeof(body)) == 0);
    memset(erased_slot, UINT8_MAX, sizeof(erased_slot));
    CHECK(companion_u5_cota_admission_select(baseline, erased_slot, &selected));
    CHECK(selected.peripheral_baseline_valid && selected.peripheral_baseline_mask == 0x1fU);
    CHECK(!companion_u5_cota_admission_select(baseline, legacy, &selected));
    baseline[COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET] ^= 1U;
    CHECK(!companion_u5_cota_admission_record_decode(baseline, sizeof(baseline), decoded,
                                                     &generation));
    CHECK(companion_u5_cota_admission_select(legacy, baseline, &selected));
    CHECK(!selected.peripheral_baseline_valid);
    CHECK(companion_u5_cota_admission_select(legacy, erased_slot, &selected));
    CHECK(!selected.peripheral_baseline_valid && selected.peripheral_baseline_mask == 0U);
    return true;
}

static bool test_separate_decision_record_and_torn_fallback(void) {
    companion_u5_cota_admission_target_t target;
    companion_cota_runtime_admit_config_t runtime;
    companion_u5_cota_admission_state_t selected;
    u5_cota_admit_selection_t selection;
    decision_authority_t authority = {0};
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t other[U5_COTA_ADMIT_BODY_BYTES];
    unsigned writes;

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.eligible(runtime.context, &selection));
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(runtime.publish(runtime.context, &selection, body, sizeof(body)));
    CHECK(companion_u5_cota_admission_load(&fixture.admission_storage, &selected) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(selected.initialized && selected.peripheral_baseline_valid &&
          !selected.decision_present && selected.slot == 0U && selected.generation == 1U);
    writes = fixture.admission.program_count;

    CHECK(!companion_u5_cota_admission_write_decision(&fixture.admission_storage, body, NULL,
                                                      &authority, &selected));
    CHECK(!companion_u5_cota_admission_write_decision(&fixture.admission_storage, body,
                                                      authorize_decision, &authority, &selected));
    CHECK(fixture.admission.program_count == writes && authority.calls == 1U);
    memcpy(other, body, sizeof(other));
    other[12U] ^= 1U;
    authority.allowed = true;
    CHECK(!companion_u5_cota_admission_write_decision(&fixture.admission_storage, other,
                                                      authorize_decision, &authority, &selected));
    CHECK(authority.calls == 1U && fixture.admission.program_count == writes);

    fixture.admission.corrupt_program = true;
    CHECK(!companion_u5_cota_admission_write_decision(&fixture.admission_storage, body,
                                                      authorize_decision, &authority, &selected));
    CHECK(companion_u5_cota_admission_load(&fixture.admission_storage, &selected) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(!selected.decision_present && selected.slot == 0U && selected.generation == 1U);
    fixture.admission.corrupt_program = false;

    CHECK(companion_u5_cota_admission_write_decision(&fixture.admission_storage, body,
                                                     authorize_decision, &authority, &selected));
    CHECK(selected.decision_present && selected.peripheral_baseline_valid &&
          selected.peripheral_baseline_mask == fixture.pretrial_baseline_mask &&
          selected.slot == 1U && selected.generation == 2U &&
          memcmp(selected.body, body, sizeof(body)) == 0);
    writes = fixture.admission.program_count;
    CHECK(companion_u5_cota_admission_write_decision(&fixture.admission_storage, body,
                                                     authorize_decision, &authority, &selected));
    CHECK(selected.decision_present && fixture.admission.program_count == writes);
    CHECK(!companion_u5_cota_admission_write_with_baseline(
        &fixture.admission_storage, body, fixture.pretrial_baseline_mask, &selected));
    CHECK(fixture.admission.program_count == writes);

    fixture.admission.records[1][288U] ^= 1U;
    CHECK(companion_u5_cota_admission_load(&fixture.admission_storage, &selected) ==
          COMPANION_U5_COTA_ADMISSION_LOAD_VALID);
    CHECK(!selected.decision_present && selected.slot == 0U && selected.generation == 1U);
    return true;
}

static bool test_target_snapshot_bound_to_fresh_local_state(void) {
    companion_u5_cota_admission_target_t admission_target;
    companion_u5_cota_snapshot_target_t snapshot_target;
    companion_u5_cota_primary_measurement_t measurement;
    companion_u5_cota_install_owner_t owner;
    companion_u5_cota_image_identity_t resumed;
    companion_cota_runtime_admit_config_t runtime;
    companion_u5_cota_mcuboot_header_view_t header;
    companion_u5_cota_snapshot_t snapshot;
    companion_u5_ota_image_state_t image_state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    u5_cota_admit_selection_t selection;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t measured_hash[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t zero_hash[COMPANION_U5_COTA_HASH_BYTES] = {0};
    uint32_t image_bytes;
    uint32_t counter;
    unsigned writes;
    int swap_type = 1;

    CHECK(prepare_fixture());
    prepare_primary_mock();
    put_le32(primary_mock.bytes + 32U + 1200U + 8U, 5U);
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    while (measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
        CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    }
    CHECK(companion_u5_cota_primary_measurement_result(&measurement, &image_bytes, measured_hash,
                                                       &counter, &header));
    CHECK(counter == 5U);
    memcpy(fixture.local.image_hash, measured_hash, sizeof(measured_hash));
    CHECK(init_target(&admission_target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&admission_target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.eligible(runtime.context, &selection));
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(runtime.publish(runtime.context, &selection, body, sizeof(body)));
    writes = fixture.admission.program_count;
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &admission_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 100U,
                                                  &snapshot));
    while (snapshot_target.measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
        primary_mock.bytes_this_step = 0U;
        companion_u5_cota_snapshot_target_step(&snapshot_target);
        CHECK(primary_mock.bytes_this_step <= 512U);
        CHECK(snapshot_target.measurement.state != COMPANION_U5_COTA_MEASURE_FAILED);
    }
    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 100U,
                                                 &snapshot));
    CHECK(companion_u5_cota_snapshot_validate(&snapshot));
    CHECK(snapshot.active_transaction == selection.transaction && snapshot.security_counter == 5U &&
          snapshot.rollback_floor == 5U && snapshot.trust_epoch == fixture_epoch &&
          snapshot.trial_attempts == 0U && !snapshot.candidate_running);
    CHECK(strcmp(snapshot.version, "u5-1.2.3") == 0);
    CHECK(memcmp(snapshot.image_sha256, measured_hash, sizeof(measured_hash)) == 0);
    CHECK(memcmp(snapshot.active_package_sha256, selection.package, sizeof(selection.package)) ==
          0);
    CHECK((snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) == 0U &&
          memcmp(snapshot.durable_decision_sha256, zero_hash, sizeof(zero_hash)) == 0);
    CHECK(fixture.admission.program_count == writes);

    memset(&install_mock, 0, sizeof(install_mock));
    memset(install_mock.journal, UINT8_MAX, sizeof(install_mock.journal));
    const companion_u5_cota_install_owner_config_t owner_config = candidate_owner_config();
    CHECK(companion_u5_cota_install_owner_init(&owner, &owner_config));
    CHECK(companion_u5_cota_snapshot_target_bind_candidate(&snapshot_target, &owner));
    CHECK(companion_u5_cota_snapshot_target_bind_swap_type(&snapshot_target, durable_swap_type,
                                                           &swap_type));
    companion_u5_cota_snapshot_t peer = trial_peer_snapshot(body);
    CHECK(companion_u5_cota_snapshot_validate(&peer));
    for (swap_type = 1; swap_type <= 5; ++swap_type) {
        CHECK(companion_u5_cota_snapshot_target_install_resume(
                  &snapshot_target, selection.transaction, &peer, &resumed) == (swap_type == 1));
        CHECK(companion_u5_cota_snapshot_target_trial_resume(
                  &snapshot_target, selection.transaction, &peer, &resumed) ==
              (swap_type == 1 || swap_type == 2));
    }
    swap_type = 1;
    CHECK(companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                         &peer, &resumed));
    CHECK(resumed.image_bytes == fixture.manifest.images[0].bytes &&
          resumed.security_counter == fixture.manifest.images[0].security_counter &&
          memcmp(resumed.image_sha256, body + 176U, 32U) == 0 &&
          memcmp(resumed.manifest_sha256, body + 44U, 32U) == 0);
    for (unsigned mismatch = 0U; mismatch < 8U; ++mismatch) {
        peer = trial_peer_snapshot(body);
        switch (mismatch) {
        case 0U:
            peer.image_sha256[0] ^= 1U;
            break;
        case 1U:
            peer.active_package_sha256[0] ^= 1U;
            break;
        case 2U:
            ++peer.trust_epoch;
            break;
        case 3U:
            peer.trust_sha256[0] ^= 1U;
            break;
        case 4U:
            ++peer.security_counter;
            break;
        case 5U:
            ++peer.rollback_floor;
            break;
        case 6U:
            ++peer.active_transaction;
            break;
        default:
            peer.trial_attempts = 0U;
            break;
        }
        CHECK(!companion_u5_cota_snapshot_target_trial_resume(
            &snapshot_target, selection.transaction, &peer, &resumed));
        CHECK(!companion_u5_cota_snapshot_target_install_resume(
            &snapshot_target, selection.transaction, &peer, &resumed));
    }
    CHECK(fixture.admission.program_count == writes && install_mock.programs == 0U);

    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction + 1U,
                                                  101U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_BINDING);
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 0U,
                                                  &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_REQUEST_CONTEXT_INVALID);
    CHECK(atomic_load_explicit(&snapshot_target.last_failure_diagnostic, memory_order_acquire) ==
          COMPANION_U5_COTA_SNAPSHOT_DIAG_REQUEST_CONTEXT_INVALID);
    image_state = COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 102U,
                                                  &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL);
    image_state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    snapshot_target.measurement.digest[0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 103U,
                                                  &snapshot));
    snapshot_target.measurement.digest[0] ^= 1U;
    CHECK(companion_u5_ota_rollback_record_encode(6U, 4U, fixture.rollback.records[0],
                                                  sizeof(fixture.rollback.records[0])));
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 104U,
                                                  &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_COUNTER_RELATION);
    CHECK(companion_u5_ota_rollback_record_encode(5U, 4U, fixture.rollback.records[0],
                                                  sizeof(fixture.rollback.records[0])));
    fixture.trust.records[0][0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 105U,
                                                  &snapshot));
    fixture.trust.records[0][0] ^= 1U;
    fixture.admission.records[0][0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 106U,
                                                  &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL);
    fixture.admission.records[0][0] ^= 1U;
    CHECK(fixture.admission.program_count == writes);
    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 107U,
                                                 &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE &&
          atomic_load_explicit(&snapshot_target.last_failure_diagnostic, memory_order_acquire) ==
              COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL);
    return true;
}

static bool test_first_confirmed_source_snapshot(void) {
    companion_u5_cota_admission_target_t admission_target;
    companion_u5_cota_snapshot_target_t snapshot_target;
    companion_u5_cota_install_owner_t pending_owner = {0};
    companion_u5_cota_primary_measurement_t measurement;
    companion_cota_runtime_admit_config_t runtime;
    companion_u5_cota_mcuboot_header_view_t header;
    companion_u5_cota_snapshot_t snapshot;
    companion_u5_ota_image_state_t image_state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    u5_cota_admit_selection_t selection;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t measured_hash[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t zero_hash[COMPANION_U5_COTA_HASH_BYTES] = {0};
    uint32_t image_bytes;
    uint32_t counter;

    CHECK(prepare_fixture());
    prepare_primary_mock();
    put_le32(primary_mock.bytes + 32U + 1200U + 8U, 5U);
    CHECK(companion_u5_cota_primary_measurement_begin(&measurement, primary_read, &primary_mock));
    while (measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
        CHECK(companion_u5_cota_primary_measurement_step(&measurement));
    }
    CHECK(companion_u5_cota_primary_measurement_result(&measurement, &image_bytes, measured_hash,
                                                       &counter, &header));
    CHECK(counter == 5U);
    memcpy(fixture.local.image_hash, measured_hash, sizeof(measured_hash));
    CHECK(init_target(&admission_target, true));
    CHECK(companion_u5_cota_admission_target_is_ready(&admission_target));
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &admission_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_MEASUREMENT_PENDING);
    while (snapshot_target.measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
        companion_u5_cota_snapshot_target_step(&snapshot_target);
        CHECK(snapshot_target.measurement.state != COMPANION_U5_COTA_MEASURE_FAILED);
    }
    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 100U, &snapshot));
    CHECK(snapshot.flags ==
              (COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
               COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT) &&
          snapshot.active_transaction == 0U && snapshot.trial_attempts == 0U &&
          snapshot.security_counter == 5U && snapshot.rollback_floor == 5U &&
          snapshot.trust_epoch == fixture_epoch && strcmp(snapshot.version, "u5-1.2.3") == 0 &&
          memcmp(snapshot.image_sha256, measured_hash, sizeof(measured_hash)) == 0 &&
          memcmp(snapshot.active_package_sha256, zero_hash, sizeof(zero_hash)) == 0 &&
          memcmp(snapshot.durable_decision_sha256, zero_hash, sizeof(zero_hash)) == 0);
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE);
    CHECK(fixture.admission.program_count == 0U);
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 7U, 101U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL);
    snapshot_target.candidate_owner = &pending_owner;
    snapshot_target.candidate_recovery.result = COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 101U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL &&
          companion_u5_cota_snapshot_target_peer_error_class(&snapshot_target) == 2U);
    snapshot_target.candidate_owner = NULL;
    image_state = COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 102U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_STATE);
    image_state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    admission_target.local_facts.image_hash[0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 103U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_LOCAL_IDENTITY);
    admission_target.local_facts.image_hash[0] ^= 1U;
    fixture.trust.records[0][0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 104U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_READ);
    fixture.trust.records[0][0] ^= 1U;
    fixture.admission.records[0][0] = 0U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 105U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL &&
          companion_u5_cota_snapshot_target_peer_error_class(&snapshot_target) == 2U);
    fixture.admission.records[0][0] = UINT8_MAX;

    CHECK(companion_u5_cota_admission_target_runtime_config(&admission_target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.eligible(runtime.context, &selection));
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(runtime.publish(runtime.context, &selection, body, sizeof(body)));
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, 0U, 106U, &snapshot));
    CHECK(snapshot_target.diagnostic == COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL);
    return true;
}

#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
static bool check_usb_recovery(companion_u5_cota_snapshot_target_t trial,
                               const companion_u5_cota_image_identity_t *predecessor, int *swap,
                               companion_u5_ota_image_state_t *image_state) {
    static const char hex[] = "0123456789abcdef";
    char sha256[65];
    companion_u5_ota_rollback_counter_t floor;
    const rollback_mock_t prior = fixture.rollback;
    for (size_t i = 0U; i < sizeof(predecessor->image_sha256); ++i) {
        const uint8_t byte = predecessor->image_sha256[i];
        sha256[2U * i] = hex[byte >> 4U];
        sha256[2U * i + 1U] = hex[byte & 15U];
    }
    sha256[64] = '\0';
    CHECK(companion_u5_ota_rollback_counter_update(&fixture.rollback_storage, 6U, &floor));
    trial.measurement.security_counter = 7U;
    trial.measurement.digest[0] ^= 1U;
    trial.candidate_recorded = false;
    recovery_confirmations = 0U;
    recovery_swap = swap;
    recovery_image_state = image_state;

    companion_u5_cota_snapshot_target_t wrong_predecessor = trial;
    sha256[0] = sha256[0] == '0' ? '1' : '0';
    for (uint32_t now = 20U; now <= 2600U; now += 20U)
        companion_u5_cota_usb_recovery_step(&wrong_predecessor, sha256, now, true);
    CHECK(wrong_predecessor.usb_recovery_status == COMPANION_U5_USB_RECOVERY_REFUSED &&
          recovery_confirmations == 0U);
    sha256[0] = hex[predecessor->image_sha256[0] >> 4U];

    for (uint32_t now = 20U; now <= 1000U; now += 20U)
        companion_u5_cota_usb_recovery_step(&trial, sha256, now, true);
    CHECK(trial.usb_recovery_status == COMPANION_U5_USB_RECOVERY_READY &&
          recovery_confirmations == 0U);
    for (uint32_t now = 1200U; now < 3200U; now += 20U)
        companion_u5_cota_usb_recovery_step(&trial, sha256, now, true);
    CHECK(trial.usb_recovery_status == COMPANION_U5_USB_RECOVERY_READY &&
          recovery_confirmations == 0U);
    companion_u5_cota_usb_recovery_step(&trial, sha256, 3200U, false);
    CHECK(trial.usb_recovery_status == COMPANION_U5_USB_RECOVERY_CHECKING &&
          recovery_confirmations == 0U);
    for (uint32_t now = 3220U; now < 5220U; now += 20U)
        companion_u5_cota_usb_recovery_step(&trial, sha256, now, true);
    CHECK(recovery_confirmations == 0U);
    companion_u5_cota_usb_recovery_step(&trial, sha256, 5220U, true);
    CHECK(trial.usb_recovery_status == COMPANION_U5_USB_RECOVERY_RESET_REQUIRED &&
          trial.usb_recovery_floor == 6U && recovery_confirmations == 1U);
    CHECK(companion_u5_ota_rollback_counter_update(&fixture.rollback_storage, 7U, &floor));
    trial.usb_recovery_status = 0;
    companion_u5_cota_usb_recovery_step(&trial, sha256, 20U, true);
    CHECK(trial.usb_recovery_status == COMPANION_U5_USB_RECOVERY_PERSISTENT &&
          trial.usb_recovery_floor == 7U && recovery_confirmations == 1U);

    fixture.rollback = prior;
    recovery_swap = NULL;
    recovery_image_state = NULL;
    *swap = 4;
    *image_state = COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE;
    return true;
}
#endif

static bool test_candidate_startup_snapshot_without_source_admit(void) {
    static const uint8_t decision_domain[] = "COTA-JOINT-DECISION-V1";
    static const uint8_t admission_domain[] = "COTA-ADMISSION-V1";
    companion_u5_cota_admission_target_t source_target;
    companion_u5_cota_admission_target_t candidate_target;
    companion_u5_cota_snapshot_target_t snapshot_target;
    companion_u5_cota_install_owner_t owner;
    companion_u5_cota_install_owner_config_t owner_config;
    companion_cota_runtime_admit_config_t runtime;
    companion_u5_cota_image_identity_t identity = {0};
    companion_u5_cota_snapshot_t snapshot;
    companion_u5_ota_image_state_t image_state = COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE;
    u5_cota_admit_selection_t selection;
    struct tc_sha256_state_struct sha;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    uint8_t decision_id[COMPANION_U5_COTA_HASH_BYTES];
    decision_authority_t authority = {.allowed = true};
    companion_u5_cota_admission_state_t decided;
    uint32_t last_record;
    unsigned programs;
    int swap_type = 4;

    CHECK(prepare_fixture());
    prepare_primary_mock();
    put_le16(primary_mock.bytes + 22U, 4U);
    put_le32(primary_mock.bytes + 32U + 1200U + 8U, 6U);
    CHECK(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_update(&sha, primary_mock.bytes, primary_mock.length) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_final(identity.image_sha256, &sha) == TC_CRYPTO_SUCCESS);
    memcpy(fixture.manifest.images[0].sha256, identity.image_sha256, sizeof(identity.image_sha256));
    fixture.manifest.images[0].bytes = (uint32_t)primary_mock.length;
    CHECK(init_target(&source_target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&source_target, &runtime));
    make_selection(&runtime, &selection);
    selection.bytes = COMPANION_U5_COTA_DATA_OFFSET + (uint32_t)primary_mock.length;
    CHECK(runtime.eligible(runtime.context, &selection));
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(runtime.publish(runtime.context, &selection, body, sizeof(body)));

    identity.image_bytes = (uint32_t)primary_mock.length;
    identity.security_counter = 6U;
    memcpy(identity.manifest_sha256, fixture.manifest.manifest_sha256,
           sizeof(identity.manifest_sha256));
    CHECK(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_update(&sha, admission_domain, sizeof(admission_domain)) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_update(&sha, body, sizeof(body)) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_final(identity.admission_sha256, &sha) == TC_CRYPTO_SUCCESS);

    memset(&install_mock, 0, sizeof(install_mock));
    memset(install_mock.journal, UINT8_MAX, sizeof(install_mock.journal));
    memcpy(install_mock.secondary, primary_mock.bytes, primary_mock.length);
    install_mock.safe = true;
    owner_config = candidate_owner_config();
    CHECK(seed_candidate_journal(&owner_config.journal_storage, selection.transaction, &identity));
    const companion_u5_cota_admission_target_config_t unbound_config = {
        .trust_storage = &fixture.trust_storage,
        .rollback_storage = &fixture.rollback_storage,
        .admission_storage = &fixture.admission_storage,
        .policy = NULL,
        .workspace = &fixture.workspace,
        .read_local_facts = read_local,
        .local_context = &fixture,
        .read_peer_facts = read_peer,
        .peer_context = &fixture,
        .read_pretrial_baseline = read_pretrial_baseline,
        .pretrial_baseline_context = &fixture,
        .deadline_ms = 60000U,
        .read_timeout_ms = 1000U,
    };
    memset(&candidate_target, 0, sizeof(candidate_target));
    CHECK(companion_u5_cota_admission_target_init(&candidate_target, &unbound_config));
    CHECK(!companion_u5_cota_admission_target_is_ready(&candidate_target) &&
          candidate_target.status == COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE);
    CHECK(candidate_target.journal.initialized &&
          candidate_target.journal.peripheral_baseline_valid &&
          candidate_target.journal.peripheral_baseline_mask == fixture.pretrial_baseline_mask);
    CHECK(companion_u5_cota_install_owner_init(&owner, &owner_config));
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &candidate_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(companion_u5_cota_snapshot_target_bind_candidate(&snapshot_target, &owner));
    programs = install_mock.programs;
    for (unsigned step = 0U;
         step < 6000U &&
         (snapshot_target.measurement.state != COMPANION_U5_COTA_MEASURE_READY ||
          snapshot_target.candidate_recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING);
         ++step) {
        primary_mock.bytes_this_step = 0U;
        companion_u5_cota_snapshot_target_step(&snapshot_target);
        CHECK(primary_mock.bytes_this_step <= 512U && !snapshot_target.candidate_fault);
    }
    CHECK(snapshot_target.measurement.state == COMPANION_U5_COTA_MEASURE_READY &&
          snapshot_target.candidate_recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_VALID);
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 100U,
                                                  &snapshot));
    CHECK(!snapshot_target.candidate_recorded && install_mock.programs == programs);
    install_mock.power = true;
    companion_u5_cota_snapshot_target_step(&snapshot_target);
    CHECK(snapshot_target.candidate_recorded && !snapshot_target.candidate_fault &&
          snapshot_target.candidate_recovery.selected.trial_attempts == 1U &&
          !owner.admission_bound);
    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 101U,
                                                 &snapshot));
    CHECK(snapshot.trust_epoch == fixture_epoch && snapshot.candidate_running &&
          snapshot.trial_attempts == 1U &&
          (snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U &&
          snapshot.security_counter == 6U && snapshot.rollback_floor == 5U &&
          strcmp(snapshot.version, "u5-1.2.4") == 0);
    CHECK((snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) == 0U);
    CHECK(companion_u5_cota_snapshot_target_bind_swap_type(&snapshot_target, durable_swap_type,
                                                           &swap_type));
    companion_u5_cota_snapshot_t peer = trial_peer_snapshot(body);
    companion_u5_cota_image_identity_t resumed;
    programs = install_mock.programs;
    CHECK(companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                         &peer, &resumed));
    CHECK(companion_u5_cota_image_identity_equal(&resumed, &identity));
    CHECK(!companion_u5_cota_snapshot_target_install_resume(&snapshot_target, selection.transaction,
                                                            &peer, &resumed));
    for (swap_type = 0; swap_type <= 5; ++swap_type) {
        CHECK(companion_u5_cota_snapshot_target_trial_resume(
                  &snapshot_target, selection.transaction, &peer, &resumed) == (swap_type == 4));
    }
    swap_type = 4;
    snapshot_target.candidate_recorded = false;
    CHECK(!companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                          &peer, &resumed));
    snapshot_target.candidate_recorded = true;
    owner.candidate_boot_recorded = false;
    CHECK(!companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                          &peer, &resumed));
    owner.candidate_boot_recorded = true;
    ++owner.recorded_transaction;
    CHECK(!companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                          &peer, &resumed));
    --owner.recorded_transaction;
    owner.recorded_image_sha256[0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                          &peer, &resumed));
    owner.recorded_image_sha256[0] ^= 1U;
    --snapshot_target.measurement.signed_image_bytes;
    CHECK(!companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                          &peer, &resumed));
    ++snapshot_target.measurement.signed_image_bytes;
    CHECK(companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                         &peer, &resumed));
    CHECK(install_mock.programs == programs);
    CHECK(companion_u5_cota_admission_write_decision(&fixture.admission_storage, body,
                                                     authorize_decision, &authority, &decided));
    CHECK(decided.decision_present && authority.calls == 1U);
    CHECK(!companion_u5_cota_snapshot_target_trial_resume(&snapshot_target, selection.transaction,
                                                          &peer, &resumed));
    CHECK(tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_update(&sha, decision_domain, sizeof(decision_domain)) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_update(&sha, body, sizeof(body)) == TC_CRYPTO_SUCCESS);
    CHECK(tc_sha256_final(decision_id, &sha) == TC_CRYPTO_SUCCESS);
    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 101U,
                                                 &snapshot));
    CHECK((snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U &&
          memcmp(snapshot.durable_decision_sha256, decision_id, sizeof(decision_id)) == 0);
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
    CHECK(check_usb_recovery(snapshot_target, &identity, &swap_type, &image_state));
#endif
    programs = install_mock.programs;
    companion_u5_cota_snapshot_target_step(&snapshot_target);
    CHECK(install_mock.programs == programs);
    last_record = snapshot_target.candidate_recovery.selected.next_record_offset - 16U;
    install_mock.journal[last_record + 4U] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 102U,
                                                  &snapshot));
    install_mock.journal[last_record + 4U] ^= 1U;
    fixture.admission.records[0][0] ^= 1U;
    fixture.admission.records[1][0] ^= 1U;
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 103U,
                                                  &snapshot));
    fixture.admission.records[0][0] ^= 1U;
    fixture.admission.records[1][0] ^= 1U;

    CHECK(companion_u5_cota_install_owner_init(&owner, &owner_config));
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &candidate_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(companion_u5_cota_snapshot_target_bind_candidate(&snapshot_target, &owner));
    for (unsigned step = 0U; step < 6000U && !snapshot_target.candidate_recorded; ++step) {
        companion_u5_cota_snapshot_target_step(&snapshot_target);
        CHECK(!snapshot_target.candidate_fault);
    }
    CHECK(snapshot_target.candidate_recorded &&
          snapshot_target.candidate_recovery.selected.trial_attempts == 2U);
    CHECK(companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 104U,
                                                 &snapshot));
    CHECK(snapshot.trial_attempts == 2U);

    CHECK(companion_u5_cota_install_owner_init(&owner, &owner_config));
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &candidate_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(companion_u5_cota_snapshot_target_bind_candidate(&snapshot_target, &owner));
    for (unsigned step = 0U; step < 6000U && !snapshot_target.candidate_recorded; ++step) {
        companion_u5_cota_snapshot_target_step(&snapshot_target);
        CHECK(!snapshot_target.candidate_fault);
    }
    CHECK(snapshot_target.candidate_recorded &&
          snapshot_target.candidate_recovery.selected.trial_attempts == 3U);
    CHECK(companion_u5_cota_install_owner_init(&owner, &owner_config));
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &candidate_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(companion_u5_cota_snapshot_target_bind_candidate(&snapshot_target, &owner));
    programs = install_mock.programs;
    for (unsigned step = 0U; step < 6000U && !snapshot_target.candidate_fault; ++step) {
        companion_u5_cota_snapshot_target_step(&snapshot_target);
    }
    CHECK(snapshot_target.candidate_fault && !snapshot_target.candidate_recorded &&
          install_mock.programs == programs);
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 105U,
                                                  &snapshot));

    memset(install_mock.journal, UINT8_MAX, sizeof(install_mock.journal));
    identity.image_sha256[0] ^= 1U;
    CHECK(seed_candidate_journal(&owner_config.journal_storage, selection.transaction, &identity));
    CHECK(companion_u5_cota_install_owner_init(&owner, &owner_config));
    CHECK(companion_u5_cota_snapshot_target_init(&snapshot_target, &candidate_target, primary_read,
                                                 &primary_mock, read_image_state, &image_state));
    CHECK(companion_u5_cota_snapshot_target_bind_candidate(&snapshot_target, &owner));
    programs = install_mock.programs;
    for (unsigned step = 0U; step < 6000U && !snapshot_target.candidate_fault; ++step) {
        companion_u5_cota_snapshot_target_step(&snapshot_target);
    }
    CHECK(snapshot_target.candidate_fault && !snapshot_target.candidate_recorded &&
          install_mock.programs == programs);
    CHECK(!companion_u5_cota_snapshot_target_read(&snapshot_target, selection.transaction, 106U,
                                                  &snapshot));
    return true;
}

static bool test_fail_closed_initialization(void) {
    companion_u5_cota_admission_target_t target;

    CHECK(prepare_fixture());
    fixture.trust.read_fail = true;
    CHECK(init_target(&target, true));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_TRUST_UNAVAILABLE &&
          !companion_u5_cota_admission_target_is_ready(&target));

    CHECK(prepare_fixture());
    fixture.rollback.read_fail = true;
    CHECK(init_target(&target, true));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_ROLLBACK_UNAVAILABLE);

    CHECK(prepare_fixture());
    fixture.admission.records[0][0] = 0U;
    CHECK(init_target(&target, true));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_JOURNAL_UNAVAILABLE);

    CHECK(prepare_fixture());
    memcpy(fixture.policy.environment, "release", sizeof("release"));
    CHECK(init_target(&target, true));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE);

    CHECK(prepare_fixture());
    fixture.local_fail = true;
    CHECK(init_target(&target, true));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_LOCAL_FACTS_UNAVAILABLE);

    CHECK(prepare_fixture());
    CHECK(init_target(&target, false));
    CHECK(target.status == COMPANION_U5_COTA_TARGET_PEER_FACTS_UNAVAILABLE);
    return true;
}

static bool test_revalidation_and_storage_faults(void) {
    companion_u5_cota_admission_target_t target;
    companion_cota_runtime_admit_config_t runtime;
    u5_cota_admit_selection_t selection;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    fixture.local.image_hash[0] ^= 1U;
    CHECK(!runtime.publish(runtime.context, &selection, body, sizeof(body)));
    CHECK(target.pending_valid);
    runtime.abort(runtime.context);
    CHECK(!target.pending_valid);

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    fixture.peer.image_hash[0] ^= 1U;
    CHECK(!runtime.publish(runtime.context, &selection, body, sizeof(body)));
    runtime.abort(runtime.context);
    CHECK(!target.pending_valid);

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    fixture.baseline_fail = true;
    CHECK(!runtime.publish(runtime.context, &selection, body, sizeof(body)));
    CHECK(fixture.admission.program_count == 0U);
    runtime.abort(runtime.context);
    CHECK(!target.pending_valid);

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    fixture.admission.program_fail = true;
    CHECK(!runtime.publish(runtime.context, &selection, body, sizeof(body)));
    runtime.abort(runtime.context);
    CHECK(!target.pending_valid);

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    CHECK(runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    fixture.admission.corrupt_program = true;
    CHECK(!runtime.publish(runtime.context, &selection, body, sizeof(body)));
    runtime.abort(runtime.context);
    CHECK(!target.pending_valid);

    CHECK(prepare_fixture());
    CHECK(init_target(&target, true));
    CHECK(companion_u5_cota_admission_target_runtime_config(&target, &runtime));
    make_selection(&runtime, &selection);
    fixture.manifest.images[1].security_counter = 5U;
    CHECK(!runtime.build_body(runtime.context, &selection, &fixture.manifest, body));
    CHECK(!target.pending_valid);
    return true;
}

/* The target-only storage entry points are intentionally not exercised here. */
const companion_u5_cota_trust_storage_t *companion_u5_cota_trust_target_storage(void) {
    return NULL;
}

const companion_u5_ota_rollback_storage_t *companion_u5_ota_rollback_target_storage(void) {
    return NULL;
}

bool companion_u5_ota_image_confirmation_target_init(
    companion_u5_ota_image_confirmation_t *confirmation) {
    (void)confirmation;
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
    return recovery_swap != NULL;
#else
    return false;
#endif
}

#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
bool companion_u5_ota_image_confirm(void *context) {
    if (context == NULL || recovery_swap == NULL || *recovery_swap != 4)
        return false;
    *recovery_swap = 1;
    *recovery_image_state = COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    ++recovery_confirmations;
    return true;
}
#endif

bool companion_u5_ota_image_confirmation_state(
    const companion_u5_ota_image_confirmation_t *confirmation,
    companion_u5_ota_image_state_t *state) {
    (void)confirmation;
    (void)state;
    return false;
}

HAL_StatusTypeDef HAL_FLASH_Unlock(void) { return HAL_OK; }

HAL_StatusTypeDef HAL_FLASH_Lock(void) { return HAL_OK; }

HAL_StatusTypeDef HAL_FLASHEx_Erase(const FLASH_EraseInitTypeDef *erase, uint32_t *page_error) {
    (void)erase;
    if (page_error != NULL) {
        *page_error = UINT32_MAX;
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_FLASH_Program(uint32_t type, uint32_t address, uint32_t data_address) {
    (void)type;
    (void)address;
    (void)data_address;
    return HAL_OK;
}

int main(void) {
    const uint32_t epochs[] = {7U, 0U};
    for (unsigned index = 0U; index < 2U; ++index) {
        fixture_epoch = epochs[index];
        if (!test_durable_state_response() || !test_mcuboot_header_layout() ||
            !test_bounded_primary_measurement() || !test_ready_body_and_journal_replay() ||
            !test_versioned_pretrial_baseline_record() ||
            !test_separate_decision_record_and_torn_fallback() ||
            !test_target_snapshot_bound_to_fresh_local_state() ||
            !test_first_confirmed_source_snapshot() || !test_first_source_policy_bootstrap() ||
            !test_candidate_startup_snapshot_without_source_admit() ||
            !test_fail_closed_initialization() || !test_revalidation_and_storage_faults()) {
            return 1;
        }
    }
    puts("U5 COTA trusted admission target: 11 groups at initial/rotated epochs PASS");
    return 0;
}
