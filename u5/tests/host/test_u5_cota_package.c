#include "u5_cota_package.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define TEST_PACKAGE_BYTES 8721U
#define TEST_ENVELOPE_BYTES 285U
#define TEST_U5_OFFSET 8192U
#define TEST_S3_OFFSET 8704U

static const uint8_t test_public_key[COMPANION_U5_COTA_PUBLIC_KEY_BYTES] = {
    0x04U, 0x7cU, 0xf2U, 0x7bU, 0x18U, 0x8dU, 0x03U, 0x4fU, 0x7eU, 0x8aU, 0x52U, 0x38U, 0x03U,
    0x04U, 0xb5U, 0x1aU, 0xc3U, 0xc0U, 0x89U, 0x69U, 0xe2U, 0x77U, 0xf2U, 0x1bU, 0x35U, 0xa6U,
    0x0bU, 0x48U, 0xfcU, 0x47U, 0x66U, 0x99U, 0x78U, 0x07U, 0x77U, 0x55U, 0x10U, 0xdbU, 0x8eU,
    0xd0U, 0x40U, 0x29U, 0x3dU, 0x9aU, 0xc6U, 0x9fU, 0x74U, 0x30U, 0xdbU, 0xbaU, 0x7dU, 0xadU,
    0xe6U, 0x3cU, 0xe9U, 0x82U, 0x29U, 0x9eU, 0x04U, 0xb7U, 0x9dU, 0x22U, 0x78U, 0x73U, 0xd1U};

static const uint8_t test_envelope[TEST_ENVELOPE_BYTES] = {
    0xd2U, 0x84U, 0x49U, 0xa2U, 0x01U, 0x26U, 0x04U, 0x44U, 0x6bU, 0x69U, 0x64U, 0x32U, 0xa0U,
    0x58U, 0xccU, 0xa6U, 0x01U, 0x01U, 0x02U, 0x70U, 0x64U, 0x65U, 0x73U, 0x6bU, 0x74U, 0x6fU,
    0x70U, 0x2dU, 0x76U, 0x65U, 0x63U, 0x74U, 0x6fU, 0x72U, 0x2dU, 0x31U, 0x03U, 0x6bU, 0x64U,
    0x65U, 0x76U, 0x65U, 0x6cU, 0x6fU, 0x70U, 0x6dU, 0x65U, 0x6eU, 0x74U, 0x04U, 0x6bU, 0x64U,
    0x65U, 0x76U, 0x65U, 0x6cU, 0x6fU, 0x70U, 0x6dU, 0x65U, 0x6eU, 0x74U, 0x05U, 0x01U, 0x06U,
    0x82U, 0xa8U, 0x01U, 0x01U, 0x02U, 0x69U, 0x53U, 0x54U, 0x4dU, 0x33U, 0x32U, 0x55U, 0x35U,
    0x37U, 0x35U, 0x03U, 0x68U, 0x75U, 0x35U, 0x2dU, 0x31U, 0x2eU, 0x30U, 0x2eU, 0x30U, 0x04U,
    0x68U, 0x75U, 0x35U, 0x2dU, 0x31U, 0x2eU, 0x30U, 0x2eU, 0x31U, 0x05U, 0x05U, 0x06U, 0x19U,
    0x20U, 0x00U, 0x07U, 0x10U, 0x08U, 0x58U, 0x20U, 0x5dU, 0xfbU, 0xabU, 0xeeU, 0xdfU, 0x31U,
    0x8bU, 0xf3U, 0x3cU, 0x09U, 0x27U, 0xc4U, 0x3dU, 0x76U, 0x30U, 0xf5U, 0x1bU, 0x82U, 0xf3U,
    0x51U, 0x74U, 0x03U, 0x01U, 0x35U, 0x4fU, 0xa3U, 0xd7U, 0xfcU, 0x51U, 0xf0U, 0x13U, 0x2eU,
    0xa8U, 0x01U, 0x02U, 0x02U, 0x68U, 0x45U, 0x53U, 0x50U, 0x33U, 0x32U, 0x2dU, 0x53U, 0x33U,
    0x03U, 0x68U, 0x73U, 0x33U, 0x2dU, 0x31U, 0x2eU, 0x30U, 0x2eU, 0x30U, 0x04U, 0x68U, 0x73U,
    0x33U, 0x2dU, 0x31U, 0x2eU, 0x30U, 0x2eU, 0x31U, 0x05U, 0x08U, 0x06U, 0x19U, 0x22U, 0x00U,
    0x07U, 0x11U, 0x08U, 0x58U, 0x20U, 0xebU, 0xb9U, 0xa4U, 0xc6U, 0xe7U, 0x05U, 0x30U, 0x29U,
    0x15U, 0x47U, 0x46U, 0xcdU, 0x65U, 0x38U, 0x19U, 0xcbU, 0x7fU, 0x3aU, 0x36U, 0xc7U, 0x3dU,
    0x56U, 0x1eU, 0x01U, 0xc6U, 0x19U, 0xceU, 0x7eU, 0x1cU, 0x70U, 0xafU, 0xdaU, 0x58U, 0x40U,
    0x65U, 0xd6U, 0x94U, 0x57U, 0x73U, 0x67U, 0xe6U, 0x1aU, 0x8bU, 0x26U, 0x3eU, 0x1eU, 0x49U,
    0xa7U, 0xe3U, 0xf1U, 0x4cU, 0xe4U, 0x43U, 0x49U, 0xd0U, 0x58U, 0xa2U, 0x63U, 0xe8U, 0x2bU,
    0xe5U, 0xa3U, 0x6eU, 0xb8U, 0x67U, 0xe0U, 0x02U, 0xd5U, 0x9bU, 0xd1U, 0x43U, 0x49U, 0xb2U,
    0xb7U, 0xe9U, 0xf3U, 0x88U, 0x34U, 0x32U, 0xc3U, 0x91U, 0x49U, 0x95U, 0x83U, 0x30U, 0x0dU,
    0x84U, 0xedU, 0x92U, 0x41U, 0xb0U, 0x20U, 0xb1U, 0x84U, 0xb6U, 0xbaU, 0x6fU, 0x74U};

