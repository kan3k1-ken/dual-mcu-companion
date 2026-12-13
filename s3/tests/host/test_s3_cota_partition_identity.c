#include "cota_partition_identity.h"
#include "esp_flash_encrypt.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_secure_boot.h"
#include "mbedtls/sha256.h"

#include <windows.h>
#include <bcrypt.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BCRYPT_ALG_HANDLE algorithm;
    BCRYPT_HASH_HANDLE hash;
} host_sha_t;

_Static_assert(sizeof(host_sha_t) <= sizeof(mbedtls_sha256_context), "host SHA context bounds");

static uint8_t fixture[12288];
static const uint8_t *flash_bytes;
static size_t flash_size;
static esp_partition_t partition;
static const esp_partition_t *running;
static esp_image_metadata_t verified;
static bool secure_boot, encrypted, native_failure, read_failure;
static bool start_failure, update_failure, finish_failure, revoke_after_read;
static bool revoke_encryption_after_read;
static esp_flash_enc_mode_t encryption_mode;
static unsigned verify_calls, read_calls, active_hashes, cases;
static size_t read_bytes;

const esp_partition_t *esp_ota_get_running_partition(void) { return running; }

static host_sha_t host_sha_get(const mbedtls_sha256_context *context) {
    host_sha_t state;
    memcpy(&state, context, sizeof(state));
    return state;
}

static void host_sha_put(mbedtls_sha256_context *context, const host_sha_t *state) {
    memcpy(context, state, sizeof(*state));
}

void mbedtls_sha256_init(mbedtls_sha256_context *context) { memset(context, 0, sizeof(*context)); }

void mbedtls_sha256_free(mbedtls_sha256_context *context) {
    host_sha_t state = host_sha_get(context);
    if (state.hash != NULL) {
        assert(BCryptDestroyHash(state.hash) >= 0);
        assert(active_hashes != 0U);
        --active_hashes;
    }
    if (state.algorithm != NULL) {
        assert(BCryptCloseAlgorithmProvider(state.algorithm, 0) >= 0);
    }
    memset(context, 0, sizeof(*context));
}

int mbedtls_sha256_starts(mbedtls_sha256_context *context, int is224) {
    host_sha_t state = {0};
    if (start_failure || is224 != 0) {
        return -1;
    }
    if (BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) {
        return -1;
    }
    const NTSTATUS status = BCryptCreateHash(state.algorithm, &state.hash, NULL, 0, NULL, 0, 0);
    host_sha_put(context, &state);
    if (status < 0) {
        return -1;
    }
    ++active_hashes;
    return 0;
}

int mbedtls_sha256_update(mbedtls_sha256_context *context, const uint8_t *input, size_t bytes) {
    const host_sha_t state = host_sha_get(context);
    if (update_failure || bytes > UINT32_MAX || state.hash == NULL) {
        return -1;
    }
    return BCryptHashData(state.hash, (PUCHAR)input, (ULONG)bytes, 0) >= 0 ? 0 : -1;
}

int mbedtls_sha256_finish(mbedtls_sha256_context *context, uint8_t output[32]) {
    const host_sha_t state = host_sha_get(context);
    return !finish_failure && state.hash != NULL &&
                   BCryptFinishHash(state.hash, output, 32U, 0) >= 0
               ? 0
               : -1;
}

bool esp_secure_boot_enabled(void) {
    return secure_boot && !(revoke_after_read && read_bytes != 0U);
}

bool esp_flash_encryption_enabled(void) {
    return encrypted && !(revoke_encryption_after_read && read_bytes != 0U);
}

esp_flash_enc_mode_t esp_get_flash_encryption_mode(void) { return encryption_mode; }

esp_err_t esp_image_verify(esp_image_load_mode_t mode, const esp_partition_pos_t *position,
                           esp_image_metadata_t *metadata) {
    ++verify_calls;
    assert(mode == ESP_IMAGE_VERIFY_SILENT);
    assert(position->offset == partition.address && position->size == partition.size);
    if (native_failure) {
        return ESP_FAIL;
    }
    *metadata = verified;
    return ESP_OK;
}

