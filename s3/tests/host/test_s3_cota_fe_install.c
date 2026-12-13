#include "test_sdk.h"
#include "esp_efuse.h"
#include "mbedtls/base64.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/gcm.h"
#include "mbedtls/hkdf.h"
#include "mbedtls/sha256.h"
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <bcrypt.h>

static unsigned crypto_calls, fail_crypto;
static bool crypto_failed(void) { return ++crypto_calls == fail_crypto; }
static int test_setup(mbedtls_ecdh_context *ctx, mbedtls_ecp_group_id id) {
    return crypto_failed() ? -1 : mbedtls_ecdh_setup(ctx, id);
}
static int test_public(mbedtls_ecdh_context *ctx, size_t *written, unsigned char *out, size_t bytes,
                       int (*random)(void *, unsigned char *, size_t), void *arg) {
    return crypto_failed() ? -1 : mbedtls_ecdh_make_public(ctx, written, out, bytes, random, arg);
}
static int test_peer(mbedtls_ecdh_context *ctx, const unsigned char *peer, size_t bytes) {
    return crypto_failed() ? -1 : mbedtls_ecdh_read_public(ctx, peer, bytes);
}
static int test_secret(mbedtls_ecdh_context *ctx, size_t *written, unsigned char *out, size_t bytes,
                       int (*random)(void *, unsigned char *, size_t), void *arg) {
    return crypto_failed() ? -1 : mbedtls_ecdh_calc_secret(ctx, written, out, bytes, random, arg);
}
static int test_sha(const unsigned char *data, size_t bytes, unsigned char *out, int is224) {
    return crypto_failed() ? -1 : mbedtls_sha256(data, bytes, out, is224);
}
static int test_hkdf(const mbedtls_md_info_t *md, const unsigned char *salt, size_t salt_bytes,
                     const unsigned char *secret, size_t secret_bytes, const unsigned char *info,
                     size_t info_bytes, unsigned char *key, size_t key_bytes) {
    return crypto_failed() ? -1
                           : mbedtls_hkdf(md, salt, salt_bytes, secret, secret_bytes, info,
                                          info_bytes, key, key_bytes);
}
static int test_setkey(mbedtls_gcm_context *ctx, mbedtls_cipher_id_t id, const unsigned char *key,
                       unsigned bits) {
    return crypto_failed() ? -1 : mbedtls_gcm_setkey(ctx, id, key, bits);
}
static int test_decrypt(mbedtls_gcm_context *ctx, size_t bytes, const unsigned char *iv,
                        size_t iv_bytes, const unsigned char *aad, size_t aad_bytes,
                        const unsigned char *tag, size_t tag_bytes, const unsigned char *input,
                        unsigned char *output) {
    return crypto_failed() ? -1
                           : mbedtls_gcm_auth_decrypt(ctx, bytes, iv, iv_bytes, aad, aad_bytes, tag,
                                                      tag_bytes, input, output);
}
#define mbedtls_ecdh_setup test_setup
#define mbedtls_ecdh_make_public test_public
#define mbedtls_ecdh_read_public test_peer
#define mbedtls_ecdh_calc_secret test_secret
#define mbedtls_sha256 test_sha
#define mbedtls_hkdf test_hkdf
#define mbedtls_gcm_setkey test_setkey
#define mbedtls_gcm_auth_decrypt test_decrypt
#include "../../target/cota_fe_install.c"
#undef mbedtls_ecdh_setup
#undef mbedtls_ecdh_make_public
#undef mbedtls_ecdh_read_public
#undef mbedtls_ecdh_calc_secret
#undef mbedtls_sha256
#undef mbedtls_hkdf
#undef mbedtls_gcm_setkey
#undef mbedtls_gcm_auth_decrypt

static bool sb, fe, internal = true, occupied, mac_fail, size_fail, bad_key0;
static bool emit_fail, receive_fail, drift, write_fail, protections_fail, entropy_active;
static unsigned enabled, disabled, writes, stub_errors, key0_missing, key1_missing;
static size_t crypt_count;
static unsigned crypt_reads;
static bool crypt_read_fail, crypt_read_drift;
static uint32_t flash_size = 0x1000000U;
static esp_efuse_purpose_t purposes[6] = {ESP_EFUSE_KEY_PURPOSE_HMAC_UP};
static esp_app_desc_t app = {.secure_version = 2U, .version = "1234567"};
const esp_efuse_desc_t *ESP_EFUSE_SPI_BOOT_CRYPT_CNT[] = {NULL};