static const uint8_t test_u5_image[16] = {0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U,
                                          0x09U, 0x0aU, 0x0bU, 0x0cU, 0x0dU, 0x0eU, 0x0fU, 0x10U};
static const uint8_t test_s3_image[17] = {0xa0U, 0xa1U, 0xa2U, 0xa3U, 0xa4U, 0xa5U,
                                          0xa6U, 0xa7U, 0xa8U, 0xa9U, 0xaaU, 0xabU,
                                          0xacU, 0xadU, 0xaeU, 0xafU, 0xb0U};

static const uint8_t test_u5_hash[COMPANION_U5_COTA_HASH_BYTES] = {
    0x5dU, 0xfbU, 0xabU, 0xeeU, 0xdfU, 0x31U, 0x8bU, 0xf3U, 0x3cU, 0x09U, 0x27U,
    0xc4U, 0x3dU, 0x76U, 0x30U, 0xf5U, 0x1bU, 0x82U, 0xf3U, 0x51U, 0x74U, 0x03U,
    0x01U, 0x35U, 0x4fU, 0xa3U, 0xd7U, 0xfcU, 0x51U, 0xf0U, 0x13U, 0x2eU};
static const uint8_t test_s3_hash[COMPANION_U5_COTA_HASH_BYTES] = {
    0xebU, 0xb9U, 0xa4U, 0xc6U, 0xe7U, 0x05U, 0x30U, 0x29U, 0x15U, 0x47U, 0x46U,
    0xcdU, 0x65U, 0x38U, 0x19U, 0xcbU, 0x7fU, 0x3aU, 0x36U, 0xc7U, 0x3dU, 0x56U,
    0x1eU, 0x01U, 0xc6U, 0x19U, 0xceU, 0x7eU, 0x1cU, 0x70U, 0xafU, 0xdaU};
