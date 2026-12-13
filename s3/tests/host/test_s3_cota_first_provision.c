#include "cota_first_provision.h"
#include "cota_release_root.h"
#include "cota_trust.h"
#include "cota_trust_nvs.h"
#include "s3_cota_floor_nvs.h"
#include "s3_cota_floor_journal.h"
#include "esp_ota_ops.h"
#include "esp_image_format.h"
#include "esp_flash_encrypt.h"
#include "nvs_flash.h"

#include <stdio.h>
#include <windows.h>
#include <bcrypt.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures, writes, commits, security_calls;
static unsigned fail_write, fail_commit, lose_security;
static bool security_enabled = true, internal_stack = true, release_mode = true;
static bool image_valid = true, keys_valid = true, mount_valid = true;
static bool read_error, corrupt_readback;
static esp_partition_t running = {
    .type = ESP_PARTITION_TYPE_APP, .address = 0x410000U, .size = 0x500000U};
static esp_partition_t boot = {
    .type = ESP_PARTITION_TYPE_APP, .address = 0x410000U, .size = 0x500000U};
static esp_partition_t key_partition = {.type = ESP_PARTITION_TYPE_DATA, .encrypted = true};
static esp_app_desc_t description = {
    .magic_word = ESP_APP_DESC_MAGIC_WORD, .secure_version = 2U, .version = "3526398"};
static esp_ota_img_states_t image_state = ESP_OTA_IMG_VALID;
static const char *const names[] = {"cota_trust",    "cota_admit", "cota_floor", "joint_ota",
                                    "cota_decision", "cota_boot",  "cota_health"};
static const char *const keys[][2] = {{"policy0", "policy1"},     {"binding0", "binding1"},
                                      {"floor0", "floor1"},       {"journal0", "journal1"},
                                      {"decision0", "decision1"}, {"boot0", "boot1"},
                                      {"baseline0", "baseline1"}};
typedef struct {
    uint8_t bytes[2048];
    size_t length;
} blob_t;
static blob_t records[7][2];
static bool opened[7], writable[7], namespaces[7];

#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value);                                    \
        }                                                                                          \
    } while (0)

bool esp_ptr_internal(const void *ptr) { return ptr != NULL && internal_stack; }
bool esp_secure_boot_enabled(void) {
    ++security_calls;
    return security_enabled && (lose_security == 0U || security_calls < lose_security);
}
bool esp_flash_encryption_enabled(void) { return security_enabled; }
int esp_get_flash_encryption_mode(void) { return release_mode ? ESP_FLASH_ENC_MODE_RELEASE : 0; }
const esp_partition_t *esp_ota_get_running_partition(void) { return &running; }
const esp_partition_t *esp_ota_get_boot_partition(void) { return &boot; }
esp_err_t esp_ota_get_partition_description(const esp_partition_t *part, esp_app_desc_t *desc) {
    CHECK(part == &running);
    *desc = description;
    return ESP_OK;
}
esp_err_t esp_ota_get_state_partition(const esp_partition_t *part, esp_ota_img_states_t *state) {
    CHECK(part == &running);
    *state = image_state;
    return ESP_OK;
}
esp_err_t esp_image_verify(int mode, const esp_partition_pos_t *pos,
                           esp_image_metadata_t *metadata) {
    CHECK(mode == ESP_IMAGE_VERIFY_SILENT && pos->offset == running.address &&
          pos->size == running.size && metadata != NULL);
    return image_valid ? ESP_OK : ESP_ERR_FAIL;
}
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype,
                                                const char *label) {
    CHECK(type == ESP_PARTITION_TYPE_DATA && subtype == ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS &&
          strcmp(label, "nvs_keys") == 0);
    return &key_partition;
}
esp_err_t nvs_flash_read_security_cfg(const esp_partition_t *part, nvs_sec_cfg_t *cfg) {
    CHECK(part == &key_partition);
    memset(cfg, 0x33, sizeof(*cfg));
    return keys_valid ? ESP_OK : ESP_ERR_FAIL;
}
esp_err_t nvs_flash_secure_init(nvs_sec_cfg_t *cfg) {
    CHECK(cfg->keys[0] == 0x33U);
    return mount_valid ? ESP_OK : ESP_ERR_FAIL;
}
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle) {
    for (unsigned i = 0U; i < 7U; ++i) {
        if (strcmp(name, names[i]) == 0) {
            CHECK(!opened[i]);
            if (!namespaces[i] && mode == NVS_READONLY) {
                return ESP_ERR_NVS_NOT_FOUND;
            }
            namespaces[i] = true;
            opened[i] = true;
            writable[i] = mode == NVS_READWRITE;
            *handle = i + 1U;
            return ESP_OK;
        }
    }
    return ESP_ERR_FAIL;
}
void nvs_close(nvs_handle_t handle) {
    CHECK(opened[handle - 1U]);
    opened[handle - 1U] = false;
}
static blob_t *find(nvs_handle_t handle, const char *key) {
    CHECK(handle > 0U && handle <= 7U && opened[handle - 1U]);
    for (unsigned slot = 0U; slot < 2U; ++slot) {
        if (strcmp(key, keys[handle - 1U][slot]) == 0) {
            return &records[handle - 1U][slot];
        }
    }
    return NULL;
}
esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out, size_t *bytes) {
    blob_t *blob = find(handle, key);
    if (read_error || blob == NULL) {
        return ESP_ERR_FAIL;
    }
    if (blob->length == 0U) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (out != NULL) {
        if (*bytes < blob->length) {
            *bytes = blob->length;
            return ESP_ERR_FAIL;
        }
        memcpy(out, blob->bytes, blob->length);
        if (corrupt_readback && writes != 0U) {
            ((uint8_t *)out)[0] ^= 1U;
        }
    }
    *bytes = blob->length;
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *in, size_t bytes) {
    blob_t *blob = find(handle, key);
    CHECK(handle <= 3U && writable[handle - 1U] && blob != NULL && blob->length == 0U);
    ++writes;
    /* Simulate an uncertain SDK result that can already be durable. */
    memcpy(blob->bytes, in, bytes);
    blob->length = bytes;
    return writes == fail_write ? ESP_ERR_FAIL : ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle) {
    CHECK(handle <= 3U && writable[handle - 1U]);
    ++commits;
    return commits == fail_commit ? ESP_ERR_FAIL : ESP_OK;
}