bool esp_secure_boot_enabled(void) { return sb; }
bool esp_flash_encryption_enabled(void) { return fe; }
bool esp_ptr_internal(const void *p) { return p != NULL && internal; }
esp_err_t esp_flash_get_size(esp_flash_t *flash, uint32_t *bytes) {
    (void)flash;
    *bytes = flash_size;
    return size_fail ? ESP_FAIL : ESP_OK;
}
esp_err_t esp_efuse_read_field_cnt(const esp_efuse_desc_t *field[], size_t *count) {
    ++crypt_reads;
    if (field != ESP_EFUSE_SPI_BOOT_CRYPT_CNT || count == NULL) {
        ++stub_errors;
        return ESP_FAIL;
    }
    if (crypt_read_fail || (crypt_read_drift && crypt_reads > 1U)) {
        return ESP_FAIL;
    }
    *count = crypt_count;
    return ESP_OK;
}
esp_efuse_purpose_t esp_efuse_get_key_purpose(esp_efuse_block_t block) {
    return block == EFUSE_BLK_KEY0 && bad_key0 ? ESP_EFUSE_KEY_PURPOSE_USER
                                               : purposes[block - EFUSE_BLK_KEY0];
}
static bool protected(esp_efuse_block_t block, unsigned bit) {
    if (block == EFUSE_BLK_KEY0) {
        return (key0_missing & bit) == 0U;
    }
    return block == EFUSE_BLK_KEY1 && writes != 0U && !protections_fail &&
           (key1_missing & bit) == 0U;
}
bool esp_efuse_get_key_dis_read(esp_efuse_block_t block) { return protected(block, 1U); }
bool esp_efuse_get_key_dis_write(esp_efuse_block_t block) { return protected(block, 2U); }
bool esp_efuse_get_keypurpose_dis_write(esp_efuse_block_t block) { return protected(block, 4U); }
bool esp_efuse_key_block_unused(esp_efuse_block_t block) {
    return block == EFUSE_BLK_KEY1 && !occupied && writes == 0U &&
           purposes[1] == ESP_EFUSE_KEY_PURPOSE_USER;
}
esp_err_t esp_efuse_write_key(esp_efuse_block_t block, esp_efuse_purpose_t purpose,
                              const void *data, size_t bytes) {
    ++writes;
    const uint8_t *key = data;
    if (block != EFUSE_BLK_KEY1 || purpose != ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY ||
        bytes != 32U || writes != 1U || sb || fe || crypt_count != 0U ||
        purposes[0] != ESP_EFUSE_KEY_PURPOSE_HMAC_UP) {
        ++stub_errors;
    }
    for (size_t i = 0U; i < bytes; ++i) {
        if (key[i] != i + 1U) {
            ++stub_errors;
        }
    }
    purposes[1] = purpose;
    return write_fail ? ESP_FAIL : ESP_OK;
}
void bootloader_random_enable(void) {
    if (entropy_active) {
        ++stub_errors;
    }
    entropy_active = true;
    ++enabled;
}
void bootloader_random_disable(void) {
    if (!entropy_active) {
        ++stub_errors;
    }
    entropy_active = false;
    ++disabled;
}
void esp_fill_random(void *data, size_t bytes) {
    if (!entropy_active ||
        BCryptGenRandom(NULL, data, (ULONG)bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        ++stub_errors;
        memset(data, 0, bytes);
    }
}
const esp_app_desc_t *esp_app_get_description(void) {
    return app.secure_version == 0xffffffffU ? NULL : &app;
}
esp_err_t esp_read_mac(uint8_t *mac, int type) {
    static const uint8_t identity[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    if (type != ESP_MAC_BASE) {
        ++stub_errors;
    }
    memcpy(mac, identity, sizeof(identity));
    return mac_fail ? ESP_FAIL : ESP_OK;
}
static bool emit_hello(const uint8_t *hello, size_t bytes, void *context) {
    (void)context;
    if (emit_fail) {
        return false;
    }
    unsigned char encoded[313];
    size_t length = 0U;
    if (bytes != COMPANION_COTA_FE_HELLO_BYTES ||
        mbedtls_base64_encode(encoded, sizeof(encoded), &length, hello, bytes) != 0) {
        ++stub_errors;
        return false;
    }
    printf("H %.*s\n", (int)length, encoded);
    fflush(stdout);
    return true;
}
static bool receive_reply(uint8_t *reply, size_t bytes, void *context) {
    (void)context;
    if (drift) {
        occupied = true;
    }
    return !receive_fail && fread(reply, 1U, bytes, stdin) == bytes && fgetc(stdin) == EOF;
}

int main(int argc, char **argv) {
    companion_cota_nvs_preserve_status_t keys = {
        .result = COMPANION_COTA_NVS_READY, .source_counter = 2U, .nvs_unchanged = true};
    companion_cota_storage_status_t storage = {
        .result = COMPANION_COTA_STORAGE_READY, .ranges = 10U, .covered_bytes = 0xfff000U};
    bool null_keys = false, null_storage = false, null_emit = false, null_receive = false;
    _setmode(_fileno(stdin), _O_BINARY);
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "sb") == 0) {
            sb = true;
        } else if (strcmp(arg, "fe") == 0) {
            fe = true;
        } else if (strcmp(arg, "external") == 0) {
            internal = false;
        } else if (strcmp(arg, "crypt") == 0) {
            crypt_count = 2U;
        } else if (strcmp(arg, "crypt-read-fail") == 0) {
            crypt_read_fail = true;
        } else if (strcmp(arg, "crypt-read-drift") == 0) {
            crypt_read_drift = true;
        } else if (strcmp(arg, "occupied") == 0) {
            occupied = true;
        } else if (strcmp(arg, "key0") == 0) {
            bad_key0 = true;
        } else if (strcmp(arg, "key1-purpose") == 0) {
            purposes[1] = ESP_EFUSE_KEY_PURPOSE_HMAC_UP;
        } else if (strcmp(arg, "xts256a") == 0) {
            purposes[2] = ESP_EFUSE_KEY_PURPOSE_XTS_AES_256_KEY_1;
        } else if (strcmp(arg, "xts256b") == 0) {
            purposes[2] = ESP_EFUSE_KEY_PURPOSE_XTS_AES_256_KEY_2;
        } else if (strlen(arg) == 4U && strncmp(arg, "xts", 3) == 0 && arg[3] >= '1' &&
                   arg[3] <= '5') {
            purposes[arg[3] - '0'] = ESP_EFUSE_KEY_PURPOSE_XTS_AES_128_KEY;
        } else if (strncmp(arg, "key0-protection", 15) == 0) {
            key0_missing = (unsigned)atoi(arg + 15);
        } else if (strncmp(arg, "key1-protection", 15) == 0) {
            key1_missing = (unsigned)atoi(arg + 15);
        } else if (strcmp(arg, "size") == 0) {
            flash_size = 0x800000U;
        } else if (strcmp(arg, "size-fail") == 0) {
            size_fail = true;
        } else if (strcmp(arg, "mac-fail") == 0) {
            mac_fail = true;
        } else if (strcmp(arg, "emit-fail") == 0) {
            emit_fail = true;
        } else if (strcmp(arg, "receive-fail") == 0) {
            receive_fail = true;
        } else if (strcmp(arg, "drift") == 0) {
            drift = true;
        } else if (strcmp(arg, "write-fail") == 0) {
            write_fail = true;
        } else if (strcmp(arg, "protect-fail") == 0) {
            protections_fail = true;
        } else if (strcmp(arg, "keys") == 0) {
            keys.result = COMPANION_COTA_NVS_CHANGED;
        } else if (strcmp(arg, "writes") == 0) {
            keys.writes = 1U;
        } else if (strcmp(arg, "changed") == 0) {
            keys.nvs_unchanged = false;
        } else if (strcmp(arg, "counter0") == 0) {
            keys.source_counter = 0U;
        } else if (strcmp(arg, "storage") == 0) {
            storage.result = COMPANION_COTA_STORAGE_UNSTABLE;
        } else if (strcmp(arg, "ranges") == 0) {
            storage.ranges = 9U;
        } else if (strcmp(arg, "coverage") == 0) {
            storage.covered_bytes -= 0x1000U;
        } else if (strcmp(arg, "null-keys") == 0) {
            null_keys = true;
        } else if (strcmp(arg, "null-storage") == 0) {
            null_storage = true;
        } else if (strcmp(arg, "null-emit") == 0) {
            null_emit = true;
        } else if (strcmp(arg, "null-receive") == 0) {
            null_receive = true;
        } else if (strcmp(arg, "version-dirty") == 0) {
            strcpy(app.version, "1234567-dirty");
        } else if (strcmp(arg, "version-empty") == 0) {
            app.version[0] = 0;
        } else if (strcmp(arg, "version-long") == 0) {
            memset(app.version, 'a', sizeof(app.version));
        } else if (strcmp(arg, "app-null") == 0) {
            app.secure_version = 0xffffffffU;
        } else if (strcmp(arg, "counter-mismatch") == 0) {
            app.secure_version = 3U;
        } else if (strncmp(arg, "crypto", 6) == 0) {
            fail_crypto = (unsigned)atoi(arg + 6);
        } else {
            return 2;
        }
    }
    const companion_cota_fe_status_t status = companion_cota_fe_install_run(
        null_keys ? NULL : &keys, null_storage ? NULL : &storage, null_emit ? NULL : emit_hello,
        null_receive ? NULL : receive_reply, NULL);
    const companion_cota_fe_status_t repeated =
        companion_cota_fe_install_run(&keys, &storage, emit_hello, receive_reply, NULL);
    if (enabled != disabled || entropy_active || purposes[0] != ESP_EFUSE_KEY_PURPOSE_HMAC_UP) {
        ++stub_errors;
    }
    if (repeated.result != COMPANION_COTA_FE_GATE_REJECTED || repeated.write_attempts != 0U) {
        ++stub_errors;
    }
    printf("{\"result\":%u,\"write_attempts\":%u,\"writes\":%u,\"errors\":%u,\"entropy_enabled\":%"
           "u,\"entropy_disabled\":%u,\"crypt\":%zu,\"sb\":%u,\"fe\":%u}\n",
           (unsigned)status.result, status.write_attempts, writes, stub_errors, enabled, disabled,
           crypt_count, (unsigned)sb, (unsigned)fe);
    return stub_errors == 0U ? 0 : 1;
}