static const uint8_t test_manifest_hash[COMPANION_U5_COTA_HASH_BYTES] = {
    0x6cU, 0x27U, 0xf9U, 0x1eU, 0xb2U, 0x66U, 0x17U, 0x2cU, 0x12U, 0x12U, 0x38U,
    0xd6U, 0x99U, 0xefU, 0x46U, 0x84U, 0x6aU, 0xbfU, 0x25U, 0xd4U, 0xc4U, 0xd8U,
    0xbdU, 0xd6U, 0xb1U, 0x07U, 0xf8U, 0xf8U, 0xa6U, 0x49U, 0x45U, 0x99U};

typedef struct {
    uint8_t bytes[TEST_PACKAGE_BYTES];
    bool fail_reads;
    uint32_t fail_offset;
    size_t reads;
} package_fixture_t;

static void put_le32(uint8_t *output, uint32_t value) {
    output[0] = (uint8_t)value;
    output[1] = (uint8_t)(value >> 8U);
    output[2] = (uint8_t)(value >> 16U);
    output[3] = (uint8_t)(value >> 24U);
}

static bool read_package(void *context, uint32_t offset, uint8_t *output, size_t bytes) {
    package_fixture_t *fixture = (package_fixture_t *)context;
    if (fixture == NULL || output == NULL || offset > TEST_PACKAGE_BYTES ||
        bytes > TEST_PACKAGE_BYTES - offset ||
        (fixture->fail_reads && offset <= fixture->fail_offset &&
         fixture->fail_offset - offset < bytes)) {
        return false;
    }
    memcpy(output, fixture->bytes + offset, bytes);
    ++fixture->reads;
    return true;
}

static void init_policy(companion_u5_cota_policy_t *policy) {
    memset(policy, 0, sizeof(*policy));
    strcpy(policy->environment, "development");
    strcpy(policy->channel, "development");
    strcpy(policy->hardware[0], "STM32U575");
    strcpy(policy->hardware[1], "ESP32-S3");
    strcpy(policy->current_version[0], "u5-1.0.0");
    strcpy(policy->current_version[1], "s3-1.0.0");
    policy->rollback_floor[0] = 4U;
    policy->rollback_floor[1] = 7U;
    policy->keys[0].enabled = true;
    policy->keys[0].id_bytes = 4U;
    memcpy(policy->keys[0].id, "kid2", 4U);
    memcpy(policy->keys[0].public_key, test_public_key, sizeof(test_public_key));
}

static void init_fixture(package_fixture_t *fixture) {
    memset(fixture, 0, sizeof(*fixture));
    memcpy(fixture->bytes, "COTA", 4U);
    fixture->bytes[4] = 1U;
    fixture->bytes[6] = 32U;
    put_le32(fixture->bytes + 8U, TEST_PACKAGE_BYTES);
    put_le32(fixture->bytes + 12U, 32U);
    put_le32(fixture->bytes + 16U, TEST_ENVELOPE_BYTES);
    put_le32(fixture->bytes + 20U, TEST_U5_OFFSET);
    memcpy(fixture->bytes + 32U, test_envelope, sizeof(test_envelope));
    memcpy(fixture->bytes + TEST_U5_OFFSET, test_u5_image, sizeof(test_u5_image));
    memcpy(fixture->bytes + TEST_S3_OFFSET, test_s3_image, sizeof(test_s3_image));
}

static companion_u5_cota_result_t verify_fixture(package_fixture_t *fixture,
                                                 companion_u5_cota_policy_t *policy,
                                                 companion_u5_cota_workspace_t *workspace,
                                                 companion_u5_cota_manifest_t *manifest) {
    return companion_u5_cota_package_verify(read_package, fixture, TEST_PACKAGE_BYTES, policy,
                                            workspace, manifest);
}

static void expect_manifest_unchanged(package_fixture_t *fixture,
                                      companion_u5_cota_policy_t *policy,
                                      companion_u5_cota_result_t expected) {
    static unsigned case_number;
    companion_u5_cota_workspace_t workspace;
    companion_u5_cota_manifest_t manifest;
    companion_u5_cota_manifest_t before;
    memset(&workspace, 0xa5, sizeof(workspace));
    memset(&manifest, 0x5a, sizeof(manifest));
    before = manifest;
    companion_u5_cota_result_t result = verify_fixture(fixture, policy, &workspace, &manifest);
    if (result != expected) {
        fprintf(stderr, "case %u: expected result %d, got %d\n", ++case_number, (int)expected,
                (int)result);
    } else {
        ++case_number;
    }
    assert(result == expected);
    assert(memcmp(&manifest, &before, sizeof(manifest)) == 0);
}

