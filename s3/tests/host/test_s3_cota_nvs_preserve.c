#include "test_sdk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <bcrypt.h>

/* Reset only the once-per-boot guard to model a fresh boot. All persistent
 * bytes survive fault/restart scenarios; the production function is unchanged. */
#include "../../target/cota_nvs_preserve.c"

static unsigned checks, cases, failures, raw_reads, write_calls, security_calls, source_calls;
static unsigned fail_raw_read, fail_security_call, fail_source_call, hash_operation, fail_hash;
static bool internal_stack, secure_boot, encryption, have_running, have_boot;
static bool have_nvs, have_keys, have_scheme, desc_error, state_error, derive_error;
static bool sdk_read_error, sdk_read_mismatch, corrupt_write, change_nvs, conflict_before_write;
static int key_purpose, write_prefix;
static uint8_t nvs_bytes[0x4000], original_nvs[0x4000], key_bytes[0x1000], golden[68];
static esp_partition_t app, boot, nvs, keys;
static esp_app_desc_t description;
static esp_ota_img_states_t image_state;
static nvs_sec_cfg_t derived;
static nvs_sec_config_hmac_t hmac;
static nvs_sec_scheme_t scheme;

#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #value);                     \
        }                                                                                          \
    } while (0)

bool esp_ptr_internal(const void *p) {
    ++security_calls;
    return p != NULL && internal_stack && security_calls != fail_security_call;
}
bool esp_secure_boot_enabled(void) { return secure_boot; }
bool esp_flash_encryption_enabled(void) { return encryption; }
int esp_efuse_get_key_purpose(int block) {
    CHECK(block == EFUSE_BLK_KEY0);
    return key_purpose;
}
const esp_partition_t *esp_ota_get_running_partition(void) {
    ++source_calls;
    return have_running && source_calls != fail_source_call ? &app : NULL;
}
const esp_partition_t *esp_ota_get_boot_partition(void) { return have_boot ? &boot : NULL; }
esp_err_t esp_ota_get_partition_description(const esp_partition_t *p, esp_app_desc_t *d) {
    CHECK(p == &app);
    *d = description;
    return desc_error ? ESP_FAIL : ESP_OK;
}
esp_err_t esp_ota_get_state_partition(const esp_partition_t *p, esp_ota_img_states_t *s) {
    CHECK(p == &app);
    *s = image_state;
    return state_error ? ESP_FAIL : ESP_OK;
}
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype,
                                                const char *label) {
    CHECK(type == ESP_PARTITION_TYPE_DATA);
    if (subtype == ESP_PARTITION_SUBTYPE_DATA_NVS && strcmp(label, "nvs") == 0) {
        return have_nvs ? &nvs : NULL;
    }
    CHECK(subtype == ESP_PARTITION_SUBTYPE_DATA_NVS_KEYS && strcmp(label, "nvs_keys") == 0);
    return have_keys ? &keys : NULL;
}
esp_err_t esp_partition_read_raw(const esp_partition_t *p, size_t offset, void *out,
                                 size_t length) {
    ++raw_reads;
    CHECK(p == &nvs || p == &keys);
    CHECK(offset <= p->size && length <= p->size - offset);
    if (raw_reads == fail_raw_read) {
        return ESP_FAIL;
    }
    if (conflict_before_write && raw_reads == 81U) {
        key_bytes[0] = 0U;
    }
    memcpy(out, (p == &nvs ? nvs_bytes : key_bytes) + offset, length);
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p, size_t offset, const void *data,
                              size_t length) {
    ++write_calls;
    CHECK(p == &keys && offset == 0U && length == 68U);
    CHECK(memcmp(data, golden, 68U) == 0);
    const size_t programmed = write_prefix < 0 ? length : (size_t)write_prefix;
    for (size_t i = 0U; i < programmed; ++i) {
        key_bytes[i] &= ((const uint8_t *)data)[i];
    }
    if (corrupt_write) {
        key_bytes[4095] = 0U;
    }
    if (change_nvs) {
        nvs_bytes[301] ^= 0x80U;
    }
    return write_prefix < 0 ? ESP_OK : ESP_FAIL;
}
nvs_sec_scheme_t *nvs_flash_get_default_security_scheme(void) {
    return have_scheme ? &scheme : NULL;
}
esp_err_t nvs_flash_read_security_cfg_v2(nvs_sec_scheme_t *s, nvs_sec_cfg_t *cfg) {
    CHECK(s == &scheme);
    *cfg = derived;
    return derive_error ? ESP_FAIL : ESP_OK;
}
/* Independent SDK record decoder: CRC must agree with the fixed external
 * golden vector, and altered readback is exposed to the production comparison. */
