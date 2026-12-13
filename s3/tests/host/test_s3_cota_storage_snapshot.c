#include "test_sdk.h"
#include "mbedtls/base64.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/gcm.h"
#include "mbedtls/hkdf.h"
#include "mbedtls/sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <bcrypt.h>

static unsigned checks, cases, failed, crypto_calls, fail_crypto;
static int test_sha(const uint8_t *data, size_t bytes, uint8_t *out, int is224) {
    return ++crypto_calls == fail_crypto ? -1 : mbedtls_sha256(data, bytes, out, is224);
}
static int test_hkdf(const mbedtls_md_info_t *md, const uint8_t *salt, size_t salt_bytes,
                     const uint8_t *secret, size_t secret_bytes, const uint8_t *info,
                     size_t info_bytes, uint8_t *key, size_t key_bytes) {
    return ++crypto_calls == fail_crypto ? -1
                                         : mbedtls_hkdf(md, salt, salt_bytes, secret, secret_bytes,
                                                        info, info_bytes, key, key_bytes);
}
static int test_setkey(mbedtls_gcm_context *ctx, mbedtls_cipher_id_t id, const uint8_t *key,
                       unsigned bits) {
    return ++crypto_calls == fail_crypto ? -1 : mbedtls_gcm_setkey(ctx, id, key, bits);
}
static int test_encrypt(mbedtls_gcm_context *ctx, int mode, size_t bytes, const uint8_t *nonce,
                        size_t nonce_bytes, const uint8_t *aad, size_t aad_bytes,
                        const uint8_t *input, uint8_t *output, size_t tag_bytes, uint8_t *tag) {
    return ++crypto_calls == fail_crypto
               ? -1
               : mbedtls_gcm_crypt_and_tag(ctx, mode, bytes, nonce, nonce_bytes, aad, aad_bytes,
                                           input, output, tag_bytes, tag);
}
#define mbedtls_sha256 test_sha
#define mbedtls_hkdf test_hkdf
#define mbedtls_gcm_setkey test_setkey
#define mbedtls_gcm_crypt_and_tag test_encrypt
#include "../../target/cota_storage_snapshot.c"
#undef mbedtls_sha256
#undef mbedtls_hkdf
#undef mbedtls_gcm_setkey
#undef mbedtls_gcm_crypt_and_tag

#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            fprintf(stderr, "FAIL line %u: %s\n", (unsigned)__LINE__, #value);                     \
            ++failed;                                                                              \
        }                                                                                          \
    } while (0)

static unsigned reads, fail_read, drift_read, sends, fail_send, enabled, disabled, random_calls;
static unsigned size_calls, fail_size, security_calls, fail_security;
static uint32_t flash_size;
static bool sb, fe, internal, entropy_active, bad_mac;
static esp_app_desc_t app;
static companion_cota_nvs_preserve_status_t keys;
static companion_cota_storage_status_t storage;
static FILE *transport;
static uint8_t coverage[4096];

static void reset(void) {
    ++cases;
    reads = fail_read = drift_read = sends = fail_send = enabled = disabled = random_calls = 0U;
    crypto_calls = fail_crypto = size_calls = fail_size = security_calls = fail_security = 0U;
    flash_size = 0x1000000;
    sb = fe = entropy_active = bad_mac = false;
    internal = true;
    app = (esp_app_desc_t){.secure_version = 2, .version = "test123"};
    keys = (companion_cota_nvs_preserve_status_t){
        .result = COMPANION_COTA_NVS_READY, .source_counter = 2, .nvs_unchanged = true};
    storage = (companion_cota_storage_status_t){
        .result = COMPANION_COTA_STORAGE_READY, .ranges = 10, .covered_bytes = 0xfff000};
    memset(coverage, 0, sizeof(coverage));
    transport = NULL;
}