esp_err_t esp_partition_read(const esp_partition_t *part, size_t offset, void *out, size_t bytes) {
    ++read_calls;
    assert(part == &partition && out != NULL);
    assert(offset == read_bytes && bytes != 0U && bytes <= 512U);
    assert(offset <= verified.image_len && bytes <= verified.image_len - offset);
    assert(offset <= flash_size && bytes <= flash_size - offset);
    if (read_failure && read_calls == 2U) {
        return ESP_FAIL;
    }
    memcpy(out, flash_bytes + offset, bytes);
    read_bytes += bytes;
    return ESP_OK;
}

static void defaults(void) {
    assert(active_hashes == 0U);
    for (size_t i = 0; i < sizeof(fixture); ++i) {
        fixture[i] = (uint8_t)(i * 13U + (i / 4096U) * 71U);
    }
    flash_bytes = fixture;
    flash_size = sizeof(fixture);
    running = NULL;
    partition = (esp_partition_t){.address = 0x410000U,
                                  .size = sizeof(fixture),
                                  .type = ESP_PARTITION_TYPE_APP,
                                  .subtype = ESP_PARTITION_SUBTYPE_APP_OTA_0};
    verified = (esp_image_metadata_t){
        .start_addr = partition.address,
        .image = {.magic = ESP_IMAGE_HEADER_MAGIC, .segment_count = 2U, .hash_appended = 1U},
        .image_len = 8192U,
    };
    memset(verified.image_digest, 0x39, sizeof(verified.image_digest));
    secure_boot = encrypted = true;
    encryption_mode = ESP_FLASH_ENC_MODE_RELEASE;
    native_failure = read_failure = start_failure = update_failure = finish_failure = false;
    revoke_after_read = false;
    revoke_encryption_after_read = false;
    verify_calls = read_calls = 0U;
    read_bytes = 0U;
}

static void expect_failure(const esp_partition_t *part, uint32_t expected) {
    uint8_t digest[32];
    uint32_t bytes = UINT32_MAX;
    memset(digest, 0xa5, sizeof(digest));
    assert(!companion_s3_cota_partition_identity(part, expected, digest, &bytes));
    assert(bytes == 0U && active_hashes == 0U);
    for (size_t i = 0; i < sizeof(digest); ++i) {
        assert(digest[i] == 0U);
    }
    ++cases;
}

#if !defined(COMPANION_COTA_IDENTITY_DEV_TEST) && !defined(COMPANION_COTA_IDENTITY_NO_VERIFY_TEST)
static void reference_hash(const uint8_t *input, size_t bytes, uint8_t output[32]) {
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    assert(mbedtls_sha256_starts(&context, 0) == 0);
    assert(mbedtls_sha256_update(&context, input, bytes) == 0);
    assert(mbedtls_sha256_finish(&context, output) == 0);
    mbedtls_sha256_free(&context);
}

static void expect_success(uint32_t expected) {
    uint8_t digest[32], reference[32], tail_hash[32];
    uint32_t bytes = 0U;
    reference_hash(flash_bytes, verified.image_len, reference);
    reference_hash(flash_bytes, flash_size, tail_hash);
    assert(companion_s3_cota_partition_identity(&partition, expected, digest, &bytes));
    assert(bytes == verified.image_len && read_bytes == verified.image_len);
    assert(verify_calls == 1U && read_calls == verified.image_len / 512U);
    assert(active_hashes == 0U && memcmp(digest, reference, 32U) == 0);
    assert(memcmp(digest, verified.image_digest, 32U) != 0);
    if (flash_size > verified.image_len) {
        assert(memcmp(digest, tail_hash, 32U) != 0);
    }
    ++cases;
}

static uint32_t le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8U | (uint32_t)bytes[2] << 16U |
           (uint32_t)bytes[3] << 24U;
}

