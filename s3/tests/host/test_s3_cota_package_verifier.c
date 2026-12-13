#include "cota_package.h"
#include "cbor.h"
#include "cota_successor_binding.h"
#include "cota_successor_boot.h"

#include <stdio.h>
#include <string.h>

enum {
    U5_OFFSET = 8192U,
    U5_BYTES = 600U,
    S3_OFFSET = 9216U,
    S3_BYTES = 800U,
    PACKAGE_BYTES = S3_OFFSET + S3_BYTES
};

typedef struct {
    uint8_t bytes[PACKAGE_BYTES];
    uint8_t sha256[32];
    uint32_t fail_offset;
    size_t maximum_read;
    size_t envelope_bytes;
} fixture_t;

static int failures;
static bool accept_signature = true;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

#define ENCODE(call)                                                                               \
    do {                                                                                           \
        if ((call) != CborNoError) {                                                               \
            return false;                                                                          \
        }                                                                                          \
    } while (0)

void mbedtls_sha256_init(mbedtls_sha256_context *context) { memset(context, 0, sizeof(*context)); }
void mbedtls_sha256_free(mbedtls_sha256_context *context) { memset(context, 0, sizeof(*context)); }
int mbedtls_sha256_starts(mbedtls_sha256_context *context, int is224) {
    if (is224 != 0) {
        return -1;
    }
    for (unsigned i = 0U; i < 32U; ++i) {
        context->opaque[i] = (uint8_t)(i + 1U);
    }
    memset(context->opaque + 32U, 0, 4U);
    return 0;
}
int mbedtls_sha256_update(mbedtls_sha256_context *context, const uint8_t *input, size_t length) {
    uint32_t count;
    memcpy(&count, context->opaque + 32U, sizeof(count));
    for (size_t i = 0U; i < length; ++i) {
        const unsigned index = (unsigned)(count % 32U);
        context->opaque[index] =
            (uint8_t)((context->opaque[index] * 33U) ^ input[i] ^ (uint8_t)count);
        ++count;
    }
    memcpy(context->opaque + 32U, &count, sizeof(count));
    return 0;
}
int mbedtls_sha256_finish(mbedtls_sha256_context *context, uint8_t output[32]) {
    memcpy(output, context->opaque, 32U);
    return 0;
}
int mbedtls_sha256(const uint8_t *input, size_t length, uint8_t output[32], int is224) {
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    if (mbedtls_sha256_starts(&context, is224) != 0 ||
        mbedtls_sha256_update(&context, input, length) != 0 ||
        mbedtls_sha256_finish(&context, output) != 0) {
        return -1;
    }
    mbedtls_sha256_free(&context);
    return 0;
}

bool companion_cota_verify_es256(const uint8_t *public_key, size_t public_key_bytes,
                                 const uint8_t *digest, size_t digest_bytes,
                                 const uint8_t *signature, size_t signature_bytes) {
    return accept_signature && public_key != NULL && public_key_bytes == 65U && digest != NULL &&
           digest_bytes == 32U && signature != NULL && signature_bytes == 64U;
}

static void put32(uint8_t *bytes, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        bytes[i] = (uint8_t)(value >> (8U * i));
    }
}

static bool read_package(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    fixture_t *fixture = context;
    if (fixture == NULL || fixture->fail_offset == offset || offset > PACKAGE_BYTES ||
        length > PACKAGE_BYTES - offset) {
        return false;
    }
    if (length > fixture->maximum_read) {
        fixture->maximum_read = length;
    }
    memcpy(bytes, fixture->bytes + offset, length);
    return true;
}

static bool encode_payload(const fixture_t *fixture, uint32_t version, const char *release,
                           uint8_t *payload, size_t capacity, size_t *length) {
    CborEncoder root, map, images, image;
    const char *hardware[2] = {"STM32U575", "ESP32-S3-N16R8"};
    const char *from[2] = {"u5-old", "s3-old"};
    const char *to[2] = {"u5-new", "s3-new"};
    const uint32_t offset[2] = {U5_OFFSET, S3_OFFSET};
    const uint32_t bytes[2] = {U5_BYTES, S3_BYTES};
    uint8_t digest[32];
    cbor_encoder_init(&root, payload, capacity, 0);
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
        ENCODE(cbor_encode_uint(&image, offset[i]));
        ENCODE(cbor_encode_uint(&image, 7U));
        ENCODE(cbor_encode_uint(&image, bytes[i]));
        ENCODE(cbor_encode_uint(&image, 8U));
        CHECK(mbedtls_sha256(fixture->bytes + offset[i], bytes[i], digest, 0) == 0);
        ENCODE(cbor_encode_byte_string(&image, digest, sizeof(digest)));
        ENCODE(cbor_encoder_close_container_checked(&images, &image));
    }
    ENCODE(cbor_encoder_close_container_checked(&map, &images));
    ENCODE(cbor_encoder_close_container_checked(&root, &map));
    *length = cbor_encoder_get_buffer_size(&root, payload);
    return true;
}

