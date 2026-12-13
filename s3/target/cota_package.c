#include "cota_package.h"
#include "cbor.h"
#include "cota_successor_binding.h"
#include "mbedtls/sha256.h"
#include <string.h>

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static bool package_sha256(const uint8_t *input, size_t bytes, uint8_t digest[32]) {
    return mbedtls_sha256(input, bytes, digest, 0) == 0;
}
static bool parse(const uint8_t *data, size_t bytes, CborParser *parser, CborValue *value) {
    if (cbor_parser_init(data, bytes, 0, parser, value) != CborNoError ||
        cbor_value_validate(value, CborValidateCanonicalFormat | CborValidateMapKeysAreUnique) !=
            CborNoError) {
        return false;
    }
    CborValue end = *value;
    if (cbor_value_is_tag(&end) && cbor_value_advance_fixed(&end) != CborNoError) {
        return false;
    }
    return cbor_value_advance(&end) == CborNoError &&
           cbor_value_get_next_byte(&end) == data + bytes;
}
static bool number(CborValue *value, uint32_t *out) {
    uint64_t n;
    if (!cbor_value_is_unsigned_integer(value) || cbor_value_get_uint64(value, &n) != CborNoError ||
        n > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)n;
    return cbor_value_advance_fixed(value) == CborNoError;
}
static bool equal_number(CborValue *v, uint32_t expected) {
    uint32_t n;
    return number(v, &n) && n == expected;
}
static bool container(CborValue *v, CborValue *child, bool map, size_t count) {
    size_t n;
    if (map ? !cbor_value_is_map(v) : !cbor_value_is_array(v)) {
        return false;
    }
    return (map ? cbor_value_get_map_length(v, &n) : cbor_value_get_array_length(v, &n)) ==
               CborNoError &&
           n == count && cbor_value_enter_container(v, child) == CborNoError;
}
static bool leave(CborValue *v, CborValue *child) {
    return cbor_value_at_end(child) && cbor_value_leave_container(v, child) == CborNoError;
}
static bool bytestring(CborValue *v, uint8_t *out, size_t capacity, size_t *length) {
    size_t n;
    if (!cbor_value_is_byte_string(v) || cbor_value_get_string_length(v, &n) != CborNoError ||
        n > capacity) {
        return false;
    }
    *length = n;
    return cbor_value_copy_byte_string(v, out, &n, v) == CborNoError;
}
static bool identifier(CborValue *v, char out[65]) {
    size_t n = 64U;
    if (!cbor_value_is_text_string(v) ||
        cbor_value_copy_text_string(v, out, &n, v) != CborNoError || n == 0U || n > 64U) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        if ((unsigned char)out[i] < 0x21U || (unsigned char)out[i] > 0x7eU) {
            return false;
        }
    }
    out[n] = '\0';
    return true;
}
static bool policy_valid(const companion_cota_policy_t *p) {
    if (p == NULL || memchr(p->environment, 0, sizeof(p->environment)) == NULL ||
        memchr(p->channel, 0, sizeof(p->channel)) == NULL) {
        return false;
    }
    if ((strcmp(p->environment, "development") != 0 && strcmp(p->environment, "release") != 0) ||
        (strcmp(p->channel, "development") != 0 && strcmp(p->channel, "beta") != 0 &&
         strcmp(p->channel, "stable") != 0)) {
        return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (memchr(p->hardware[i], 0, 65U) == NULL || p->hardware[i][0] == 0 ||
            memchr(p->current_version[i], 0, 65U) == NULL || p->current_version[i][0] == 0 ||
            (p->keys[i].enabled && (p->keys[i].id_bytes == 0U || p->keys[i].id_bytes > 32U))) {
            return false;
        }
    }
    return !(p->keys[0].enabled && p->keys[1].enabled &&
             p->keys[0].id_bytes == p->keys[1].id_bytes &&
             memcmp(p->keys[0].id, p->keys[1].id, p->keys[0].id_bytes) == 0);
}
static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t result = 0U;
    for (size_t i = 0U; i < length; ++i) {
        result |= bytes[i];
    }
    return result != 0U;
}

