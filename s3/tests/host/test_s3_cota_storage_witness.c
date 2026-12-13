#include "test_sdk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <bcrypt.h>

#include "../../target/cota_storage_witness.c"

static unsigned cases, checks, failures, reads, fail_read, drift_read, emitted, delays;
static unsigned crypto_calls, fail_crypto, size_calls, fail_size, security_calls, fail_security;
static uint32_t flash_size;
static bool internal, sb, fe;
static uint8_t flash[0x1000000], coverage[0x1000];
static BCRYPT_ALG_HANDLE md5_alg, sha_alg;
static companion_cota_nvs_preserve_status_t keys;
static const struct {
    const char *name;
    uint32_t start, bytes;
} expected[] = {{"bootloader", 0, 32768},
                {"partition-table", 32768, 4096},
                {"nvs", 36864, 16384},
                {"otadata", 53248, 8192},
                {"phy-init", 61440, 4096},
                {"model", 65536, 4194304},
                {"ota0-full", 4259840, 5242880},
                {"ota1-full", 9502720, 5242880},
                {"filesystems", 14745600, 2027520},
                {"ota1-descriptor", 9502720, 4096}};

#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d case %u: %s\n", __LINE__, cases, #value);                     \
        }                                                                                          \
    } while (0)

static bool crypto_ok(void) { return ++crypto_calls != fail_crypto; }
esp_err_t esp_flash_get_size(esp_flash_t *chip, uint32_t *bytes) {
    CHECK(chip == NULL);
    *bytes = flash_size;
    return ++size_calls == fail_size ? ESP_FAIL : ESP_OK;
}
esp_err_t esp_flash_read(esp_flash_t *chip, void *buffer, uint32_t address, uint32_t bytes) {
    CHECK(chip == NULL && bytes > 0U && bytes <= 1024U);
    CHECK(address < 0xfff000U && bytes <= 0xfff000U - address);
    if (++reads == fail_read) {
        return ESP_FAIL;
    }
    memcpy(buffer, flash + address, bytes);
    if (reads == drift_read) {
        ((uint8_t *)buffer)[0] ^= 0x80U;
    }
    return ESP_OK;
}
bool esp_ptr_internal(const void *p) {
    CHECK(p != NULL);
    return ++security_calls != fail_security && internal;
}
bool esp_secure_boot_enabled(void) { return sb; }
bool esp_flash_encryption_enabled(void) { return fe; }
void vTaskDelay(unsigned ticks) {
    CHECK(ticks == 1U);
    ++delays;
}
void mbedtls_md5_init(mbedtls_md5_context *c) { c->handle = NULL; }
void mbedtls_sha256_init(mbedtls_sha256_context *c) { c->handle = NULL; }
void mbedtls_md5_free(mbedtls_md5_context *c) {
    if (c->handle != NULL) {
        CHECK(BCryptDestroyHash(c->handle) == 0);
        c->handle = NULL;
    }
}
void mbedtls_sha256_free(mbedtls_sha256_context *c) {
    if (c->handle != NULL) {
        CHECK(BCryptDestroyHash(c->handle) == 0);
        c->handle = NULL;
    }
}
int mbedtls_md5_starts(mbedtls_md5_context *c) {
    return crypto_ok() ? (int)BCryptCreateHash(md5_alg, &c->handle, NULL, 0, NULL, 0, 0) : -1;
}
int mbedtls_sha256_starts(mbedtls_sha256_context *c, int is224) {
    CHECK(is224 == 0);
    return crypto_ok() ? (int)BCryptCreateHash(sha_alg, &c->handle, NULL, 0, NULL, 0, 0) : -1;
}
int mbedtls_md5_update(mbedtls_md5_context *c, const uint8_t *data, size_t bytes) {
    return crypto_ok() ? (int)BCryptHashData(c->handle, (PUCHAR)data, (ULONG)bytes, 0) : -1;
}
int mbedtls_sha256_update(mbedtls_sha256_context *c, const uint8_t *data, size_t bytes) {
    return crypto_ok() ? (int)BCryptHashData(c->handle, (PUCHAR)data, (ULONG)bytes, 0) : -1;
}
int mbedtls_md5_finish(mbedtls_md5_context *c, uint8_t *out) {
    return crypto_ok() ? (int)BCryptFinishHash(c->handle, out, 16, 0) : -1;
}
int mbedtls_sha256_finish(mbedtls_sha256_context *c, uint8_t *out) {
    return crypto_ok() ? (int)BCryptFinishHash(c->handle, out, 32, 0) : -1;
}
static void emit(const companion_cota_storage_range_t *r, void *context) {
    CHECK(context == &keys && emitted < 10U);
    if (emitted >= 10U) {
        return;
    }
    CHECK(strcmp(r->name, expected[emitted].name) == 0);
    CHECK(r->address == expected[emitted].start && r->bytes == expected[emitted].bytes);
    uint8_t digest[32];
    for (unsigned algorithm = 0U; algorithm < 2U; ++algorithm) {
        BCRYPT_HASH_HANDLE hash = NULL;
        const ULONG bytes = algorithm == 0U ? 16U : 32U;
        CHECK(BCryptCreateHash(algorithm == 0U ? md5_alg : sha_alg, &hash, NULL, 0, NULL, 0, 0) ==
              0);
        CHECK(BCryptHashData(hash, flash + r->address, r->bytes, 0) == 0);
        CHECK(BCryptFinishHash(hash, digest, bytes, 0) == 0);
        CHECK(BCryptDestroyHash(hash) == 0);
        CHECK(memcmp(digest, algorithm == 0U ? r->md5 : r->sha256, bytes) == 0);
    }
    for (size_t i = 0U; i < sizeof(io); ++i) {
        CHECK(io[i] == 0U);
    }
    for (uint32_t i = r->address / 4096U; i < (r->address + r->bytes) / 4096U; ++i) {
        ++coverage[i];
    }
    ++emitted;
}
static void fixture(void) {
    ++cases;
    reads = fail_read = drift_read = emitted = delays = 0U;
    crypto_calls = fail_crypto = size_calls = fail_size = security_calls = fail_security = 0U;
    flash_size = sizeof(flash);
    internal = true;
    sb = fe = false;
    keys = (companion_cota_nvs_preserve_status_t){
        .result = COMPANION_COTA_NVS_READY, .source_counter = 2, .nvs_unchanged = true};
    memset(coverage, 0, sizeof(coverage));
}
static void expect(companion_cota_storage_result_t result) {
    const companion_cota_storage_status_t s =
        companion_cota_storage_witness_run(&keys, emit, &keys);
    CHECK(s.result == result && s.ranges == emitted);
    CHECK(s.covered_bytes == (result == COMPANION_COTA_STORAGE_READY ? 0xfff000U : 0U));
    for (size_t i = 0U; i < sizeof(io); ++i) {
        CHECK(io[i] == 0U);
    }
}
int main(void) {
    CHECK(BCryptOpenAlgorithmProvider(&md5_alg, BCRYPT_MD5_ALGORITHM, NULL, 0) == 0);
    CHECK(BCryptOpenAlgorithmProvider(&sha_alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0);
    for (size_t i = 0U; i < sizeof(flash); ++i) {
        flash[i] = (uint8_t)((i * 13U) ^ (i >> 9U) ^ (i >> 17U));
    }
    fixture();
    expect(COMPANION_COTA_STORAGE_READY);
    CHECK(emitted == 10U && reads == 32768U && delays > 0U);
    for (size_t i = 0U; i < 4095U; ++i) {
        CHECK(coverage[i] == (i == 2320U ? 2U : 1U));
    }
    CHECK(coverage[4095] == 0U);
    for (unsigned gate = 0U; gate < 5U; ++gate) {
        fixture();
        if (gate == 0U) {
            keys.result = COMPANION_COTA_NVS_STORAGE_REJECTED;
        } else if (gate == 1U) {
            keys.writes = 1U;
        } else if (gate == 2U) {
            keys.nvs_unchanged = false;
        } else if (gate == 3U) {
            keys.source_counter = 0U;
        } else {
            CHECK(companion_cota_storage_witness_run(NULL, emit, &keys).result ==
                  COMPANION_COTA_STORAGE_GATE_REJECTED);
            CHECK(companion_cota_storage_witness_run(&keys, NULL, &keys).result ==
                  COMPANION_COTA_STORAGE_GATE_REJECTED);
            continue;
        }
        expect(COMPANION_COTA_STORAGE_GATE_REJECTED);
        CHECK(reads == 0U);
    }
    for (unsigned mode = 0U; mode < 3U; ++mode) {
        fixture();
        internal = mode != 0U;
        sb = mode == 1U;
        fe = mode == 2U;
        expect(COMPANION_COTA_STORAGE_SECURITY_REJECTED);
        CHECK(reads == 0U);
    }
    fixture();
    flash_size -= 1U;
    expect(COMPANION_COTA_STORAGE_GEOMETRY_REJECTED);
    fixture();
    fail_size = 1U;
    expect(COMPANION_COTA_STORAGE_GEOMETRY_REJECTED);
    unsigned before = 0U;
    for (unsigned range = 0U; range < 10U; ++range) {
        const unsigned chunks = expected[range].bytes / 1024U;
        const unsigned boundaries[] = {before + 1U, before + chunks, before + chunks + 1U,
                                       before + 2U * chunks};
        for (unsigned j = 0U; j < 4U; ++j) {
            fixture();
            fail_read = boundaries[j];
            expect(COMPANION_COTA_STORAGE_READ_REJECTED);
            CHECK(emitted == range);
        }
        fixture();
        drift_read = before + chunks + 1U;
        expect(COMPANION_COTA_STORAGE_UNSTABLE);
        CHECK(emitted == range);
        before += 2U * chunks;
    }
    const unsigned hash_boundaries[] = {1, 2, 3, 4, 65, 66, 67, 68, 69, 70, 133, 134, 135, 136};
    for (size_t i = 0U; i < sizeof(hash_boundaries) / sizeof(hash_boundaries[0]); ++i) {
        fixture();
        fail_crypto = hash_boundaries[i];
        expect(COMPANION_COTA_STORAGE_READ_REJECTED);
        CHECK(emitted == 0U);
    }
    fixture();
    fail_security = 11U;
    expect(COMPANION_COTA_STORAGE_SECURITY_REJECTED);
    fixture();
    fail_size = 2U;
    expect(COMPANION_COTA_STORAGE_GEOMETRY_REJECTED);
    /* Even a corrupted internal descriptor must not read a key or overflow. */
    const companion_cota_storage_range_t bad[] = {{.address = 0xffffffffU, .bytes = 1024},
                                                  {.address = 0xffe000, .bytes = 8192},
                                                  {.address = 0, .bytes = 0},
                                                  {.address = 1, .bytes = 0xffffffffU}};
    for (size_t i = 0U; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        fixture();
        companion_cota_storage_range_t r = bad[i];
        CHECK(!digest(&r) && reads == 0U);
    }
    CHECK(BCryptCloseAlgorithmProvider(md5_alg, 0) == 0);
    CHECK(BCryptCloseAlgorithmProvider(sha_alg, 0) == 0);
    printf(
        "%s: storage witness %u scenarios, %u checks, %u failures; CNG reference, keys excluded\n",
        failures == 0U ? "PASS" : "FAIL", cases, checks, failures);
    return failures == 0U ? EXIT_SUCCESS : EXIT_FAILURE;
}
