#include "u5_cota_trust_policy.h"
#include "u5_ota_partitions.h"

#include <stdio.h>
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static const uint8_t key_a[COMPANION_U5_COTA_PUBLIC_KEY_BYTES] = {
    0x04U, 0x7cU, 0xf2U, 0x7bU, 0x18U, 0x8dU, 0x03U, 0x4fU, 0x7eU, 0x8aU, 0x52U, 0x38U, 0x03U,
    0x04U, 0xb5U, 0x1aU, 0xc3U, 0xc0U, 0x89U, 0x69U, 0xe2U, 0x77U, 0xf2U, 0x1bU, 0x35U, 0xa6U,
    0x0bU, 0x48U, 0xfcU, 0x47U, 0x66U, 0x99U, 0x78U, 0x07U, 0x77U, 0x55U, 0x10U, 0xdbU, 0x8eU,
    0xd0U, 0x40U, 0x29U, 0x3dU, 0x9aU, 0xc6U, 0x9fU, 0x74U, 0x30U, 0xdbU, 0xbaU, 0x7dU, 0xadU,
    0xe6U, 0x3cU, 0xe9U, 0x82U, 0x29U, 0x9eU, 0x04U, 0xb7U, 0x9dU, 0x22U, 0x78U, 0x73U, 0xd1U};

static const uint8_t key_b[COMPANION_U5_COTA_PUBLIC_KEY_BYTES] = {
    0x04U, 0x6bU, 0x17U, 0xd1U, 0xf2U, 0xe1U, 0x2cU, 0x42U, 0x47U, 0xf8U, 0xbcU, 0xe6U, 0xe5U,
    0x63U, 0xa4U, 0x40U, 0xf2U, 0x77U, 0x03U, 0x7dU, 0x81U, 0x2dU, 0xebU, 0x33U, 0xa0U, 0xf4U,
    0xa1U, 0x39U, 0x45U, 0xd8U, 0x98U, 0xc2U, 0x96U, 0x4fU, 0xe3U, 0x42U, 0xe2U, 0xfeU, 0x1aU,
    0x7fU, 0x9bU, 0x8eU, 0xe7U, 0xebU, 0x4aU, 0x7cU, 0x0fU, 0x9eU, 0x16U, 0x2bU, 0xceU, 0x33U,
    0x57U, 0x6bU, 0x31U, 0x5eU, 0xceU, 0xcbU, 0xb6U, 0x40U, 0x68U, 0x37U, 0xbfU, 0x51U, 0xf5U};

static const char reaffirm_hex[] =
    "d2845826a20126045820a9f300eb5960e89133af7362011a1e26f0e2ea2e36dc402a04af6c192b891a8ca"
    "058a4a801010268726561666669726d036772656c656173650401055820c37431962240c2ed07c58bf6a5"
    "fca705f136e96b583e0258afc22d8d8f912b890600075820a9f300eb5960e89133af7362011a1e26f0e2"
    "ea2e36dc402a04af6c192b891a8c085841047cf27b188d034f7e8a52380304b51ac3c08969e277f21b35"
    "a60b48fc4766997807775510db8ed040293d9ac69f7430dbba7dade63ce982299e04b79d227873d15840"
    "e4b9558e8ee21dd53b9083da44b2339c54324ba012ec4929d55cf79123423498548983ed03b98beb335e"
    "418dd4ba47fee352caab3a8c72cdde61982b3664da81";

typedef struct {
    uint8_t records[COMPANION_U5_COTA_TRUST_SLOT_COUNT][COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    bool fail_read;
    bool fail_erase;
    bool fail_program;
    bool corrupt_program;
    size_t partial_program_bytes;
    unsigned erase_count[COMPANION_U5_COTA_TRUST_SLOT_COUNT];
    unsigned program_count[COMPANION_U5_COTA_TRUST_SLOT_COUNT];
} mock_storage_t;

static bool mock_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    mock_storage_t *mock = (mock_storage_t *)context;
    if (mock == NULL || mock->fail_read || slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT ||
        size != COMPANION_U5_COTA_TRUST_RECORD_BYTES || record == NULL) {
        return false;
    }
    memcpy(record, mock->records[slot], size);
    return true;
}

static bool mock_erase(void *context, uint8_t slot) {
    mock_storage_t *mock = (mock_storage_t *)context;
    if (mock == NULL || mock->fail_erase || slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT) {
        return false;
    }
    memset(mock->records[slot], 0xff, sizeof(mock->records[slot]));
    ++mock->erase_count[slot];
    return true;
}

static bool mock_program(void *context, uint8_t slot, const uint8_t *record, size_t size) {
    mock_storage_t *mock = (mock_storage_t *)context;
    if (mock == NULL || mock->fail_program || slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT ||
        record == NULL || size != COMPANION_U5_COTA_TRUST_RECORD_BYTES) {
        return false;
    }
    const size_t copied = mock->partial_program_bytes == 0U ? size : mock->partial_program_bytes;
    memcpy(mock->records[slot], record, copied);
    if (mock->corrupt_program) {
        mock->records[slot][20U] ^= 1U;
    }
    ++mock->program_count[slot];
    return copied == size;
}