static bool make_fixture(fixture_t *fixture, uint32_t version, const char *release,
                         uint8_t u5_value) {
    uint8_t payload[4096], protected[64], envelope[4096], signature[64];
    CborEncoder root, map, array, empty;
    size_t payload_bytes, protected_bytes;
    const uint8_t kid = 1U;
    memset(fixture, 0, sizeof(*fixture));
    fixture->fail_offset = UINT32_MAX;
    memset(fixture->bytes + U5_OFFSET, u5_value, U5_BYTES);
    memset(fixture->bytes + S3_OFFSET, 0x42, S3_BYTES);
    memset(signature, 0x77, sizeof(signature));
    if (!encode_payload(fixture, version, release, payload, sizeof(payload), &payload_bytes)) {
        return false;
    }
    cbor_encoder_init(&root, protected, sizeof(protected), 0);
    ENCODE(cbor_encoder_create_map(&root, &map, 2U));
    ENCODE(cbor_encode_uint(&map, 1U));
    ENCODE(cbor_encode_int(&map, -7));
    ENCODE(cbor_encode_uint(&map, 4U));
    ENCODE(cbor_encode_byte_string(&map, &kid, 1U));
    ENCODE(cbor_encoder_close_container_checked(&root, &map));
    protected_bytes = cbor_encoder_get_buffer_size(&root, protected);

    cbor_encoder_init(&root, envelope, sizeof(envelope), 0);
    ENCODE(cbor_encode_tag(&root, 18U));
    ENCODE(cbor_encoder_create_array(&root, &array, 4U));
    ENCODE(cbor_encode_byte_string(&array, protected, protected_bytes));
    ENCODE(cbor_encoder_create_map(&array, &empty, 0U));
    ENCODE(cbor_encoder_close_container_checked(&array, &empty));
    ENCODE(cbor_encode_byte_string(&array, payload, payload_bytes));
    ENCODE(cbor_encode_byte_string(&array, signature, sizeof(signature)));
    ENCODE(cbor_encoder_close_container_checked(&root, &array));
    fixture->envelope_bytes = cbor_encoder_get_buffer_size(&root, envelope);
    if (fixture->envelope_bytes > 4096U || 32U + fixture->envelope_bytes > U5_OFFSET) {
        return false;
    }
    memcpy(fixture->bytes, "COTA\1\0\40\0", 8U);
    put32(fixture->bytes + 8U, PACKAGE_BYTES);
    put32(fixture->bytes + 12U, 32U);
    put32(fixture->bytes + 16U, (uint32_t)fixture->envelope_bytes);
    put32(fixture->bytes + 20U, U5_OFFSET);
    memcpy(fixture->bytes + 32U, envelope, fixture->envelope_bytes);
    return mbedtls_sha256(fixture->bytes, PACKAGE_BYTES, fixture->sha256, 0) == 0;
}

static companion_cota_policy_t policy(void) {
    companion_cota_policy_t result = {.environment = "development", .channel = "development"};
    memcpy(result.hardware[0], "STM32U575", sizeof("STM32U575"));
    memcpy(result.hardware[1], "ESP32-S3-N16R8", sizeof("ESP32-S3-N16R8"));
    memcpy(result.current_version[0], "u5-old", sizeof("u5-old"));
    memcpy(result.current_version[1], "s3-old", sizeof("s3-old"));
    result.rollback_floor[0] = 2U;
    result.rollback_floor[1] = 2U;
    result.keys[0].enabled = true;
    result.keys[0].id[0] = 1U;
    result.keys[0].id_bytes = 1U;
    result.keys[0].public_key[0] = 4U;
    return result;
}