void companion_cota_package_verifier_abort(companion_cota_package_verifier_t *verifier) {
    if (verifier != NULL) {
        mbedtls_sha256_free(&verifier->outer_hash);
        for (unsigned i = 0U; i < 2U; ++i) {
            mbedtls_sha256_free(&verifier->image_hash[i]);
        }
        memset(verifier, 0, sizeof(*verifier));
    }
}

static companion_cota_result_t
verifier_begin(companion_cota_package_verifier_t *verifier, companion_cota_read_fn read,
               void *context, uint32_t total, const uint8_t expected_outer_sha256[32],
               const companion_cota_policy_t *policy,
               const companion_cota_successor_anchor_t *anchor, companion_cota_workspace_t *w) {
    if (verifier == NULL || verifier->active || read == NULL || w == NULL ||
        !policy_valid(policy) || total <= 8192U || total > COMPANION_COTA_MAX_PACKAGE_BYTES ||
        (expected_outer_sha256 != NULL && !nonzero(expected_outer_sha256, 32U))) {
        return COMPANION_COTA_INVALID_INPUT;
    }
    uint8_t header[32];
    if (!read(context, 0, header, sizeof(header))) {
        return COMPANION_COTA_READ_FAILED;
    }
    const uint32_t envelope_bytes = le32(header + 16U);
    if (memcmp(header, "COTA\1\0\40\0", 8U) != 0 || le32(header + 8U) != total ||
        le32(header + 12U) != 32U || le32(header + 20U) != 8192U || le32(header + 24U) != 0U ||
        le32(header + 28U) != 0U || envelope_bytes == 0U || envelope_bytes > sizeof(w->envelope)) {
        return COMPANION_COTA_BAD_HEADER;
    }
    if (!read(context, 32U, w->envelope, envelope_bytes)) {
        return COMPANION_COTA_READ_FAILED;
    }
    CborParser parser;
    CborValue root, array, map;
    CborTag tag;
    uint8_t protected[64], signature[64], kid[32];
    size_t protected_bytes, payload_bytes, signature_bytes, kid_bytes;
    if (!parse(w->envelope, envelope_bytes, &parser, &root) || !cbor_value_is_tag(&root) ||
        cbor_value_get_tag(&root, &tag) != CborNoError || tag != 18U ||
        cbor_value_advance_fixed(&root) != CborNoError || !container(&root, &array, false, 4U) ||
        !bytestring(&array, protected, sizeof(protected), &protected_bytes) ||
        !container(&array, &map, true, 0U) || !leave(&array, &map) ||
        !bytestring(&array, w->payload, sizeof(w->payload), &payload_bytes) ||
        !bytestring(&array, signature, sizeof(signature), &signature_bytes) ||
        signature_bytes != 64U || !leave(&root, &array)) {
        return COMPANION_COTA_BAD_CBOR;
    }
    if (!parse(protected, protected_bytes, &parser, &root) || !container(&root, &map, true, 2U) ||
        !equal_number(&map, 1U) || !cbor_value_is_negative_integer(&map)) {
        return COMPANION_COTA_BAD_CBOR;
    }
    int64_t algorithm;
    if (cbor_value_get_int64_checked(&map, &algorithm) != CborNoError || algorithm != -7 ||
        cbor_value_advance_fixed(&map) != CborNoError || !equal_number(&map, 4U) ||
        !bytestring(&map, kid, sizeof(kid), &kid_bytes) || kid_bytes == 0U || !leave(&root, &map)) {
        return COMPANION_COTA_BAD_CBOR;
    }
    const companion_cota_key_t *key = NULL;
    for (unsigned i = 0; i < 2; ++i) {
        if (policy->keys[i].enabled && policy->keys[i].id_bytes == kid_bytes &&
            memcmp(policy->keys[i].id, kid, kid_bytes) == 0) {
            key = &policy->keys[i];
        }
    }
    if (key == NULL) {
        return COMPANION_COTA_KEY_REJECTED;
    }
    CborEncoder encoder, signature_array;
    cbor_encoder_init(&encoder, w->sig_structure, sizeof(w->sig_structure), 0);
    if (cbor_encoder_create_array(&encoder, &signature_array, 4U) != CborNoError ||
        cbor_encode_text_stringz(&signature_array, "Signature1") != CborNoError ||
        cbor_encode_byte_string(&signature_array, protected, protected_bytes) != CborNoError ||
        cbor_encode_byte_string(&signature_array, (const uint8_t *)"", 0) != CborNoError ||
        cbor_encode_byte_string(&signature_array, w->payload, payload_bytes) != CborNoError ||
        cbor_encoder_close_container_checked(&encoder, &signature_array) != CborNoError) {
        return COMPANION_COTA_BAD_CBOR;
    }
    uint8_t digest[32];
    if (mbedtls_sha256(w->sig_structure, cbor_encoder_get_buffer_size(&encoder, w->sig_structure),
                       digest, 0) != 0 ||
        !companion_cota_verify_es256(key->public_key, 65U, digest, 32U, signature, 64U)) {
        return COMPANION_COTA_SIGNATURE_REJECTED;
    }
    companion_cota_manifest_t candidate = {0};
    char environment[65], channel[65];
    if (!parse(w->payload, payload_bytes, &parser, &root) || !container(&root, &map, true, 6U) ||
        !equal_number(&map, 1U) ||
        !equal_number(&map, anchor == NULL ? 1U : COMPANION_COTA_SUCCESSOR_MANIFEST_VERSION) ||
        !equal_number(&map, 2U) || !identifier(&map, candidate.release_id) ||
        !equal_number(&map, 3U) || !identifier(&map, environment) || !equal_number(&map, 4U) ||
        !identifier(&map, channel) || !equal_number(&map, 5U) || !equal_number(&map, 1U) ||
        !equal_number(&map, 6U) || !container(&map, &array, false, 2U)) {
        return COMPANION_COTA_BAD_CBOR;
    }
    if (strcmp(environment, policy->environment) != 0 || strcmp(channel, policy->channel) != 0) {
        return COMPANION_COTA_POLICY_REJECTED;
    }
    uint32_t offset = 8192U;
    for (unsigned i = 0; i < 2; ++i) {
        CborValue image;
        companion_cota_image_t *out = &candidate.images[i];
        size_t hash_bytes;
        if (!container(&array, &image, true, 8U) || !equal_number(&image, 1U) ||
            !equal_number(&image, i + 1U) || !equal_number(&image, 2U) ||
            !identifier(&image, out->hardware) || !equal_number(&image, 3U) ||
            !identifier(&image, out->from_version) || !equal_number(&image, 4U) ||
            !identifier(&image, out->to_version) || !equal_number(&image, 5U) ||
            !number(&image, &out->security_counter) || !equal_number(&image, 6U) ||
            !number(&image, &out->offset) || !equal_number(&image, 7U) ||
            !number(&image, &out->bytes) || !equal_number(&image, 8U) ||
            !bytestring(&image, out->sha256, 32U, &hash_bytes) || hash_bytes != 32U ||
            !leave(&array, &image)) {
            return COMPANION_COTA_BAD_CBOR;
        }
        if (strcmp(out->hardware, policy->hardware[i]) != 0 ||
            strcmp(out->from_version, policy->current_version[i]) != 0 ||
            strcmp(out->from_version, out->to_version) == 0 ||
            out->security_counter <= policy->rollback_floor[i]) {
            return COMPANION_COTA_POLICY_REJECTED;
        }
        if (out->offset != offset || out->bytes == 0U ||
            out->bytes > (i == 0U ? 832U * 1024U : 5U * 1024U * 1024U) || offset > total ||
            out->bytes > total - offset) {
            return COMPANION_COTA_IMAGE_REJECTED;
        }
        offset += out->bytes;
        if (i == 0U) {
            offset = (offset + 511U) & ~511U;
        }
    }
    if (!leave(&map, &array) || !leave(&root, &map) || offset != total) {
        return COMPANION_COTA_BAD_CBOR;
    }
    if (!companion_cota_successor_release_allowed(
            candidate.release_id, anchor, policy->rollback_floor, candidate.images[0].sha256,
            candidate.images[1].sha256, package_sha256)) {
        return COMPANION_COTA_POLICY_REJECTED;
    }
    if (mbedtls_sha256(w->payload, payload_bytes, candidate.manifest_sha256, 0) != 0) {
        return COMPANION_COTA_SIGNATURE_REJECTED;
    }
    memset(verifier, 0, sizeof(*verifier));
    verifier->read = read;
    verifier->context = context;
    verifier->workspace = w;
    verifier->candidate = candidate;
    verifier->total = total;
    verifier->envelope_end = 32U + envelope_bytes;
    verifier->check_outer = expected_outer_sha256 != NULL;
    if (expected_outer_sha256 != NULL) {
        memcpy(verifier->expected_outer_sha256, expected_outer_sha256, 32U);
    }
    mbedtls_sha256_init(&verifier->outer_hash);
    for (unsigned i = 0U; i < 2U; ++i) {
        mbedtls_sha256_init(&verifier->image_hash[i]);
    }
    verifier->active = true;
    if ((verifier->check_outer && mbedtls_sha256_starts(&verifier->outer_hash, 0) != 0) ||
        mbedtls_sha256_starts(&verifier->image_hash[0], 0) != 0 ||
        mbedtls_sha256_starts(&verifier->image_hash[1], 0) != 0) {
        companion_cota_package_verifier_abort(verifier);
        return COMPANION_COTA_SIGNATURE_REJECTED;
    }
    return COMPANION_COTA_OK;
}