static void mock_init(mock_storage_t *mock) {
    memset(mock, 0, sizeof(*mock));
    memset(mock->records, 0xff, sizeof(mock->records));
}

static bool fill_key_id(companion_u5_cota_key_t *key) {
    struct tc_sha256_state_struct sha;
    if (key == NULL || tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, key->public_key, sizeof(key->public_key)) != TC_CRYPTO_SUCCESS ||
        tc_sha256_final(key->id, &sha) != TC_CRYPTO_SUCCESS) {
        return false;
    }
    key->id_bytes = 32U;
    key->enabled = true;
    return true;
}

static uint8_t hex_digit(char value) {
    if (value >= '0' && value <= '9') {
        return (uint8_t)(value - '0');
    }
    return (uint8_t)(value - 'a' + 10);
}

static size_t decode_reaffirm(uint8_t *output, size_t capacity) {
    const size_t hex_length = sizeof(reaffirm_hex) - 1U;
    if (output == NULL || (hex_length & 1U) != 0U || hex_length / 2U > capacity) {
        return 0U;
    }
    for (size_t index = 0U; index < hex_length / 2U; ++index) {
        output[index] = (uint8_t)((hex_digit(reaffirm_hex[index * 2U]) << 4U) |
                                  hex_digit(reaffirm_hex[index * 2U + 1U]));
    }
    return hex_length / 2U;
}