static bool fixture_sha256(const uint8_t *input, size_t size, uint8_t digest[32]) {
    return mbedtls_sha256(input, size, digest, 0) == 0;
}

int main(void) {
    fixture_t fixture;
    companion_cota_policy_t trusted = policy();
    companion_cota_workspace_t workspace = {0};
    companion_cota_package_verifier_t verifier = {0};
    companion_cota_manifest_t manifest;
    companion_cota_manifest_t untouched;
    uint8_t wrong_outer[32];
    bool complete = false;
    unsigned steps = 0U;

    CHECK(make_fixture(&fixture, 1U, "release-1", 0x31U));
    memset(&untouched, 0xa5, sizeof(untouched));
    manifest = untouched;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                fixture.sha256, &trusted,
                                                &workspace) == COMPANION_COTA_OK);
    while (verifier.active && steps < 8U) {
        CHECK(companion_cota_package_verifier_step(&verifier, &complete, &manifest) ==
              COMPANION_COTA_OK);
        ++steps;
        if (!complete) {
            CHECK(memcmp(&manifest, &untouched, sizeof(manifest)) == 0);
        }
    }
    CHECK(complete && steps == 3U && !verifier.active);
    CHECK(strcmp(manifest.images[0].from_version, "u5-old") == 0);
    CHECK(manifest.images[1].offset == S3_OFFSET);
    CHECK(fixture.maximum_read <= COMPANION_COTA_VERIFY_STEP_BYTES);
    CHECK(companion_cota_package_verify(read_package, &fixture, PACKAGE_BYTES, &trusted, &workspace,
                                        &manifest) == COMPANION_COTA_OK);

    memcpy(wrong_outer, fixture.sha256, sizeof(wrong_outer));
    wrong_outer[0] ^= 1U;
    manifest = untouched;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                wrong_outer, &trusted,
                                                &workspace) == COMPANION_COTA_OK);
    steps = 0U;
    while (verifier.active && steps++ < 8U) {
        const companion_cota_result_t result =
            companion_cota_package_verifier_step(&verifier, &complete, &manifest);
        if (result != COMPANION_COTA_OK) {
            CHECK(result == COMPANION_COTA_PACKAGE_HASH_REJECTED);
            break;
        }
    }
    CHECK(!verifier.active && !complete && memcmp(&manifest, &untouched, sizeof(manifest)) == 0);

    fixture.bytes[32U + fixture.envelope_bytes] = 1U;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                fixture.sha256, &trusted,
                                                &workspace) == COMPANION_COTA_OK);
    CHECK(companion_cota_package_verifier_step(&verifier, &complete, &manifest) ==
          COMPANION_COTA_IMAGE_REJECTED);
    CHECK(!verifier.active);
    fixture.bytes[32U + fixture.envelope_bytes] = 0U;

    fixture.fail_offset = 4096U;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                fixture.sha256, &trusted,
                                                &workspace) == COMPANION_COTA_OK);
    CHECK(companion_cota_package_verifier_step(&verifier, &complete, &manifest) ==
          COMPANION_COTA_OK);
    CHECK(companion_cota_package_verifier_step(&verifier, &complete, &manifest) ==
          COMPANION_COTA_READ_FAILED);
    CHECK(!verifier.active);
    fixture.fail_offset = UINT32_MAX;

    accept_signature = false;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                fixture.sha256, &trusted,
                                                &workspace) == COMPANION_COTA_SIGNATURE_REJECTED);
    accept_signature = true;
    trusted.keys[0].id[0] = 2U;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                fixture.sha256, &trusted,
                                                &workspace) == COMPANION_COTA_KEY_REJECTED);
    trusted.keys[0].id[0] = 1U;
    CHECK(companion_cota_package_verifier_begin(&verifier, read_package, &fixture, PACKAGE_BYTES,
                                                fixture.sha256, &trusted,
                                                &workspace) == COMPANION_COTA_OK);
    companion_cota_package_verifier_abort(&verifier);
    CHECK(!verifier.active);

    companion_cota_successor_anchor_t anchor = {
        .predecessor_transaction = 18U,
        .transaction = 19U,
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
    char successor[COMPANION_COTA_SUCCESSOR_ID_BYTES] = {0};
    uint8_t u5_target[32], s3_target[32];
    CHECK(fixture_sha256(fixture.bytes + U5_OFFSET, U5_BYTES, u5_target));
    CHECK(fixture_sha256(fixture.bytes + S3_OFFSET, S3_BYTES, s3_target));
    CHECK(companion_cota_successor_id(&anchor, u5_target, s3_target, fixture_sha256, successor));
    CHECK(make_fixture(&fixture, COMPANION_COTA_SUCCESSOR_MANIFEST_VERSION, successor, 0x31U));
    manifest = untouched;
    CHECK(companion_cota_package_verify(read_package, &fixture, PACKAGE_BYTES, &trusted, &workspace,
                                        &manifest) == COMPANION_COTA_BAD_CBOR);
    CHECK(memcmp(&manifest, &untouched, sizeof(manifest)) == 0);
    CHECK(companion_cota_successor_package_verifier_begin(
              &verifier, read_package, &fixture, PACKAGE_BYTES, NULL, &trusted, &anchor,
              &workspace) == COMPANION_COTA_INVALID_INPUT);
    CHECK(companion_cota_successor_package_verifier_begin(
              &verifier, read_package, &fixture, PACKAGE_BYTES, fixture.sha256, &trusted, NULL,
              &workspace) == COMPANION_COTA_INVALID_INPUT);
    CHECK(companion_cota_successor_package_verifier_begin(
              &verifier, read_package, &fixture, PACKAGE_BYTES, fixture.sha256, &trusted, &anchor,
              &workspace) == COMPANION_COTA_OK);
    complete = false;
    for (steps = 0U; verifier.active && steps < 8U; ++steps) {
        CHECK(companion_cota_package_verifier_step(&verifier, &complete, &manifest) ==
              COMPANION_COTA_OK);
    }
    CHECK(complete && steps == 3U && !verifier.active);
    CHECK(strcmp(manifest.release_id, successor) == 0);
    uint8_t raw[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    const size_t digest = COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET;
    const companion_cota_image_t *u5 = &manifest.images[0], *s3 = &manifest.images[1];
    CHECK(companion_cota_successor_preparation_encode(
        &anchor, manifest.release_id, PACKAGE_BYTES, fixture.sha256, manifest.manifest_sha256,
        u5->sha256, s3->sha256, u5->bytes, s3->bytes, u5->security_counter, s3->security_counter,
        fixture_sha256, raw));
    companion_s3_successor_boot_hint_t hint = {0};
    CHECK(companion_s3_successor_boot_hint(raw, fixture_sha256, &hint));
    CHECK(hint.seed.transaction_id == anchor.transaction && hint.package_bytes == PACKAGE_BYTES);
    CHECK(companion_s3_successor_boot_preparation_matches(raw, &hint, &anchor, &manifest,
                                                          fixture_sha256));
    for (size_t byte = 0U; byte < digest; ++byte) {
        raw[byte] ^= 1U;
        CHECK(!companion_s3_successor_boot_hint(raw, fixture_sha256, &hint));
        CHECK(fixture_sha256(raw, digest, raw + digest));
        CHECK(!companion_s3_successor_boot_preparation_matches(raw, &hint, &anchor, &manifest,
                                                               fixture_sha256));
        raw[byte] ^= 1U;
        CHECK(fixture_sha256(raw, digest, raw + digest));
    }
    companion_joint_ota_record_t trial = hint.seed;
    trial.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    trial.sequence = 2U;
    companion_s3_cota_candidate_boot_snapshot_t measured = {.present = true};
    measured.record.identity.transaction_id = anchor.predecessor_transaction;
    measured.record.attempts = 2U;
    uint8_t boot_count = UINT8_MAX;
#define CLASSIFY(running, selected, ota)                                                           \
    companion_s3_successor_boot_classify(&trial, &hint, s3->sha256, &measured, running, selected,  \
                                         ota, &boot_count)
    CHECK(CLASSIFY(false, false, COMPANION_S3_SUCCESSOR_OTA_UNARMED) ==
          COMPANION_S3_SUCCESSOR_BOOT_SOURCE_UNSELECTED);
    CHECK(boot_count == 0U);
    boot_count = UINT8_MAX;
    CHECK(CLASSIFY(false, true, COMPANION_S3_SUCCESSOR_OTA_NEW) ==
          COMPANION_S3_SUCCESSOR_BOOT_SOURCE_SELECTED);
    CHECK(CLASSIFY(false, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    CHECK(boot_count == UINT8_MAX);
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_PENDING);
    CHECK(boot_count == 0U);
    CHECK(CLASSIFY(true, false, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    CHECK(CLASSIFY(false, false, COMPANION_S3_SUCCESSOR_OTA_FAILED) ==
          COMPANION_S3_SUCCESSOR_BOOT_SOURCE_UNSELECTED);
    CHECK(boot_count == 0U); /* Inactive failure metadata does not count as a boot. */
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_UNKNOWN) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    measured.record.identity.transaction_id = anchor.transaction;
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    memcpy(measured.record.identity.package_sha256, hint.package_sha256, 32U);
    memcpy(measured.record.identity.image_sha256, s3->sha256, 32U);
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED); /* More than one journal write ahead. */
    measured.record.attempts = 1U;
    CHECK(CLASSIFY(false, false, COMPANION_S3_SUCCESSOR_OTA_FAILED) ==
          COMPANION_S3_SUCCESSOR_BOOT_REVERTED);
    CHECK(boot_count == 1U);
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_PENDING);
    CHECK(boot_count == 1U);
    companion_joint_ota_t owner = {.initialized = true, .record = trial};
    companion_joint_ota_event_t recovered;
    CHECK(!companion_s3_successor_boot_event(&owner, 0U, &recovered));
    CHECK(!companion_s3_successor_boot_event(&owner, 2U, &recovered));
    CHECK(companion_s3_successor_boot_event(&owner, boot_count, &recovered));
    CHECK(recovered.kind == COMPANION_JOINT_OTA_S3_BOOT &&
          recovered.transaction_id == hint.seed.transaction_id &&
          recovered.sequence == trial.sequence + 1U);
    owner.record.s3_boots = 1U;
    CHECK(!companion_s3_successor_boot_event(&owner, boot_count, &recovered));
    CHECK(CLASSIFY(false, true, COMPANION_S3_SUCCESSOR_OTA_NEW) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    trial.s3_boots = 2U;
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    measured.record.attempts = 2U;
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_PENDING);
    trial.stage = COMPANION_JOINT_OTA_ROLLBACK;
    CHECK(CLASSIFY(false, false, COMPANION_S3_SUCCESSOR_OTA_FAILED) ==
          COMPANION_S3_SUCCESSOR_BOOT_REVERTED);
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
    measured.record.identity.transaction_id++;
    CHECK(CLASSIFY(true, true, COMPANION_S3_SUCCESSOR_OTA_PENDING) ==
          COMPANION_S3_SUCCESSOR_BOOT_REFUSED);
#undef CLASSIFY
    CHECK(companion_s3_successor_boot_scan_due(0U, 0U, UINT32_MAX));
    CHECK(!companion_s3_successor_boot_scan_due(1U, 150U, 149U));
    CHECK(companion_s3_successor_boot_scan_due(1U, 150U, 150U));
    CHECK(companion_s3_successor_boot_scan_due(2U, UINT32_MAX, 0U));
    CHECK(!companion_s3_successor_boot_scan_due(3U, UINT32_MAX, 0U));
    CHECK(make_fixture(&fixture, COMPANION_COTA_SUCCESSOR_MANIFEST_VERSION, successor, 0x11U));
    CHECK(companion_cota_successor_package_verifier_begin(
              &verifier, read_package, &fixture, PACKAGE_BYTES, fixture.sha256, &trusted, &anchor,
              &workspace) == COMPANION_COTA_POLICY_REJECTED);
    CHECK(make_fixture(&fixture, 1U, successor, 0x31U));
    CHECK(companion_cota_successor_package_verifier_begin(
              &verifier, read_package, &fixture, PACKAGE_BYTES, fixture.sha256, &trusted, &anchor,
              &workspace) == COMPANION_COTA_BAD_CBOR);
    CHECK(make_fixture(&fixture, 1U, "succ1-short", 0x31U));
    CHECK(companion_cota_package_verify(read_package, &fixture, PACKAGE_BYTES, &trusted, &workspace,
                                        &manifest) == COMPANION_COTA_POLICY_REJECTED);

    if (failures != 0) {
        fprintf(stderr, "bounded package verifier checks failed: %d\n", failures);
        return 1;
    }
    puts("bounded package verifier checks passed");
    return 0;
}