/* Windows SHA-256 verifies real policy/key digests. Signature/SDK boundaries
 * remain mocked; these tests do not prove native or physical acceptance. */
int mbedtls_sha256(const uint8_t *in, size_t bytes, uint8_t out[32], int is224) {
    if (in == NULL || bytes == 0U || bytes > UINT32_MAX || is224 != 0) {
        return -1;
    }
    BCRYPT_ALG_HANDLE algorithm;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) {
        return -1;
    }
    BCRYPT_HASH_HANDLE hash = NULL;
    const bool ok = BCryptCreateHash(algorithm, &hash, NULL, 0U, NULL, 0U, 0U) >= 0 &&
                    BCryptHashData(hash, (PUCHAR)in, (ULONG)bytes, 0U) >= 0 &&
                    BCryptFinishHash(hash, out, 32U, 0U) >= 0;
    if (hash != NULL) {
        CHECK(BCryptDestroyHash(hash) >= 0);
    }
    CHECK(BCryptCloseAlgorithmProvider(algorithm, 0U) >= 0);
    return ok ? 0 : -1;
}
bool companion_cota_public_key_valid(const uint8_t *key, size_t bytes) {
    return bytes == 65U && key != NULL && key[0] == 4U;
}
bool companion_cota_verify_es256(const uint8_t *key, size_t key_bytes, const uint8_t *digest,
                                 size_t digest_bytes, const uint8_t *sig, size_t sig_bytes) {
    (void)key;
    (void)key_bytes;
    (void)digest;
    (void)digest_bytes;
    (void)sig;
    (void)sig_bytes;
    return false;
}