esp_err_t esp_flash_get_size(esp_flash_t *chip, uint32_t *bytes) {
    CHECK(chip == NULL);
    *bytes = flash_size;
    return ++size_calls == fail_size ? ESP_FAIL : ESP_OK;
}
esp_err_t esp_flash_read(esp_flash_t *chip, void *output, uint32_t address, uint32_t bytes) {
    CHECK(!entropy_active && chip == NULL && bytes == 4096U && address % 4096U == 0U &&
          address <= 0x1000000U - bytes);
    ++reads;
    if (reads == fail_read) {
        return ESP_FAIL;
    }
    ++coverage[address / 4096U];
    for (uint32_t i = 0U; i < bytes; ++i) {
        ((uint8_t *)output)[i] = (uint8_t)(((address + i) * 37U) ^ ((address + i) >> 13U));
    }
    if (reads == drift_read) {
        ((uint8_t *)output)[19] ^= 1U;
    }
    return ESP_OK;
}
bool esp_ptr_internal(const void *ptr) {
    CHECK(ptr != NULL);
    return internal;
}
bool esp_secure_boot_enabled(void) {
    ++security_calls;
    return sb || security_calls == fail_security;
}
bool esp_flash_encryption_enabled(void) { return fe; }
void vTaskDelay(unsigned ticks) { CHECK(!entropy_active && ticks == 1U); }
void bootloader_random_enable(void) {
    CHECK(!entropy_active);
    entropy_active = true;
    ++enabled;
}
void bootloader_random_disable(void) {
    CHECK(entropy_active);
    entropy_active = false;
    ++disabled;
}
void esp_fill_random(void *out, size_t bytes) {
    CHECK(entropy_active);
    ++random_calls;
    if (BCryptGenRandom(NULL, out, (ULONG)bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        abort();
    }
}
const esp_app_desc_t *esp_app_get_description(void) { return &app; }
esp_err_t esp_read_mac(uint8_t *out, int type) {
    CHECK(type == ESP_MAC_BASE);
    const uint8_t mac[] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    memcpy(out, mac, sizeof(mac));
    return bad_mac ? ESP_FAIL : ESP_OK;
}

static bool emit(bool header_record, const uint8_t *wire, size_t bytes, void *ctx) {
    CHECK(!entropy_active && ctx == NULL &&
          (header_record ? bytes == 192U : (bytes == 4128U || bytes == 32U)));
    ++sends;
    if (sends == fail_send) {
        return false;
    }
    if (transport != NULL) {
        unsigned char encoded[5505];
        size_t length = 0U;
        CHECK(mbedtls_base64_encode(encoded, sizeof(encoded), &length, wire, bytes) == 0);
        fprintf(transport, "COTASNAP %c %.*s\n", header_record ? 'H' : 'F', (int)length, encoded);
    }
    return true;
}

static companion_cota_snapshot_status_t run(void) {
    companion_cota_snapshot_status_t status =
        companion_cota_storage_snapshot_run(&keys, &storage, emit, NULL);
    CHECK(!entropy_active && enabled == disabled);
    for (size_t i = 0U; i < sizeof(plaintext); ++i) {
        CHECK(plaintext[i] == 0U);
    }
    for (size_t i = 0U; i < sizeof(frame); ++i) {
        CHECK(frame[i] == 0U);
    }
    return status;
}

int main(int argc, char **argv) {
    reset();
    if (argc == 2) {
        transport = fopen(argv[1], "wb");
        CHECK(transport != NULL);
    }
    companion_cota_snapshot_status_t result = run();
    CHECK(result.result == COMPANION_COTA_SNAPSHOT_READY && result.frames == 4096U &&
          result.covered_bytes == 0x1000000U && reads == 8192U && sends == 4098U);
    CHECK(enabled == 1U && random_calls > 2U);
    for (size_t i = 0U; i < sizeof(coverage); ++i) {
        CHECK(coverage[i] == 2U);
    }
    if (transport != NULL) {
        CHECK(fclose(transport) == 0);
    }
    for (unsigned i = 0U; i < 5U; ++i) {
        reset();
        switch (i) {
        case 0:
            keys.writes = 1;
            break;
        case 1:
            keys.nvs_unchanged = false;
            break;
        case 2:
            keys.source_counter = 0;
            break;
        case 3:
            storage.ranges = 9;
            break;
        default:
            storage.covered_bytes = 0x1000000;
            break;
        }
        CHECK(run().result == COMPANION_COTA_SNAPSHOT_GATE_REJECTED && reads == 0U && sends == 0U);
    }
    for (unsigned i = 0U; i < 3U; ++i) {
        reset();
        if (i == 0) {
            sb = true;
        } else if (i == 1) {
            fe = true;
        } else {
            internal = false;
        }
        CHECK(run().result == COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED && reads == 0U);
    }
    reset();
    flash_size = 0x800000;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_GEOMETRY_REJECTED && sends == 0U);
    reset();
    fail_size = 1;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_GEOMETRY_REJECTED);
    reset();
    bad_mac = true;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED && sends == 0U);
    reset();
    app.secure_version = 3;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED && enabled == 0U);
    reset();
    memset(app.version, 'x', sizeof(app.version));
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED);
    for (unsigned i = 1U; i <= 5U; ++i) {
        reset();
        fail_crypto = i;
        CHECK(run().result == COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED);
    }
    for (unsigned i = 1U; i <= 2U; ++i) {
        reset();
        fail_read = i;
        CHECK(run().result == COMPANION_COTA_SNAPSHOT_READ_REJECTED && sends == 1U);
    }
    reset();
    drift_read = 2;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_UNSTABLE && sends == 1U);
    for (unsigned i = 1U; i <= 2U; ++i) {
        reset();
        fail_send = i;
        CHECK(run().result == COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED);
    }
    reset();
    fail_security = 2;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED && reads == 0U);
    reset();
    drift_read = 8192; /* Final protected-key block must be read twice as well. */
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_UNSTABLE && sends == 4096U);
    reset();
    fail_security = 4098;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_SECURITY_REJECTED && sends == 4097U);
    reset();
    fail_size = 2;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_GEOMETRY_REJECTED && sends == 4097U);
    reset();
    fail_crypto = 4101; /* Four setup operations, then 4096 frames, then EOF. */
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_CRYPTO_REJECTED && sends == 4097U);
    reset();
    fail_send = 4098;
    CHECK(run().result == COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED && sends == 4098U);
    printf("snapshot: %u scenarios, %u checks, %u failures; real SDK Mbed TLS\n", cases, checks,
           failed);
    return failed == 0U ? EXIT_SUCCESS : EXIT_FAILURE;
}