static bool zero_overlap(const uint8_t *bytes, uint32_t chunk_start, uint32_t chunk_end,
                         uint32_t span_start, uint32_t span_end) {
    const uint32_t start = chunk_start > span_start ? chunk_start : span_start;
    const uint32_t end = chunk_end < span_end ? chunk_end : span_end;
    for (uint32_t offset = start; offset < end; ++offset) {
        if (bytes[offset - chunk_start] != 0U) {
            return false;
        }
    }
    return true;
}

static bool hash_overlap(mbedtls_sha256_context *hash, const uint8_t *bytes, uint32_t chunk_start,
                         uint32_t chunk_end, uint32_t span_start, uint32_t span_end) {
    const uint32_t start = chunk_start > span_start ? chunk_start : span_start;
    const uint32_t end = chunk_end < span_end ? chunk_end : span_end;
    return start >= end ||
           mbedtls_sha256_update(hash, bytes + start - chunk_start, end - start) == 0;
}

companion_cota_result_t companion_cota_package_verifier_begin(
    companion_cota_package_verifier_t *verifier, companion_cota_read_fn read, void *context,
    uint32_t total, const uint8_t expected_outer_sha256[32], const companion_cota_policy_t *policy,
    companion_cota_workspace_t *workspace) {
    return verifier_begin(verifier, read, context, total, expected_outer_sha256, policy, NULL,
                          workspace);
}