int main(void) {
    companion_u5_cota_trust_snapshot_t initial;
    companion_u5_cota_trust_snapshot_t successor;
    companion_u5_cota_trust_snapshot_t decoded;
    companion_u5_cota_trust_state_t state;
    companion_u5_cota_trust_state_t loaded;
    companion_u5_cota_trust_storage_t storage;
    mock_storage_t mock;
    uint8_t encoded[COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES];
    uint8_t record[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    uint8_t hash[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t capsule[COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES];
    uint8_t corrupted[COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES];
    size_t encoded_length = 0U;
    size_t capsule_length = decode_reaffirm(capsule, sizeof(capsule));
    uint32_t generation = 0U;

    memset(&initial, 0, sizeof(initial));
    memcpy(initial.environment, "development", sizeof("development"));
    initial.epoch = 0U;
    initial.keys[0].enabled = true;
    memcpy(initial.keys[0].public_key, key_a, sizeof(key_a));
    CHECK(fill_key_id(&initial.keys[0]));
    CHECK(companion_u5_cota_trust_snapshot_validate(&initial));
    CHECK(companion_u5_cota_trust_snapshot_encode(&initial, encoded, sizeof(encoded),
                                                  &encoded_length));
    CHECK(encoded_length <= COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES);
    CHECK(companion_u5_cota_trust_snapshot_decode(encoded, encoded_length, &decoded));
    CHECK(strcmp(decoded.environment, initial.environment) == 0 && decoded.epoch == 0U);
    CHECK(!companion_u5_cota_trust_snapshot_decode(encoded, encoded_length + 1U, &decoded));
    CHECK(companion_u5_cota_trust_snapshot_hash(&initial, hash));
    CHECK(companion_u5_cota_trust_record_encode(&initial, 1U, record, sizeof(record)));
    CHECK(companion_u5_cota_trust_record_decode(record, sizeof(record), &decoded, &generation));
    CHECK(generation == 1U && decoded.epoch == 0U);
    record[528U] ^= 1U;
    CHECK(!companion_u5_cota_trust_record_decode(record, sizeof(record), &decoded, &generation));

    memset(&successor, 0, sizeof(successor));
    successor = initial;
    successor.epoch = 1U;
    successor.keys[1].enabled = true;
    memcpy(successor.keys[1].public_key, key_b, sizeof(key_b));
    CHECK(fill_key_id(&successor.keys[1]));
    CHECK(companion_u5_cota_trust_snapshot_validate(&successor));

    mock_init(&mock);
    storage = (companion_u5_cota_trust_storage_t){
        .context = &mock, .read = mock_read, .erase = mock_erase, .program = mock_program};
    CHECK(!companion_u5_cota_trust_load(&storage, &loaded));
    CHECK(companion_u5_cota_trust_provision(&storage, &initial, &state));
    CHECK(state.slot == 0U && state.generation == 1U);
    CHECK(!companion_u5_cota_trust_provision(&storage, &successor, &loaded));
    CHECK(companion_u5_cota_trust_load(&storage, &loaded));
    CHECK(loaded.slot == 0U && loaded.snapshot.epoch == 0U);
    CHECK(companion_u5_cota_trust_snapshot_hash(&initial, hash));
    CHECK(companion_u5_cota_trust_commit_successor(&storage, &successor, hash, &state));
    CHECK(state.slot == 1U && state.generation == 2U && state.snapshot.epoch == 1U);
    CHECK(companion_u5_cota_trust_load(&storage, &loaded));
    CHECK(loaded.slot == 1U && loaded.snapshot.epoch == 1U);

    mock.fail_program = true;
    CHECK(!companion_u5_cota_trust_commit_successor(&storage, &initial, hash, &loaded));
    mock.fail_program = false;
    memset(mock.records[1], 0, sizeof(mock.records[1]));
    CHECK(companion_u5_cota_trust_load(&storage, &loaded));
    CHECK(loaded.slot == 0U && loaded.snapshot.epoch == 0U);

    CHECK(companion_u5_cota_trust_counter_admits(5U, 6U));
    CHECK(!companion_u5_cota_trust_counter_admits(5U, 5U));
    CHECK(!companion_u5_cota_trust_counter_admits(UINT32_MAX, UINT32_MAX));

    companion_u5_cota_trust_snapshot_t release0 = initial;
    companion_u5_cota_trust_snapshot_t release1;
    companion_u5_cota_trust_snapshot_t verified;
    bool already_applied = true;
    memset(&release0, 0, sizeof(release0));
    memcpy(release0.environment, "release", sizeof("release"));
    release0.keys[0].enabled = true;
    memcpy(release0.keys[0].public_key, key_a, sizeof(key_a));
    CHECK(fill_key_id(&release0.keys[0]));
    release1 = release0;
    release1.epoch = 1U;
    CHECK(capsule_length != 0U &&
          companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &release0, &verified,
                                                  &already_applied));
    CHECK(!already_applied && verified.epoch == 1U &&
          memcmp(verified.keys, release0.keys, sizeof(release0.keys)) == 0);
    CHECK(companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &release1, &verified,
                                                  &already_applied));
    CHECK(already_applied && verified.epoch == 1U);
    for (size_t index = 0U; index < capsule_length; ++index) {
        memcpy(corrupted, capsule, capsule_length);
        corrupted[index] ^= 1U;
        already_applied = false;
        CHECK(!companion_u5_cota_trust_verify_reaffirm(corrupted, capsule_length, &release0,
                                                       &verified, &already_applied));
    }
    companion_u5_cota_trust_snapshot_t wrong = release0;
    memcpy(wrong.environment, "development", sizeof("development"));
    CHECK(!companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &wrong, &verified,
                                                   &already_applied));
    wrong = release0;
    wrong.epoch = 2U;
    CHECK(!companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &wrong, &verified,
                                                   &already_applied));
    wrong = release0;
    wrong.keys[0].public_key[1] ^= 1U;
    CHECK(!companion_u5_cota_trust_verify_reaffirm(capsule, capsule_length, &wrong, &verified,
                                                   &already_applied));

    mock_init(&mock);
    storage = (companion_u5_cota_trust_storage_t){
        .context = &mock, .read = mock_read, .erase = mock_erase, .program = mock_program};
    CHECK(companion_u5_cota_trust_provision(&storage, &release0, &state));
    const unsigned writes_before_reaffirm =
        mock.erase_count[0] + mock.erase_count[1] + mock.program_count[0] + mock.program_count[1];
    CHECK(companion_u5_cota_trust_commit_reaffirm(&storage, capsule, capsule_length, &state,
                                                  &already_applied));
    CHECK(!already_applied && state.slot == 1U && state.generation == 2U &&
          state.snapshot.epoch == 1U &&
          memcmp(state.snapshot.keys, release0.keys, sizeof(release0.keys)) == 0);
    const unsigned writes_after_reaffirm =
        mock.erase_count[0] + mock.erase_count[1] + mock.program_count[0] + mock.program_count[1];
    CHECK(writes_after_reaffirm == writes_before_reaffirm + 2U);
    CHECK(companion_u5_cota_trust_commit_reaffirm(&storage, capsule, capsule_length, &state,
                                                  &already_applied));
    CHECK(already_applied && state.slot == 1U && state.snapshot.epoch == 1U);
    CHECK(mock.erase_count[0] + mock.erase_count[1] + mock.program_count[0] +
              mock.program_count[1] ==
          writes_after_reaffirm);
    memcpy(corrupted, capsule, capsule_length);
    corrupted[capsule_length - 1U] ^= 1U;
    CHECK(!companion_u5_cota_trust_commit_reaffirm(&storage, corrupted, capsule_length, &state,
                                                   &already_applied));
    for (size_t partial = COMPANION_U5_OTA_FLASH_PROGRAM_BYTES;
         partial < COMPANION_U5_COTA_TRUST_RECORD_BYTES;
         partial += COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) {
        mock_init(&mock);
        CHECK(companion_u5_cota_trust_provision(&storage, &release0, &state));
        mock.partial_program_bytes = partial;
        CHECK(!companion_u5_cota_trust_commit_reaffirm(&storage, capsule, capsule_length, &state,
                                                       &already_applied));
        CHECK(companion_u5_cota_trust_load(&storage, &loaded) && loaded.slot == 0U &&
              loaded.snapshot.epoch == 0U);
        mock.partial_program_bytes = 0U;
        CHECK(companion_u5_cota_trust_commit_reaffirm(&storage, capsule, capsule_length, &state,
                                                      &already_applied));
        CHECK(!already_applied && state.slot == 1U && state.snapshot.epoch == 1U);
    }
    puts("U5 COTA trust policy: PASS");
    return 0;
}