static bool reject_rotation(void *context, const companion_cota_trust_status_t *before,
                            const companion_cota_trust_status_t *after) {
    (void)context;
    (void)before;
    (void)after;
    return false;
}
static void verify_records(void) {
    companion_cota_trust_t trust;
    CHECK(records[0][0].length == records[0][1].length);
    CHECK(memcmp(records[0][0].bytes, records[0][1].bytes, records[0][0].length) == 0);
    CHECK(memcmp(records[0][0].bytes, "CTP1", 4U) == 0);
    CHECK(
        companion_cota_trust_decode(records[0][0].bytes + 20U, records[0][0].length - 24U, &trust));
    CHECK(trust.epoch == 1U && strcmp(trust.environment, "release") == 0);
    CHECK(trust.keys[0].enabled && !trust.keys[1].enabled &&
          memcmp(trust.keys[0].public_key, companion_cota_release_public_key, 65U) == 0);
    CHECK(records[1][0].length == 771U && records[1][1].length == 771U &&
          memcmp(records[1][0].bytes, records[1][1].bytes, 771U) == 0 &&
          memcmp(records[1][0].bytes, "CAB1", 4U) == 0);
    for (unsigned i = 4U; i < 767U; ++i) {
        CHECK(records[1][0].bytes[i] == 0U);
    }
    companion_s3_cota_floor_record_t floor;
    CHECK(records[2][0].length == 60U && records[2][1].length == 60U);
    CHECK(companion_s3_cota_floor_record_decode(records[2][0].bytes, &floor));
    CHECK(floor.floor == description.secure_version && floor.generation == 1U);
    CHECK(memcmp(records[2][0].bytes, records[2][1].bytes, 60U) == 0);
    companion_cota_trust_nvs_t trust_store = {0};
    companion_cota_trust_status_t trust_status;
    companion_s3_cota_floor_nvs_t floor_store = {0};
    companion_s3_cota_floor_snapshot_t floor_status;
    CHECK(companion_cota_trust_nvs_open(&trust_store, "release", reject_rotation, NULL));
    CHECK(companion_cota_trust_nvs_status(&trust_store, &trust_status));
    CHECK(trust_status.phase == COMPANION_COTA_TRUST_IDLE && trust_status.policy_epoch == 1U &&
          trust_status.generation == 0U);
    const unsigned written = writes;
    CHECK(companion_cota_trust_nvs_readback(&trust_store, &trust_status));
    for (unsigned slot = 0U; slot < 2U; ++slot) {
        records[0][slot].bytes[0] ^= 1U;
        CHECK(companion_cota_trust_nvs_status(&trust_store, &trust_status));
        CHECK(!companion_cota_trust_nvs_readback(&trust_store, &trust_status));
        records[0][slot].bytes[0] ^= 1U;
    }
    read_error = true;
    CHECK(!companion_cota_trust_nvs_readback(&trust_store, &trust_status));
    read_error = false;
    CHECK(companion_cota_trust_nvs_readback(&trust_store, &trust_status) && writes == written);
    companion_cota_trust_nvs_close(&trust_store);
    CHECK(companion_s3_cota_floor_nvs_open(&floor_store));
    CHECK(companion_s3_cota_floor_nvs_snapshot(&floor_store, &floor_status));
    CHECK(floor_status.record.floor == description.secure_version &&
          floor_status.record.generation == 1U);
    companion_s3_cota_floor_nvs_close(&floor_store);
    for (unsigned i = 0U; i < 7U; ++i) {
        CHECK(!opened[i]);
    }
}