static void test_valid_vector(void) {
    package_fixture_t fixture;
    companion_u5_cota_policy_t policy;
    companion_u5_cota_workspace_t workspace;
    companion_u5_cota_manifest_t manifest;
    init_fixture(&fixture);
    init_policy(&policy);
    memset(&workspace, 0, sizeof(workspace));
    memset(&manifest, 0, sizeof(manifest));
    companion_u5_cota_result_t result = verify_fixture(&fixture, &policy, &workspace, &manifest);
    if (result != COMPANION_U5_COTA_OK) {
        fprintf(stderr, "valid vector rejected with result %d\n", (int)result);
    }
    assert(result == COMPANION_U5_COTA_OK);
    assert(fixture.reads > 0U);
    assert(strcmp(manifest.release_id, "desktop-vector-1") == 0);
    assert(strcmp(manifest.environment, "development") == 0);
    assert(strcmp(manifest.channel, "development") == 0);
    assert(manifest.images[0].offset == TEST_U5_OFFSET && manifest.images[0].bytes == 16U);
    assert(manifest.images[1].offset == TEST_S3_OFFSET && manifest.images[1].bytes == 17U);
    assert(manifest.images[0].security_counter == 5U && manifest.images[1].security_counter == 8U);
    assert(memcmp(manifest.images[0].sha256, test_u5_hash, sizeof(test_u5_hash)) == 0);
    assert(memcmp(manifest.images[1].sha256, test_s3_hash, sizeof(test_s3_hash)) == 0);
    assert(memcmp(manifest.manifest_sha256, test_manifest_hash, sizeof(test_manifest_hash)) == 0);
}

static void test_header_and_input_bounds(void) {
    package_fixture_t fixture;
    companion_u5_cota_policy_t policy;
    init_fixture(&fixture);
    init_policy(&policy);
    fixture.bytes[0] ^= 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_HEADER);
    init_fixture(&fixture);
    fixture.bytes[8] ^= 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_HEADER);
    init_fixture(&fixture);
    put_le32(fixture.bytes + 16U, 0U);
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_HEADER);
    init_fixture(&fixture);
    fixture.bytes[24] = 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_HEADER);
    init_fixture(&fixture);
    fixture.bytes[400] = 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_IMAGE_REJECTED);
    init_fixture(&fixture);
    fixture.bytes[8500] = 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_IMAGE_REJECTED);
    {
        companion_u5_cota_workspace_t workspace;
        companion_u5_cota_manifest_t manifest;
        memset(&manifest, 0x5a, sizeof(manifest));
        assert(companion_u5_cota_package_verify(read_package, &fixture, TEST_U5_OFFSET, &policy,
                                                &workspace,
                                                &manifest) == COMPANION_U5_COTA_INVALID_INPUT);
    }
}

static void test_cbor_crypto_and_policy_rejection(void) {
    package_fixture_t fixture;
    companion_u5_cota_policy_t policy;
    init_fixture(&fixture);
    init_policy(&policy);
    fixture.bytes[32] = 0xd3U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_CBOR);
    init_fixture(&fixture);
    fixture.bytes[44] = 0xa1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_CBOR);
    init_fixture(&fixture);
    fixture.bytes[37] = 0x25U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_BAD_CBOR);
    init_fixture(&fixture);
    fixture.bytes[32U + TEST_ENVELOPE_BYTES - 1U] ^= 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_SIGNATURE_REJECTED);
    init_fixture(&fixture);
    fixture.bytes[32U + 11U] = 'x';
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_KEY_REJECTED);
    init_fixture(&fixture);
    policy.rollback_floor[0] = 5U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_POLICY_REJECTED);
    init_fixture(&fixture);
    init_policy(&policy);
    strcpy(policy.hardware[1], "ESP32-C6");
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_POLICY_REJECTED);
    init_fixture(&fixture);
    init_policy(&policy);
    fixture.bytes[TEST_S3_OFFSET] ^= 1U;
    expect_manifest_unchanged(&fixture, &policy, COMPANION_U5_COTA_IMAGE_REJECTED);
}