static void running_slot_checks(void) {
    uint8_t first[32], digest[32];
    uint32_t bytes;
    defaults();
    running = &partition;
    expect_failure(running, 0U);
    assert(verify_calls == 0U);
    assert(companion_s3_cota_measure_running_image());
    assert(companion_s3_cota_partition_identity(running, 0U, first, &bytes) &&
           bytes == verified.image_len);
    expect_failure(running, bytes + 4096U);
    secure_boot = false;
    expect_failure(running, 0U);
    secure_boot = true;
    encrypted = false;
    expect_failure(running, 0U);
    encrypted = true;
    encryption_mode = ESP_FLASH_ENC_MODE_DEVELOPMENT;
    expect_failure(running, 0U);
    encryption_mode = ESP_FLASH_ENC_MODE_RELEASE;
    assert(companion_s3_cota_partition_identity(running, bytes, digest, NULL) &&
           memcmp(first, digest, sizeof(first)) == 0 && verify_calls == 1U);
    esp_partition_t other = partition;
    running = &other;
    expect_failure(running, 0U);
    assert(verify_calls == 1U);
    running = &partition;
    native_failure = true;
    assert(!companion_s3_cota_measure_running_image());
    expect_failure(running, 0U);
    assert(verify_calls == 2U);
    native_failure = false;
    read_bytes = 0U;
    fixture[5000] ^= 0x80U;
    assert(companion_s3_cota_measure_running_image());
    assert(companion_s3_cota_partition_identity(running, bytes, digest, NULL) &&
           memcmp(first, digest, sizeof(first)) != 0 && verify_calls == 3U);
    ++cases;
}

static void print_hash(const char *name, const uint8_t digest[32]) {
    printf("%s=", name);
    for (size_t i = 0; i < 32U; ++i) {
        printf("%02x", (unsigned)digest[i]);
    }
    printf("\n");
}

static void check_real_fixture(const char *path, const char *expected_hex) {
    FILE *stream = fopen(path, "rb");
    assert(stream != NULL && fseek(stream, 0, SEEK_END) == 0);
    const long length = ftell(stream);
    assert(length >= 8192L && length <= (long)COMPANION_S3_COTA_IDENTITY_MAX_BYTES &&
           length % 4096L == 0L && fseek(stream, 0, SEEK_SET) == 0);
    uint8_t *data = malloc((size_t)length);
    assert(data != NULL && fread(data, 1U, (size_t)length, stream) == (size_t)length);
    assert(fclose(stream) == 0);
    assert(data[0] == ESP_IMAGE_HEADER_MAGIC && data[1] != 0U && data[1] <= 16U && data[23] == 1U);
    size_t content_end = 24U;
    for (size_t i = 0; i < data[1]; ++i) {
        assert(content_end + 8U <= (size_t)length - 4096U);
        const uint32_t segment_bytes = le32(data + content_end + 4U);
        assert(segment_bytes <= (size_t)length - 4096U - content_end - 8U);
        content_end += 8U + segment_bytes;
    }
    content_end = (content_end + 16U) / 16U * 16U;
    assert(content_end + 32U <= (size_t)length - 4096U);
    uint8_t legacy[32], complete[32], measured[32];
    reference_hash(data, content_end, legacy);
    assert(memcmp(legacy, data + content_end, 32U) == 0);
    reference_hash(data, (size_t)length, complete);
    char actual_hex[65];
    for (size_t i = 0; i < 32U; ++i) {
        (void)snprintf(actual_hex + 2U * i, 3U, "%02x", (unsigned)complete[i]);
    }
    assert(strlen(expected_hex) == 64U && strcmp(actual_hex, expected_hex) == 0);
    assert(memcmp(legacy, complete, 32U) != 0);

    defaults();
    flash_bytes = data;
    flash_size = (size_t)length;
    partition.size = COMPANION_S3_COTA_IDENTITY_MAX_BYTES;
    verified.image.segment_count = data[1];
    verified.image_len = (uint32_t)length;
    memcpy(verified.image_digest, legacy, sizeof(legacy));
    uint32_t measured_bytes = 0U;
    assert(companion_s3_cota_partition_identity(&partition, (uint32_t)length, measured,
                                                &measured_bytes));
    assert(measured_bytes == (uint32_t)length && read_bytes == (size_t)length &&
           memcmp(measured, complete, 32U) == 0 && active_hashes == 0U);
    print_hash("SDK_APP_DIGEST", legacy);
    print_hash("COTA_SIGNED_IMAGE_SHA256", measured);
    printf("ACTUAL_SIGNED_BYTES=%lu\n", (unsigned long)measured_bytes);
    free(data);
    ++cases;
}
#endif