int main(int argc, char **argv) {
    const char *scenario = argc >= 2 ? argv[1] : "success";
    companion_cota_provision_result_t expected = COMPANION_COTA_PROVISION_READY;
    if (strcmp(scenario, "security") == 0) {
        security_enabled = false;
        expected = COMPANION_COTA_PROVISION_SECURITY_REJECTED;
    }
    if (strcmp(scenario, "stack") == 0) {
        internal_stack = false;
        expected = COMPANION_COTA_PROVISION_SECURITY_REJECTED;
    }
    if (strcmp(scenario, "mode") == 0) {
        release_mode = false;
        expected = COMPANION_COTA_PROVISION_SECURITY_REJECTED;
    }
    if (strcmp(scenario, "signature") == 0) {
        image_valid = false;
        expected = COMPANION_COTA_PROVISION_SOURCE_REJECTED;
    }
    if (strcmp(scenario, "dirty") == 0) {
        strcpy(description.version, "source-dirty");
        expected = COMPANION_COTA_PROVISION_SOURCE_REJECTED;
    }
    if (strcmp(scenario, "counter") == 0) {
        description.secure_version = 0U;
        expected = COMPANION_COTA_PROVISION_SOURCE_REJECTED;
    }
    if (strcmp(scenario, "trial") == 0) {
        image_state = ESP_OTA_IMG_PENDING_VERIFY;
        expected = COMPANION_COTA_PROVISION_SOURCE_REJECTED;
    }
    if (strcmp(scenario, "boot") == 0) {
        boot.address++;
        expected = COMPANION_COTA_PROVISION_SOURCE_REJECTED;
    }
    if (strcmp(scenario, "keys") == 0) {
        keys_valid = false;
        expected = COMPANION_COTA_PROVISION_STORAGE_REJECTED;
    }
    if (strcmp(scenario, "unencrypted") == 0) {
        key_partition.encrypted = false;
        expected = COMPANION_COTA_PROVISION_STORAGE_REJECTED;
    }
    if (strcmp(scenario, "mount") == 0) {
        mount_valid = false;
        expected = COMPANION_COTA_PROVISION_STORAGE_REJECTED;
    }
    if (strcmp(scenario, "read") == 0) {
        namespaces[0] = true;
        read_error = true;
        expected = COMPANION_COTA_PROVISION_HISTORY_REJECTED;
    }
    if (strncmp(scenario, "conflict", 8U) == 0) {
        const unsigned index = (unsigned)atoi(scenario + 8U);
        CHECK(index < 14U);
        namespaces[index / 2U] = true;
        records[index / 2U][index % 2U].length = 1U;
        records[index / 2U][index % 2U].bytes[0] = 0x55U;
        expected = COMPANION_COTA_PROVISION_HISTORY_REJECTED;
    }
    if (strncmp(scenario, "write", 5U) == 0) {
        fail_write = (unsigned)atoi(scenario + 5U);
        expected = COMPANION_COTA_PROVISION_WRITE_UNCERTAIN;
    }
    if (strncmp(scenario, "commit", 6U) == 0) {
        fail_commit = (unsigned)atoi(scenario + 6U);
        expected = COMPANION_COTA_PROVISION_WRITE_UNCERTAIN;
    }
    if (strcmp(scenario, "readback") == 0) {
        corrupt_readback = true;
        expected = COMPANION_COTA_PROVISION_WRITE_UNCERTAIN;
    }
    if (strcmp(scenario, "lost-security") == 0) {
        lose_security = 3U;
        expected = COMPANION_COTA_PROVISION_WRITE_UNCERTAIN;
    }
    unsigned expected_writes = 6U;
    if (strncmp(scenario, "resume", 6U) == 0 || strcmp(scenario, "idempotent") == 0) {
        FILE *file = argc == 3 ? fopen(argv[2], "rb") : NULL;
        CHECK(file != NULL);
        if (file == NULL) {
            return 1;
        }
        CHECK(fread(records, sizeof(records), 1U, file) == 1U);
        CHECK(fclose(file) == 0);
        for (unsigned i = 0U; i < 3U; ++i) {
            namespaces[i] = true;
        }
        const unsigned retained =
            strcmp(scenario, "idempotent") == 0 ? 6U : (unsigned)atoi(scenario + 6U);
        CHECK(retained <= 6U);
        for (unsigned i = retained; i < 6U; ++i) {
            records[i / 2U][i % 2U].length = 0U;
        }
        expected_writes = 6U - retained;
    }
    const companion_cota_provision_status_t status = companion_cota_first_provision_run();
    CHECK(status.result == expected);
    if (expected == COMPANION_COTA_PROVISION_READY) {
        CHECK(status.source_counter == 2U && status.policy_epoch == 1U);
        CHECK(writes == expected_writes && commits == expected_writes &&
              status.records_written == expected_writes);
        verify_records();
        if (strcmp(scenario, "seed") == 0) {
            FILE *file = argc == 3 ? fopen(argv[2], "wb") : NULL;
            CHECK(file != NULL);
            if (file == NULL) {
                return 1;
            }
            CHECK(fwrite(records, sizeof(records), 1U, file) == 1U);
            CHECK(fclose(file) == 0);
        }
    } else if (expected != COMPANION_COTA_PROVISION_WRITE_UNCERTAIN) {
        CHECK(writes == 0U && commits == 0U);
    }
    const unsigned before = writes;
    CHECK(companion_cota_first_provision_run().result == COMPANION_COTA_PROVISION_WRITE_UNCERTAIN);
    CHECK(writes == before);
    printf("%s: %s checks=%u failures=%u writes=%u\n", failures ? "FAIL" : "PASS", scenario, checks,
           failures, writes);
    return failures != 0U;
}