static void test_reader_and_hash_contract(void) {
    package_fixture_t fixture;
    companion_u5_cota_policy_t policy;
    companion_u5_cota_workspace_t workspace;
    companion_u5_cota_manifest_t manifest;
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    init_fixture(&fixture);
    init_policy(&policy);
    fixture.fail_reads = true;
    fixture.fail_offset = TEST_U5_OFFSET;
    memset(&manifest, 0x5a, sizeof(manifest));
    assert(verify_fixture(&fixture, &policy, &workspace, &manifest) ==
           COMPANION_U5_COTA_READ_FAILED);
    assert(!companion_u5_cota_hash_region(NULL, NULL, TEST_PACKAGE_BYTES, TEST_U5_OFFSET, 16U,
                                          digest));
    assert(!companion_u5_cota_hash_region(read_package, &fixture, TEST_PACKAGE_BYTES,
                                          TEST_PACKAGE_BYTES, 1U, digest));
    fixture.fail_reads = false;
    assert(companion_u5_cota_hash_region(read_package, &fixture, TEST_PACKAGE_BYTES, TEST_U5_OFFSET,
                                         sizeof(test_u5_image), digest));
    assert(memcmp(digest, test_u5_hash, sizeof(digest)) == 0);
    assert(!companion_u5_cota_public_key_valid(test_public_key, sizeof(test_public_key) - 1U));
}