int main(int argc, char **argv) {
#if defined(COMPANION_COTA_IDENTITY_DEV_TEST) || defined(COMPANION_COTA_IDENTITY_NO_VERIFY_TEST)
    (void)argc;
    (void)argv;
    defaults();
    expect_failure(&partition, 8192U);
    assert(!companion_s3_cota_measure_running_image());
    assert(verify_calls == 0U && read_calls == 0U);
    puts("PASS: absent compiled update-signature verifier cannot expose a trusted identity");
#else
    running_slot_checks();
    defaults();
    expect_success(0U);
    defaults();
    partition.subtype = ESP_PARTITION_SUBTYPE_APP_OTA_1;
    expect_success(8192U);
    defaults();
    expect_failure(NULL, 0U);
    defaults();
    uint32_t bytes = UINT32_MAX;
    assert(!companion_s3_cota_partition_identity(&partition, 0U, NULL, &bytes) && bytes == 0U);
    ++cases;
    defaults();
    partition.type = ESP_PARTITION_TYPE_DATA;
    expect_failure(&partition, 0U);
    defaults();
    partition.subtype = ESP_PARTITION_SUBTYPE_APP_OTA_1 + 1U;
    expect_failure(&partition, 0U);
    defaults();
    partition.subtype = 0U;
    expect_failure(&partition, 0U);
    assert(verify_calls == 0U && read_calls == 0U);
    defaults();
    partition.size = 4096U;
    expect_failure(&partition, 0U);
    defaults();
    partition.size = COMPANION_S3_COTA_IDENTITY_MAX_BYTES + 1U;
    expect_failure(&partition, 0U);
    defaults();
    partition.address = UINT32_MAX - 4095U;
    expect_failure(&partition, 0U);
    defaults();
    expect_failure(&partition, partition.size + 1U);
    defaults();
    secure_boot = false;
    expect_failure(&partition, 0U);
    assert(verify_calls == 0U && read_calls == 0U);
    defaults();
    encrypted = false;
    expect_failure(&partition, 0U);
    defaults();
    encryption_mode = ESP_FLASH_ENC_MODE_DEVELOPMENT;
    expect_failure(&partition, 0U);
    defaults();
    native_failure = true;
    expect_failure(&partition, 0U);
    assert(read_calls == 0U);
    defaults();
    ++verified.start_addr;
    expect_failure(&partition, 0U);
    defaults();
    verified.image.magic = 0U;
    expect_failure(&partition, 0U);
    defaults();
    verified.image.segment_count = 0U;
    expect_failure(&partition, 0U);
    defaults();
    verified.image.segment_count = 17U;
    expect_failure(&partition, 0U);
    defaults();
    verified.image.hash_appended = 0U;
    expect_failure(&partition, 0U);
    defaults();
    verified.image_len = 4096U;
    expect_failure(&partition, 0U);
    defaults();
    verified.image_len = partition.size + 4096U;
    expect_failure(&partition, 0U);
    defaults();
    ++verified.image_len;
    expect_failure(&partition, 0U);
    defaults();
    expect_failure(&partition, 12288U);
    assert(verify_calls == 1U && read_calls == 0U);
    defaults();
    read_failure = true;
    expect_failure(&partition, 0U);
    assert(read_calls == 2U);
    defaults();
    start_failure = true;
    expect_failure(&partition, 0U);
    assert(read_calls == 0U);
    defaults();
    update_failure = true;
    expect_failure(&partition, 0U);
    defaults();
    finish_failure = true;
    expect_failure(&partition, 0U);
    defaults();
    revoke_after_read = true;
    expect_failure(&partition, 0U);
    defaults();
    revoke_encryption_after_read = true;
    expect_failure(&partition, 0U);
    defaults();
    uint8_t before[32], after[32];
    reference_hash(fixture, 8192U, before);
    fixture[4096U + 812U] ^= 1U;
    assert(companion_s3_cota_partition_identity(&partition, 8192U, after, NULL));
    assert(memcmp(before, after, sizeof(before)) != 0 && active_hashes == 0U);
    ++cases;
    defaults();
    assert(companion_s3_cota_partition_identity(&partition, 0U, before, NULL));
    fixture[verified.image_len + 23U] ^= 1U;
    verify_calls = read_calls = 0U;
    read_bytes = 0U;
    assert(companion_s3_cota_partition_identity(&partition, 8192U, after, NULL));
    assert(memcmp(before, after, sizeof(before)) == 0 && read_bytes == verified.image_len &&
           active_hashes == 0U);
    ++cases;
    if (argc == 3) {
        check_real_fixture(argv[1], argv[2]);
    } else {
        assert(argc == 1);
    }
    printf("PASS: %u canonical-image/guard/fault cases; real Windows SHA-256; native SDK mocked\n",
           cases);
#endif
    return 0;
}