esp_err_t nvs_flash_read_security_cfg(const esp_partition_t *p, nvs_sec_cfg_t *cfg) {
    CHECK(p == &keys);
    if (sdk_read_error) {
        return ESP_FAIL;
    }
    uint32_t crc = esp_rom_crc32_le(0xffffffffU, key_bytes, 32U);
    crc = esp_rom_crc32_le(crc, key_bytes + 32U, 32U);
    const uint32_t stored = (uint32_t)key_bytes[64] | (uint32_t)key_bytes[65] << 8U |
                            (uint32_t)key_bytes[66] << 16U | (uint32_t)key_bytes[67] << 24U;
    if (crc != stored) {
        return ESP_FAIL;
    }
    memcpy(cfg->eky, key_bytes, 32U);
    memcpy(cfg->tky, key_bytes + 32U, 32U);
    if (sdk_read_mismatch) {
        cfg->tky[9] ^= 1U;
    }
    return ESP_OK;
}
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *data, uint32_t length) {
    crc = ~crc;
    for (uint32_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? 0xedb88320U : 0U);
        }
    }
    return ~crc;
}
void mbedtls_sha256_init(mbedtls_sha256_context *ctx) { memset(ctx, 0, sizeof(*ctx)); }
void mbedtls_sha256_free(mbedtls_sha256_context *ctx) { memset(ctx, 0, sizeof(*ctx)); }
int mbedtls_sha256_starts(mbedtls_sha256_context *ctx, int is224) {
    CHECK(is224 == 0);
    ctx->used = 0U;
    return ++hash_operation == fail_hash ? -1 : 0;
}
int mbedtls_sha256_update(mbedtls_sha256_context *ctx, const uint8_t *data, size_t length) {
    CHECK(length <= sizeof(ctx->data) - ctx->used);
    memcpy(ctx->data + ctx->used, data, length);
    ctx->used += length;
    return ++hash_operation == fail_hash ? -1 : 0;
}
int mbedtls_sha256_finish(mbedtls_sha256_context *ctx, uint8_t *digest) {
    if (++hash_operation == fail_hash) {
        return -1;
    }
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    NTSTATUS result = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    if (result >= 0) {
        result = BCryptCreateHash(algorithm, &hash, NULL, 0U, NULL, 0U, 0U);
    }
    if (result >= 0) {
        result = BCryptHashData(hash, ctx->data, (ULONG)ctx->used, 0U);
    }
    if (result >= 0) {
        result = BCryptFinishHash(hash, digest, 32U, 0U);
    }
    if (hash != NULL) {
        (void)BCryptDestroyHash(hash);
    }
    if (algorithm != NULL) {
        (void)BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    CHECK(result >= 0);
    return result >= 0 ? 0 : -1;
}

static void fresh_boot(void) {
    attempted = false;
    raw_reads = write_calls = security_calls = source_calls = hash_operation = 0U;
}
static void fixture(void) {
    ++cases;
    fresh_boot();
    fail_raw_read = fail_security_call = fail_source_call = fail_hash = 0U;
    internal_stack = have_running = have_boot = have_nvs = have_keys = have_scheme = true;
    secure_boot = encryption = desc_error = state_error = derive_error = false;
    sdk_read_error = sdk_read_mismatch = corrupt_write = change_nvs = conflict_before_write = false;
    key_purpose = ESP_EFUSE_KEY_PURPOSE_HMAC_UP;
    write_prefix = -1;
    app =
        (esp_partition_t){.type = ESP_PARTITION_TYPE_APP, .address = 0x410000U, .size = 0x500000U};
    boot = app;
    nvs = (esp_partition_t){.type = ESP_PARTITION_TYPE_DATA, .address = 0x9000U, .size = 0x4000U};
    keys =
        (esp_partition_t){.type = ESP_PARTITION_TYPE_DATA, .address = 0xfff000U, .size = 0x1000U};
    description = (esp_app_desc_t){
        .magic_word = ESP_APP_DESC_MAGIC_WORD, .secure_version = 2U, .version = "012abcd"};
    image_state = ESP_OTA_IMG_VALID;
    hmac.hmac_key_id = HMAC_KEY0;
    scheme = (nvs_sec_scheme_t){.scheme_id = NVS_SEC_SCHEME_HMAC, .scheme_data = &hmac};
    for (size_t i = 0U; i < sizeof(nvs_bytes); ++i) {
        nvs_bytes[i] = (uint8_t)(i * 13U + 7U);
    }
    memcpy(original_nvs, nvs_bytes, sizeof(nvs_bytes));
    memset(key_bytes, 0xff, sizeof(key_bytes));
    for (size_t i = 0U; i < NVS_KEY_SIZE; ++i) {
        derived.eky[i] = golden[i] = (uint8_t)(i * 3U + 1U);
        derived.tky[i] = golden[32U + i] = (uint8_t)(i * 5U + 128U);
    }
    /* zlib.crc32(eky || tky, 0xffffffff), calculated outside this implementation. */
    golden[64] = 0xbbU;
    golden[65] = 0xd6U;
    golden[66] = 0xc7U;
    golden[67] = 0x08U;
}
static void expect(companion_cota_nvs_preserve_result_t result, unsigned writes) {
    const companion_cota_nvs_preserve_status_t status = companion_cota_nvs_preserve_run();
    CHECK(status.result == result && status.writes == writes && write_calls == writes);
    if (!change_nvs) {
        CHECK(memcmp(nvs_bytes, original_nvs, sizeof(nvs_bytes)) == 0);
    }
    if (result == COMPANION_COTA_NVS_READY) {
        CHECK(status.nvs_unchanged && status.source_counter == 2U);
        CHECK(memcmp(key_bytes, golden, sizeof(golden)) == 0);
        for (size_t i = sizeof(golden); i < sizeof(key_bytes); ++i) {
            CHECK(key_bytes[i] == 0xffU);
        }
    }
}
#define REJECT(setup, result)                                                                      \
    do {                                                                                           \
        fixture();                                                                                 \
        setup;                                                                                     \
        expect(result, 0U);                                                                        \
    } while (0)

int main(void) {
    fixture();
    CHECK(esp_rom_crc32_le(0xffffffffU, golden, 64U) == 0x08c7d6bbU);
    expect(COMPANION_COTA_NVS_READY, 1U);
    const unsigned reads = raw_reads;
    const companion_cota_nvs_preserve_status_t twice = companion_cota_nvs_preserve_run();
    CHECK(twice.result == COMPANION_COTA_NVS_WRITE_UNCERTAIN && twice.writes == 0U);
    CHECK(raw_reads == reads && write_calls == 1U);
    fresh_boot();
    expect(COMPANION_COTA_NVS_READY, 0U);
    fixture();
    app.address = boot.address = 0x910000U;
    image_state = ESP_OTA_IMG_UNDEFINED;
    expect(COMPANION_COTA_NVS_READY, 1U);

    /* Every byte boundary and every partial-bit boundary, then actual SDK
     * write errors at every prefix followed by a reboot using persistent bytes. */
    for (size_t prefix = 0U; prefix <= sizeof(golden); ++prefix) {
        fixture();
        memcpy(key_bytes, golden, prefix);
        expect(COMPANION_COTA_NVS_READY, prefix == sizeof(golden) ? 0U : 1U);
        fixture();
        write_prefix = (int)prefix;
        expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 1U);
        CHECK(memcmp(key_bytes, golden, prefix) == 0);
        fresh_boot();
        write_prefix = -1;
        expect(COMPANION_COTA_NVS_READY, prefix == sizeof(golden) ? 0U : 1U);
    }
    for (size_t byte = 0U; byte < sizeof(golden); ++byte) {
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            fixture();
            memcpy(key_bytes, golden, byte);
            key_bytes[byte] = golden[byte] | (uint8_t)(0xffU << bit);
            expect(COMPANION_COTA_NVS_READY, 1U);
        }
        fixture();
        memcpy(key_bytes, golden, sizeof(golden));
        if (golden[byte] != 0U) {
            key_bytes[byte] &= (uint8_t)(golden[byte] - 1U);
            expect(COMPANION_COTA_NVS_CONFLICT_REJECTED, 0U);
        }
    }
    const unsigned tails[] = {68U, 79U, 255U, 256U, 4095U};
    for (size_t i = 0U; i < sizeof(tails) / sizeof(tails[0]); ++i) {
        REJECT(key_bytes[tails[i]] = 0xfeU, COMPANION_COTA_NVS_CONFLICT_REJECTED);
    }
    REJECT(memset(key_bytes, 0x55, 68U), COMPANION_COTA_NVS_CONFLICT_REJECTED);
    REJECT(internal_stack = false, COMPANION_COTA_NVS_SECURITY_REJECTED);
    REJECT(secure_boot = true, COMPANION_COTA_NVS_SECURITY_REJECTED);
    REJECT(encryption = true, COMPANION_COTA_NVS_SECURITY_REJECTED);
    REJECT(key_purpose = 4, COMPANION_COTA_NVS_SECURITY_REJECTED);
    REJECT(have_running = false, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(have_boot = false, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(app.type = ESP_PARTITION_TYPE_DATA, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(app.address = boot.address = 0x210000U, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(app.size -= 1U, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(boot.address = 0x910000U, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(desc_error = true, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(description.magic_word ^= 1U, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(description.secure_version = 0U, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(description.secure_version = 3U, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(description.version[0] = 0, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(memset(description.version, 'a', sizeof(description.version)),
           COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(strcpy(description.version, "012abcd-dirty"), COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(state_error = true, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(image_state = ESP_OTA_IMG_PENDING_VERIFY, COMPANION_COTA_NVS_SOURCE_REJECTED);
    REJECT(have_nvs = false, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(have_keys = false, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(nvs.address += 1U, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(nvs.size -= 1U, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(keys.address += 1U, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(keys.size -= 1U, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(nvs.encrypted = true, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(keys.encrypted = true, COMPANION_COTA_NVS_STORAGE_REJECTED);
    REJECT(have_scheme = false, COMPANION_COTA_NVS_KEY_REJECTED);
    REJECT(scheme.scheme_id = 7, COMPANION_COTA_NVS_KEY_REJECTED);
    REJECT(scheme.scheme_data = NULL, COMPANION_COTA_NVS_KEY_REJECTED);
    REJECT(hmac.hmac_key_id = 1, COMPANION_COTA_NVS_KEY_REJECTED);
    REJECT(derive_error = true, COMPANION_COTA_NVS_KEY_REJECTED);
    REJECT(conflict_before_write = true, COMPANION_COTA_NVS_WRITE_UNCERTAIN);
    REJECT(fail_security_call = 2U, COMPANION_COTA_NVS_WRITE_UNCERTAIN);
    REJECT(fail_source_call = 2U, COMPANION_COTA_NVS_WRITE_UNCERTAIN);

    const unsigned boundaries[] = {1U, 16U, 17U, 80U, 81U, 96U, 97U, 112U, 113U, 176U};
    for (size_t i = 0U; i < sizeof(boundaries) / sizeof(boundaries[0]); ++i) {
        fixture();
        fail_raw_read = boundaries[i];
        const companion_cota_nvs_preserve_result_t result =
            fail_raw_read <= 16U   ? COMPANION_COTA_NVS_CONFLICT_REJECTED
            : fail_raw_read <= 80U ? COMPANION_COTA_NVS_STORAGE_REJECTED
                                   : COMPANION_COTA_NVS_WRITE_UNCERTAIN;
        expect(result, fail_raw_read <= 96U ? 0U : 1U);
    }
    const unsigned hash_failures[] = {1U, 2U, 65U, 66U, 67U, 68U, 132U};
    for (size_t i = 0U; i < sizeof(hash_failures) / sizeof(hash_failures[0]); ++i) {
        fixture();
        fail_hash = hash_failures[i];
        expect(fail_hash <= 66U ? COMPANION_COTA_NVS_STORAGE_REJECTED
                                : COMPANION_COTA_NVS_WRITE_UNCERTAIN,
               fail_hash <= 66U ? 0U : 1U);
    }
    fixture();
    corrupt_write = true;
    expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 1U);
    fixture();
    sdk_read_error = true;
    expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 1U);
    fixture();
    sdk_read_mismatch = true;
    expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 1U);
    fixture();
    change_nvs = true;
    expect(COMPANION_COTA_NVS_CHANGED, 1U);
    fixture();
    fail_security_call = 3U;
    expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 1U);
    fixture();
    fail_source_call = 3U;
    expect(COMPANION_COTA_NVS_WRITE_UNCERTAIN, 1U);
    printf("%s: NVS preservation %u scenarios, %u checks, %u failures; SDK model only\n",
           failures == 0U ? "PASS" : "FAIL", cases, checks, failures);
    return failures == 0U ? EXIT_SUCCESS : EXIT_FAILURE;
}