static void test_stream_chunks(void) {
    const size_t chunks[] = {1U, 7U, 31U, 32U, 317U, 511U, 512U};
    for (size_t k = 0U; k < sizeof(chunks) / sizeof(chunks[0]); ++k) {
        package_fixture_t fixture;
        companion_u5_cota_policy_t policy;
        companion_u5_cota_workspace_t workspace;
        companion_u5_cota_manifest_t manifest, synchronous;
        companion_u5_cota_stream_t stream = {0};
        uint8_t digest[32];
        init_fixture(&fixture);
        init_policy(&policy);
        assert(verify_fixture(&fixture, &policy, &workspace, &synchronous) == COMPANION_U5_COTA_OK);
        assert(companion_u5_cota_hash_region(read_package, &fixture, TEST_PACKAGE_BYTES, 0U,
                                              TEST_PACKAGE_BYTES, digest));
        assert(companion_u5_cota_stream_init(&stream, TEST_PACKAGE_BYTES, digest, &policy,
                                              &workspace));
        assert(!companion_u5_cota_stream_init(&stream, TEST_PACKAGE_BYTES, digest, &policy,
                                               &workspace));
        for (uint32_t offset = 0U; offset < TEST_PACKAGE_BYTES;) {
            size_t count = TEST_PACKAGE_BYTES - offset < chunks[k] ? TEST_PACKAGE_BYTES - offset
                                                                  : chunks[k];
            memset(&manifest, 0xa5, sizeof(manifest));
            assert(!companion_u5_cota_stream_take(&stream, &manifest));
            assert(((uint8_t *)&manifest)[0] == 0xa5);
            assert(companion_u5_cota_stream_feed(&stream, offset, fixture.bytes + offset, count));
            offset += (uint32_t)count;
            assert(stream.consumed == offset);
        }
        assert(stream.complete && !stream.active);
        assert(companion_u5_cota_stream_take(&stream, &manifest));
        assert(memcmp(&manifest, &synchronous, sizeof(manifest)) == 0);
        assert(!companion_u5_cota_stream_take(&stream, &manifest));
    }
}
static void test_stream_rejections(void) {
    const uint32_t corruption[] = {0U, 37U, 32U + TEST_ENVELOPE_BYTES - 1U, 7000U,
                                    TEST_U5_OFFSET, TEST_U5_OFFSET + 16U, TEST_S3_OFFSET};
    for (size_t k = 0U; k < sizeof(corruption) / sizeof(corruption[0]); ++k) {
        package_fixture_t fixture;
        companion_u5_cota_policy_t policy;
        companion_u5_cota_workspace_t workspace;
        companion_u5_cota_manifest_t manifest;
        companion_u5_cota_stream_t stream = {0};
        uint8_t digest[32];
        init_fixture(&fixture);
        init_policy(&policy);
        fixture.bytes[corruption[k]] ^= 1U;
        /* Correct outer hash of damaged content must not bypass signed metadata,
         * either image hash, or canonical zero padding. */
        assert(companion_u5_cota_hash_region(read_package, &fixture, TEST_PACKAGE_BYTES, 0U,
                                              TEST_PACKAGE_BYTES, digest));
        assert(companion_u5_cota_stream_init(&stream, TEST_PACKAGE_BYTES, digest, &policy,
                                              &workspace));
        bool ok = true;
        for (uint32_t offset = 0U; offset < TEST_PACKAGE_BYTES && ok;) {
            size_t count = TEST_PACKAGE_BYTES - offset < 512U ? TEST_PACKAGE_BYTES - offset : 512U;
            ok = companion_u5_cota_stream_feed(&stream, offset, fixture.bytes + offset, count);
            offset += (uint32_t)count;
        }
        assert(!ok && !stream.complete && !stream.active);
        memset(&manifest, 0xa5, sizeof(manifest));
        assert(!companion_u5_cota_stream_take(&stream, &manifest));
        assert(((uint8_t *)&manifest)[0] == 0xa5);
    }
    for (unsigned mode = 0U; mode < 5U; ++mode) {
        package_fixture_t fixture;
        companion_u5_cota_policy_t policy;
        companion_u5_cota_workspace_t workspace;
        companion_u5_cota_stream_t stream = {0};
        uint8_t digest[32];
        init_fixture(&fixture);
        init_policy(&policy);
        assert(companion_u5_cota_hash_region(read_package, &fixture, TEST_PACKAGE_BYTES, 0U,
                                              TEST_PACKAGE_BYTES, digest));
        if (mode == 0U)
            digest[0] ^= 1U;
        assert(companion_u5_cota_stream_init(&stream, TEST_PACKAGE_BYTES, digest, &policy,
                                              &workspace));
        if (mode == 0U) {
            bool ok = true;
            for (uint32_t offset = 0U; offset < TEST_PACKAGE_BYTES && ok;) {
                size_t count = TEST_PACKAGE_BYTES - offset < 512U ? TEST_PACKAGE_BYTES - offset : 512U;
                ok = companion_u5_cota_stream_feed(&stream, offset, fixture.bytes + offset, count);
                offset += (uint32_t)count;
            }
            assert(!ok && stream.result == COMPANION_U5_COTA_IMAGE_REJECTED);
        } else {
            assert(companion_u5_cota_stream_feed(&stream, 0U, fixture.bytes, 32U));
            size_t count = mode == 1U ? 0U : (mode == 2U ? 513U : 1U);
            uint32_t offset = mode == 3U ? 0U : (mode == 4U ? 33U : 32U);
            assert(!companion_u5_cota_stream_feed(&stream, offset, fixture.bytes + 32U, count));
        }
        assert(!stream.active && !stream.complete);
        companion_u5_cota_stream_abort(&stream);
        assert(stream.consumed == 0U);
    }
}
int main(void) {
    test_valid_vector();
    test_header_and_input_bounds();
    test_cbor_crypto_and_policy_rejection();
    test_reader_and_hash_contract();
    test_stream_chunks();
    test_stream_rejections();
    printf("U5 COTA stream: seven chunk sizes, signature/image/padding/order/outer-hash rejection PASS; state=%zu\n",
           sizeof(companion_u5_cota_stream_t));
    puts("U5 COTA package: signed vector, canonical CBOR/COSE, policy, bounds, padding, "
         "hash and read-failure campaign PASS.");
    return 0;
}