companion_cota_result_t companion_cota_successor_package_verifier_begin(
    companion_cota_package_verifier_t *verifier, companion_cota_read_fn read, void *context,
    uint32_t total, const uint8_t expected_outer_sha256[32], const companion_cota_policy_t *policy,
    const companion_cota_successor_anchor_t *anchor, companion_cota_workspace_t *workspace) {
    return anchor == NULL || expected_outer_sha256 == NULL
               ? COMPANION_COTA_INVALID_INPUT
               : verifier_begin(verifier, read, context, total, expected_outer_sha256, policy,
                                anchor, workspace);
}

companion_cota_result_t
companion_cota_package_verifier_step(companion_cota_package_verifier_t *verifier, bool *complete,
                                     companion_cota_manifest_t *manifest) {
    uint8_t digest[32];
    const companion_cota_manifest_t *candidate;
    uint32_t start, end, bytes;
    if (verifier == NULL || !verifier->active || complete == NULL || manifest == NULL ||
        verifier->workspace == NULL || verifier->read == NULL ||
        verifier->checked >= verifier->total) {
        return COMPANION_COTA_INVALID_INPUT;
    }
    *complete = false;
    candidate = &verifier->candidate;
    start = verifier->checked;
    bytes = verifier->total - start;
    if (bytes > COMPANION_COTA_VERIFY_STEP_BYTES) {
        bytes = COMPANION_COTA_VERIFY_STEP_BYTES;
    }
    end = start + bytes;
    uint8_t *const chunk = verifier->workspace->payload;
    if (!verifier->read(verifier->context, start, chunk, bytes)) {
        companion_cota_package_verifier_abort(verifier);
        return COMPANION_COTA_READ_FAILED;
    }
    if (!zero_overlap(chunk, start, end, verifier->envelope_end, 8192U) ||
        !zero_overlap(chunk, start, end, candidate->images[0].offset + candidate->images[0].bytes,
                      candidate->images[1].offset)) {
        companion_cota_package_verifier_abort(verifier);
        return COMPANION_COTA_IMAGE_REJECTED;
    }
    if ((verifier->check_outer &&
         mbedtls_sha256_update(&verifier->outer_hash, chunk, bytes) != 0) ||
        !hash_overlap(&verifier->image_hash[0], chunk, start, end, candidate->images[0].offset,
                      candidate->images[0].offset + candidate->images[0].bytes) ||
        !hash_overlap(&verifier->image_hash[1], chunk, start, end, candidate->images[1].offset,
                      candidate->images[1].offset + candidate->images[1].bytes)) {
        companion_cota_package_verifier_abort(verifier);
        return COMPANION_COTA_IMAGE_REJECTED;
    }
    verifier->checked = end;
    if (end != verifier->total) {
        return COMPANION_COTA_OK;
    }
    for (unsigned i = 0U; i < 2U; ++i) {
        if (mbedtls_sha256_finish(&verifier->image_hash[i], digest) != 0 ||
            memcmp(candidate->images[i].sha256, digest, 32U) != 0) {
            companion_cota_package_verifier_abort(verifier);
            return COMPANION_COTA_IMAGE_REJECTED;
        }
    }
    if (verifier->check_outer && (mbedtls_sha256_finish(&verifier->outer_hash, digest) != 0 ||
                                  memcmp(verifier->expected_outer_sha256, digest, 32U) != 0)) {
        companion_cota_package_verifier_abort(verifier);
        return COMPANION_COTA_PACKAGE_HASH_REJECTED;
    }
    *manifest = *candidate;
    *complete = true;
    companion_cota_package_verifier_abort(verifier);
    return COMPANION_COTA_OK;
}

companion_cota_result_t companion_cota_package_verify(companion_cota_read_fn read, void *context,
                                                      uint32_t total,
                                                      const companion_cota_policy_t *policy,
                                                      companion_cota_workspace_t *workspace,
                                                      companion_cota_manifest_t *manifest) {
    companion_cota_package_verifier_t verifier = {0};
    companion_cota_result_t result;
    bool complete = false;
    if (manifest == NULL) {
        return COMPANION_COTA_INVALID_INPUT;
    }
    result = companion_cota_package_verifier_begin(&verifier, read, context, total, NULL, policy,
                                                   workspace);
    while (result == COMPANION_COTA_OK && !complete) {
        result = companion_cota_package_verifier_step(&verifier, &complete, manifest);
    }
    return result;
}
