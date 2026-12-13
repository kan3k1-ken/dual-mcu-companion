#include "u5_cota_package.h"

#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

typedef struct {
    const uint8_t *data;
    size_t length;
    size_t position;
} cbor_cursor_t;

typedef enum { REGION_OK = 0, REGION_READ_FAILED, REGION_NONZERO } region_result_t;

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

/* Decode one canonical, definite-length CBOR head. */
static bool cbor_head(cbor_cursor_t *cursor, uint8_t *major, uint32_t *value) {
    uint8_t initial;
    uint8_t additional;

    if (cursor == NULL || cursor->data == NULL || major == NULL || value == NULL ||
        cursor->position >= cursor->length) {
        return false;
    }
    initial = cursor->data[cursor->position++];
    *major = (uint8_t)(initial >> 5U);
    additional = (uint8_t)(initial & 0x1fU);
    if (additional < 24U) {
        *value = additional;
        return true;
    }
    if (additional == 24U) {
        if (cursor->position > cursor->length || cursor->length - cursor->position < 1U ||
            cursor->data[cursor->position] < 24U) {
            return false;
        }
        *value = cursor->data[cursor->position++];
        return true;
    }
    if (additional == 25U) {
        if (cursor->position > cursor->length || cursor->length - cursor->position < 2U) {
            return false;
        }
        *value = ((uint32_t)cursor->data[cursor->position] << 8U) |
                 (uint32_t)cursor->data[cursor->position + 1U];
        cursor->position += 2U;
        return *value >= 256U;
    }
    if (additional == 26U) {
        if (cursor->position > cursor->length || cursor->length - cursor->position < 4U) {
            return false;
        }
        *value = ((uint32_t)cursor->data[cursor->position] << 24U) |
                 ((uint32_t)cursor->data[cursor->position + 1U] << 16U) |
                 ((uint32_t)cursor->data[cursor->position + 2U] << 8U) |
                 (uint32_t)cursor->data[cursor->position + 3U];
        cursor->position += 4U;
        return *value >= 65536U;
    }
    /* The COTA schema bounds every integer to uint32_t. An eight-byte head
     * therefore cannot have a representable canonical value here: values
     * through UINT32_MAX must use the four-byte form, and larger values are
     * outside the schema. */
    return false;
}

static bool cbor_uint(cbor_cursor_t *cursor, uint32_t *value) {
    uint8_t major;
    return cbor_head(cursor, &major, value) && major == 0U;
}

static bool cbor_expect_uint(cbor_cursor_t *cursor, uint32_t expected) {
    uint32_t value;
    return cbor_uint(cursor, &value) && value == expected;
}

static bool cbor_expect_negative_seven(cbor_cursor_t *cursor) {
    uint8_t major;
    uint32_t value;
    return cbor_head(cursor, &major, &value) && major == 1U && value == 6U;
}

static bool cbor_map(cbor_cursor_t *cursor, uint32_t expected_entries) {
    uint8_t major;
    uint32_t entries;
    return cbor_head(cursor, &major, &entries) && major == 5U && entries == expected_entries;
}

static bool cbor_array(cbor_cursor_t *cursor, uint32_t expected_entries) {
    uint8_t major;
    uint32_t entries;
    return cbor_head(cursor, &major, &entries) && major == 4U && entries == expected_entries;
}

static bool cbor_bytes(cbor_cursor_t *cursor, const uint8_t **bytes, size_t *length,
                       size_t maximum) {
    uint8_t major;
    uint32_t encoded_length;
    if (bytes == NULL || length == NULL || cursor == NULL || cursor->data == NULL ||
        !cbor_head(cursor, &major, &encoded_length) || major != 2U || encoded_length > maximum ||
        cursor->position > cursor->length || encoded_length > cursor->length - cursor->position) {
        return false;
    }
    *bytes = cursor->data + cursor->position;
    *length = encoded_length;
    cursor->position += encoded_length;
    return true;
}

static bool cbor_text_identifier(cbor_cursor_t *cursor, char *output, size_t output_capacity) {
    uint8_t major;
    uint32_t encoded_length;
    if (output == NULL || output_capacity < 2U || cursor == NULL || cursor->data == NULL ||
        !cbor_head(cursor, &major, &encoded_length) || major != 3U || encoded_length == 0U ||
        encoded_length > 64U || encoded_length > output_capacity - 1U ||
        cursor->position > cursor->length || encoded_length > cursor->length - cursor->position) {
        return false;
    }
    for (uint32_t i = 0U; i < encoded_length; ++i) {
        uint8_t value = cursor->data[cursor->position + i];
        if (value < 0x21U || value > 0x7eU) {
            return false;
        }
        output[i] = (char)value;
    }
    output[encoded_length] = '\0';
    cursor->position += encoded_length;
    return true;
}

static bool valid_identifier(const char *value, size_t capacity) {
    size_t length = 0U;
    if (value == NULL || capacity < 2U) {
        return false;
    }
    while (length < capacity && value[length] != '\0') {
        ++length;
    }
    if (length == 0U || length >= capacity || length > 64U) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        if ((uint8_t)value[i] < 0x21U || (uint8_t)value[i] > 0x7eU) {
            return false;
        }
    }
    return true;
}

static bool valid_policy(const companion_u5_cota_policy_t *policy) {
    if (policy == NULL || !valid_identifier(policy->environment, sizeof(policy->environment)) ||
        !valid_identifier(policy->channel, sizeof(policy->channel)) ||
        (strcmp(policy->environment, "development") != 0 &&
         strcmp(policy->environment, "release") != 0) ||
        (strcmp(policy->channel, "development") != 0 && strcmp(policy->channel, "beta") != 0 &&
         strcmp(policy->channel, "stable") != 0)) {
        return false;
    }

    bool populated = false;
    for (unsigned i = 0U; i < 2U; ++i) {
        if (!valid_identifier(policy->hardware[i], sizeof(policy->hardware[i])) ||
            !valid_identifier(policy->current_version[i], sizeof(policy->current_version[i]))) {
            return false;
        }
        if (policy->keys[i].enabled) {
            populated = true;
            if (policy->keys[i].id_bytes == 0U || policy->keys[i].id_bytes > 32U ||
                !companion_u5_cota_public_key_valid(policy->keys[i].public_key,
                                                    sizeof(policy->keys[i].public_key))) {
                return false;
            }
        }
    }
    if (!populated) {
        return false;
    }
    if (policy->keys[0].enabled && policy->keys[1].enabled) {
        if (policy->keys[0].id_bytes == policy->keys[1].id_bytes &&
            memcmp(policy->keys[0].id, policy->keys[1].id, policy->keys[0].id_bytes) == 0) {
            return false;
        }
        if (memcmp(policy->keys[0].public_key, policy->keys[1].public_key,
                   sizeof(policy->keys[0].public_key)) == 0) {
            return false;
        }
    }
    return true;
}

static bool hash_bytes(const uint8_t *bytes, size_t length,
                       uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]) {
    struct tc_sha256_state_struct state;
    uint8_t computed[COMPANION_U5_COTA_HASH_BYTES];
    if (bytes == NULL || digest == NULL || length == 0U ||
        tc_sha256_init(&state) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&state, bytes, length) != TC_CRYPTO_SUCCESS ||
        tc_sha256_final(computed, &state) != TC_CRYPTO_SUCCESS) {
        return false;
    }
    memcpy(digest, computed, sizeof(computed));
    return true;
}

static bool append_byte(uint8_t *output, size_t capacity, size_t *used, uint8_t value) {
    if (output == NULL || used == NULL || *used >= capacity) {
        return false;
    }
    output[(*used)++] = value;
    return true;
}

static bool append_bytes(uint8_t *output, size_t capacity, size_t *used, const uint8_t *bytes,
                         size_t length) {
    if (output == NULL || used == NULL || bytes == NULL || *used > capacity ||
        length > capacity - *used) {
        return false;
    }
    memcpy(output + *used, bytes, length);
    *used += length;
    return true;
}

static bool append_cbor_bytes(uint8_t *output, size_t capacity, size_t *used, const uint8_t *bytes,
                              size_t length) {
    if (length < 24U) {
        if (!append_byte(output, capacity, used, (uint8_t)(0x40U + length))) {
            return false;
        }
    } else if (length <= 0xffU) {
        if (!append_byte(output, capacity, used, 0x58U) ||
            !append_byte(output, capacity, used, (uint8_t)length)) {
            return false;
        }
    } else if (length <= 0xffffU) {
        if (!append_byte(output, capacity, used, 0x59U) ||
            !append_byte(output, capacity, used, (uint8_t)(length >> 8U)) ||
            !append_byte(output, capacity, used, (uint8_t)length)) {
            return false;
        }
    } else if (length <= UINT32_MAX) {
        if (!append_byte(output, capacity, used, 0x5aU) ||
            !append_byte(output, capacity, used, (uint8_t)(length >> 24U)) ||
            !append_byte(output, capacity, used, (uint8_t)(length >> 16U)) ||
            !append_byte(output, capacity, used, (uint8_t)(length >> 8U)) ||
            !append_byte(output, capacity, used, (uint8_t)length)) {
            return false;
        }
    } else {
        return false;
    }
    return append_bytes(output, capacity, used, bytes, length);
}

static bool build_signature_structure(const uint8_t *protected_bytes, size_t protected_length,
                                      const uint8_t *payload, size_t payload_length,
                                      uint8_t output[4200], size_t *output_length) {
    static const uint8_t context[] = "Signature1";
    size_t used = 0U;
    if (protected_bytes == NULL || payload == NULL || output == NULL || output_length == NULL ||
        protected_length > 64U || payload_length > COMPANION_U5_COTA_MAX_ENVELOPE_BYTES ||
        !append_byte(output, 4200U, &used, 0x84U) || !append_byte(output, 4200U, &used, 0x6aU) ||
        !append_bytes(output, 4200U, &used, context, sizeof(context) - 1U) ||
        !append_cbor_bytes(output, 4200U, &used, protected_bytes, protected_length) ||
        !append_byte(output, 4200U, &used, 0x40U) ||
        !append_cbor_bytes(output, 4200U, &used, payload, payload_length)) {
        return false;
    }
    *output_length = used;
    return true;
}

static region_result_t zero_region(companion_u5_cota_read_fn read, void *context, uint32_t start,
                                   uint32_t end, uint8_t scratch[512]) {
    if (read == NULL || scratch == NULL || start > end) {
        return REGION_READ_FAILED;
    }
    while (start < end) {
        uint32_t remaining = end - start;
        size_t count = remaining < 512U ? (size_t)remaining : 512U;
        if (!read(context, start, scratch, count)) {
            return REGION_READ_FAILED;
        }
        for (size_t i = 0U; i < count; ++i) {
            if (scratch[i] != 0U) {
                return REGION_NONZERO;
            }
        }
        start += (uint32_t)count;
    }
    return REGION_OK;
}

static companion_u5_cota_result_t
verify_metadata(companion_u5_cota_read_fn read, void *context, uint32_t package_bytes,
                const companion_u5_cota_policy_t *policy, companion_u5_cota_workspace_t *workspace,
                companion_u5_cota_manifest_t *manifest, uint32_t *verified_envelope) {
    uint8_t header[COMPANION_U5_COTA_HEADER_BYTES];
    uint32_t envelope_bytes;
    const uint8_t *protected_bytes;
    const uint8_t *payload_bytes;
    const uint8_t *signature;
    const uint8_t *kid_bytes;
    size_t protected_length;
    size_t payload_length;
    size_t signature_length;
    uint8_t kid[32];
    size_t kid_length;
    const companion_u5_cota_key_t *key = NULL;
    cbor_cursor_t cursor;
    cbor_cursor_t protected_cursor;
    cbor_cursor_t payload_cursor;
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    size_t signature_structure_length;
    companion_u5_cota_manifest_t candidate = {0};
    uint32_t expected_offset = COMPANION_U5_COTA_DATA_OFFSET;

    if (read == NULL || workspace == NULL || manifest == NULL || !valid_policy(policy) ||
        package_bytes <= COMPANION_U5_COTA_DATA_OFFSET ||
        package_bytes > COMPANION_U5_COTA_MAX_PACKAGE_BYTES) {
        return COMPANION_U5_COTA_INVALID_INPUT;
    }
    if (!read(context, 0U, header, sizeof(header))) {
        return COMPANION_U5_COTA_READ_FAILED;
    }
    envelope_bytes = read_le32(header + 16U);
    if (memcmp(header, "COTA\x01\x00\x20\x00", 8U) != 0 ||
        read_le32(header + 8U) != package_bytes || read_le32(header + 12U) != 32U ||
        read_le32(header + 20U) != COMPANION_U5_COTA_DATA_OFFSET || read_le32(header + 24U) != 0U ||
        read_le32(header + 28U) != 0U || envelope_bytes == 0U ||
        envelope_bytes > COMPANION_U5_COTA_MAX_ENVELOPE_BYTES ||
        envelope_bytes > COMPANION_U5_COTA_DATA_OFFSET - COMPANION_U5_COTA_HEADER_BYTES) {
        return COMPANION_U5_COTA_BAD_HEADER;
    }
    if (!read(context, COMPANION_U5_COTA_HEADER_BYTES, workspace->envelope, envelope_bytes)) {
        return COMPANION_U5_COTA_READ_FAILED;
    }

    cursor = (cbor_cursor_t){workspace->envelope, envelope_bytes, 0U};
    uint8_t major;
    uint32_t tag;
    if (!cbor_head(&cursor, &major, &tag) || major != 6U || tag != 18U ||
        !cbor_array(&cursor, 4U) ||
        !cbor_bytes(&cursor, &protected_bytes, &protected_length, 64U) || !cbor_map(&cursor, 0U) ||
        !cbor_bytes(&cursor, &payload_bytes, &payload_length,
                    COMPANION_U5_COTA_MAX_ENVELOPE_BYTES) ||
        !cbor_bytes(&cursor, &signature, &signature_length, COMPANION_U5_COTA_SIGNATURE_BYTES) ||
        signature_length != COMPANION_U5_COTA_SIGNATURE_BYTES || cursor.position != cursor.length) {
        return COMPANION_U5_COTA_BAD_CBOR;
    }
    memcpy(workspace->payload, payload_bytes, payload_length);

    protected_cursor = (cbor_cursor_t){protected_bytes, protected_length, 0U};
    if (!cbor_map(&protected_cursor, 2U) || !cbor_expect_uint(&protected_cursor, 1U) ||
        !cbor_expect_negative_seven(&protected_cursor) ||
        !cbor_expect_uint(&protected_cursor, 4U) ||
        !cbor_bytes(&protected_cursor, &kid_bytes, &kid_length, sizeof(kid)) || kid_length == 0U ||
        kid_length > sizeof(kid) || protected_cursor.position != protected_cursor.length) {
        return COMPANION_U5_COTA_BAD_CBOR;
    }
    memcpy(kid, kid_bytes, kid_length);
    for (unsigned i = 0U; i < 2U; ++i) {
        if (policy->keys[i].enabled && policy->keys[i].id_bytes == kid_length &&
            memcmp(policy->keys[i].id, kid, kid_length) == 0) {
            key = &policy->keys[i];
        }
    }
    if (key == NULL) {
        return COMPANION_U5_COTA_KEY_REJECTED;
    }
    if (!build_signature_structure(protected_cursor.data, protected_length, workspace->payload,
                                   payload_length, workspace->sig_structure,
                                   &signature_structure_length) ||
        !hash_bytes(workspace->sig_structure, signature_structure_length, digest) ||
        !companion_u5_cota_verify_es256(key->public_key, sizeof(key->public_key), digest,
                                        sizeof(digest), signature, signature_length)) {
        return COMPANION_U5_COTA_SIGNATURE_REJECTED;
    }

    payload_cursor = (cbor_cursor_t){workspace->payload, payload_length, 0U};
    if (!cbor_map(&payload_cursor, 6U) || !cbor_expect_uint(&payload_cursor, 1U) ||
        !cbor_expect_uint(&payload_cursor, 1U) || !cbor_expect_uint(&payload_cursor, 2U) ||
        !cbor_text_identifier(&payload_cursor, candidate.release_id,
                              sizeof(candidate.release_id)) ||
        !cbor_expect_uint(&payload_cursor, 3U) ||
        !cbor_text_identifier(&payload_cursor, candidate.environment,
                              sizeof(candidate.environment)) ||
        !cbor_expect_uint(&payload_cursor, 4U) ||
        !cbor_text_identifier(&payload_cursor, candidate.channel, sizeof(candidate.channel)) ||
        !cbor_expect_uint(&payload_cursor, 5U) || !cbor_expect_uint(&payload_cursor, 1U) ||
        !cbor_expect_uint(&payload_cursor, 6U) || !cbor_array(&payload_cursor, 2U)) {
        return COMPANION_U5_COTA_BAD_CBOR;
    }
    if (strcmp(candidate.environment, policy->environment) != 0 ||
        strcmp(candidate.channel, policy->channel) != 0) {
        return COMPANION_U5_COTA_POLICY_REJECTED;
    }

    for (unsigned i = 0U; i < 2U; ++i) {
        companion_u5_cota_image_t *image = &candidate.images[i];
        const uint8_t *hash;
        size_t hash_length;
        uint32_t image_limit =
            i == 0U ? COMPANION_U5_COTA_MAX_U5_IMAGE_BYTES : COMPANION_U5_COTA_MAX_S3_IMAGE_BYTES;
        if (!cbor_map(&payload_cursor, 8U) || !cbor_expect_uint(&payload_cursor, 1U) ||
            !cbor_expect_uint(&payload_cursor, i + 1U) || !cbor_expect_uint(&payload_cursor, 2U) ||
            !cbor_text_identifier(&payload_cursor, image->hardware, sizeof(image->hardware)) ||
            !cbor_expect_uint(&payload_cursor, 3U) ||
            !cbor_text_identifier(&payload_cursor, image->from_version,
                                  sizeof(image->from_version)) ||
            !cbor_expect_uint(&payload_cursor, 4U) ||
            !cbor_text_identifier(&payload_cursor, image->to_version, sizeof(image->to_version)) ||
            !cbor_expect_uint(&payload_cursor, 5U) ||
            !cbor_uint(&payload_cursor, &image->security_counter) ||
            !cbor_expect_uint(&payload_cursor, 6U) || !cbor_uint(&payload_cursor, &image->offset) ||
            !cbor_expect_uint(&payload_cursor, 7U) || !cbor_uint(&payload_cursor, &image->bytes) ||
            !cbor_expect_uint(&payload_cursor, 8U) ||
            !cbor_bytes(&payload_cursor, &hash, &hash_length, COMPANION_U5_COTA_HASH_BYTES) ||
            hash_length != COMPANION_U5_COTA_HASH_BYTES) {
            return COMPANION_U5_COTA_BAD_CBOR;
        }
        memcpy(image->sha256, hash, sizeof(image->sha256));
        if (strcmp(image->from_version, policy->current_version[i]) != 0) {
            return COMPANION_U5_COTA_SOURCE_VERSION_MISMATCH;
        }
        if (strcmp(image->hardware, policy->hardware[i]) != 0 ||
            strcmp(image->from_version, image->to_version) == 0 ||
            image->security_counter <= policy->rollback_floor[i] || image->bytes == 0U ||
            image->bytes > image_limit || image->offset != expected_offset ||
            image->offset > package_bytes || image->bytes > package_bytes - image->offset) {
            return COMPANION_U5_COTA_POLICY_REJECTED;
        }
        if (image->bytes > UINT32_MAX - expected_offset) {
            return COMPANION_U5_COTA_IMAGE_REJECTED;
        }
        expected_offset += image->bytes;
        if (i == 0U) {
            if (expected_offset > UINT32_MAX - 511U) {
                return COMPANION_U5_COTA_IMAGE_REJECTED;
            }
            expected_offset = (expected_offset + 511U) & ~511U;
        }
    }
    if (payload_cursor.position != payload_cursor.length || expected_offset != package_bytes) {
        return COMPANION_U5_COTA_BAD_CBOR;
    }

    if (!hash_bytes(workspace->payload, payload_length, candidate.manifest_sha256)) {
        return COMPANION_U5_COTA_SIGNATURE_REJECTED;
    }
    *verified_envelope = envelope_bytes;
    *manifest = candidate;
    return COMPANION_U5_COTA_OK;
}

companion_u5_cota_result_t
companion_u5_cota_package_verify(companion_u5_cota_read_fn read, void *context,
                                 uint32_t package_bytes, const companion_u5_cota_policy_t *policy,
                                 companion_u5_cota_workspace_t *workspace,
                                 companion_u5_cota_manifest_t *manifest) {
    companion_u5_cota_manifest_t candidate;
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    uint32_t envelope_bytes;
    if (manifest == NULL)
        return COMPANION_U5_COTA_INVALID_INPUT;
    companion_u5_cota_result_t result = verify_metadata(read, context, package_bytes, policy,
                                                        workspace, &candidate, &envelope_bytes);
    if (result != COMPANION_U5_COTA_OK)
        return result;
    region_result_t region =
        zero_region(read, context, COMPANION_U5_COTA_HEADER_BYTES + envelope_bytes,
                    COMPANION_U5_COTA_DATA_OFFSET, workspace->hash_scratch);
    if (region == REGION_READ_FAILED) {
        return COMPANION_U5_COTA_READ_FAILED;
    }
    if (region == REGION_NONZERO) {
        return COMPANION_U5_COTA_IMAGE_REJECTED;
    }
    region = zero_region(read, context, candidate.images[0].offset + candidate.images[0].bytes,
                         candidate.images[1].offset, workspace->hash_scratch);
    if (region == REGION_READ_FAILED) {
        return COMPANION_U5_COTA_READ_FAILED;
    }
    if (region == REGION_NONZERO) {
        return COMPANION_U5_COTA_IMAGE_REJECTED;
    }
    for (unsigned i = 0U; i < 2U; ++i) {
        if (!companion_u5_cota_hash_region(read, context, package_bytes, candidate.images[i].offset,
                                           candidate.images[i].bytes, digest)) {
            return COMPANION_U5_COTA_READ_FAILED;
        }
        if (memcmp(candidate.images[i].sha256, digest, sizeof(digest)) != 0) {
            return COMPANION_U5_COTA_IMAGE_REJECTED;
        }
    }
    *manifest = candidate;
    return COMPANION_U5_COTA_OK;
}

void companion_u5_cota_stream_abort(companion_u5_cota_stream_t *s) {
    if (s != NULL)
        memset(s, 0, sizeof(*s));
}
static bool stream_fail(companion_u5_cota_stream_t *s, companion_u5_cota_result_t result) {
    s->active = false;
    s->complete = false;
    s->result = result;
    memset(&s->candidate, 0, sizeof(s->candidate));
    return false;
}
bool companion_u5_cota_stream_init(companion_u5_cota_stream_t *s, uint32_t bytes,
                                   const uint8_t expected[32],
                                   const companion_u5_cota_policy_t *policy,
                                   companion_u5_cota_workspace_t *workspace) {
    if (s == NULL || s->active || s->complete || expected == NULL || workspace == NULL ||
        bytes <= COMPANION_U5_COTA_DATA_OFFSET || bytes > COMPANION_U5_COTA_MAX_PACKAGE_BYTES ||
        !valid_policy(policy))
        return false;
    uint8_t bits = 0U;
    for (unsigned i = 0U; i < 32U; ++i)
        bits |= expected[i];
    if (bits == 0U)
        return false;
    memset(s, 0, sizeof(*s));
    s->policy = policy;
    s->workspace = workspace;
    s->bytes = bytes;
    memcpy(s->expected, expected, sizeof(s->expected));
    if (tc_sha256_init(&s->outer) != TC_CRYPTO_SUCCESS ||
        tc_sha256_init(&s->images[0]) != TC_CRYPTO_SUCCESS ||
        tc_sha256_init(&s->images[1]) != TC_CRYPTO_SUCCESS)
        return stream_fail(s, COMPANION_U5_COTA_INVALID_INPUT);
    s->active = true;
    return true;
}
static bool metadata_read(void *context, uint32_t offset, uint8_t *out, size_t length) {
    companion_u5_cota_stream_t *s = context;
    if (offset == 0U && length == sizeof(s->header)) {
        memcpy(out, s->header, length);
        return true;
    }
    if (offset == 32U && length == s->envelope_bytes) {
        /* verify_metadata reads into the same exclusive envelope buffer. */
        if (out != s->workspace->envelope)
            memmove(out, s->workspace->envelope, length);
        return true;
    }
    return false;
}
static bool stream_header(companion_u5_cota_stream_t *s) {
    const uint8_t *p = s->header;
    s->envelope_bytes = read_le32(p + 16U);
    return memcmp(p, "COTA\x01\x00\x20\x00", 8U) == 0 && read_le32(p + 8U) == s->bytes &&
           read_le32(p + 12U) == 32U && read_le32(p + 20U) == COMPANION_U5_COTA_DATA_OFFSET &&
           read_le32(p + 24U) == 0U && read_le32(p + 28U) == 0U && s->envelope_bytes > 0U &&
           s->envelope_bytes <= COMPANION_U5_COTA_MAX_ENVELOPE_BYTES;
}
static bool stream_data(companion_u5_cota_stream_t *s, uint32_t offset, const uint8_t *data,
                        size_t length) {
    /* Split at the at-most-four image/padding boundaries, never scan the whole
     * container or
     * make another transport request from this feed. */
    while (length != 0U) {
        uint32_t end = s->bytes;
        int image_index = -1;
        for (unsigned i = 0U; i < 2U; ++i) {
            const companion_u5_cota_image_t *image = &s->candidate.images[i];
            if (offset < image->offset) {
                end = image->offset;
                break;
            }
            if (offset < image->offset + image->bytes) {
                end = image->offset + image->bytes;
                image_index = (int)i;
                break;
            }
        }
        size_t count = length < end - offset ? length : end - offset;
        if (count == 0U)
            return false;
        if (image_index < 0) {
            for (size_t i = 0U; i < count; ++i)
                if (data[i] != 0U)
                    return false;
        } else if (tc_sha256_update(&s->images[image_index], data, count) != TC_CRYPTO_SUCCESS) {
            return false;
        }
        offset += (uint32_t)count;
        data += count;
        length -= count;
    }
    return true;
}
static bool stream_finish(companion_u5_cota_stream_t *s) {
    uint8_t digest[32];
    if (!s->metadata_verified || tc_sha256_final(digest, &s->outer) != TC_CRYPTO_SUCCESS ||
        memcmp(digest, s->expected, sizeof(digest)) != 0)
        return stream_fail(s, COMPANION_U5_COTA_IMAGE_REJECTED);
    for (unsigned i = 0U; i < 2U; ++i)
        if (tc_sha256_final(digest, &s->images[i]) != TC_CRYPTO_SUCCESS ||
            memcmp(digest, s->candidate.images[i].sha256, sizeof(digest)) != 0)
            return stream_fail(s, COMPANION_U5_COTA_IMAGE_REJECTED);
    s->complete = true;
    s->active = false;
    s->result = COMPANION_U5_COTA_OK;
    return true;
}
bool companion_u5_cota_stream_feed(companion_u5_cota_stream_t *s, uint32_t offset,
                                   const uint8_t *data, size_t length) {
    if (s == NULL || !s->active)
        return false;
    if (data == NULL || length == 0U || length > 512U || offset != s->consumed ||
        offset >= s->bytes || length > s->bytes - offset)
        return stream_fail(s, COMPANION_U5_COTA_INVALID_INPUT);
    if (tc_sha256_update(&s->outer, data, length) != TC_CRYPTO_SUCCESS)
        return stream_fail(s, COMPANION_U5_COTA_IMAGE_REJECTED);
    while (length != 0U) {
        if (s->consumed < 32U) {
            size_t count = length < 32U - s->consumed ? length : 32U - s->consumed;
            memcpy(s->header + s->consumed, data, count);
            s->consumed += (uint32_t)count;
            data += count;
            length -= count;
            if (s->consumed == 32U && !stream_header(s))
                return stream_fail(s, COMPANION_U5_COTA_BAD_HEADER);
        } else if (!s->metadata_verified) {
            uint32_t remaining = 32U + s->envelope_bytes - s->consumed;
            size_t count = length < remaining ? length : remaining;
            memcpy(s->workspace->envelope + s->consumed - 32U, data, count);
            s->consumed += (uint32_t)count;
            data += count;
            length -= count;
            if (s->consumed == 32U + s->envelope_bytes) {
                companion_u5_cota_result_t result =
                    verify_metadata(metadata_read, s, s->bytes, s->policy, s->workspace,
                                    &s->candidate, &s->envelope_bytes);
                if (result != COMPANION_U5_COTA_OK)
                    return stream_fail(s, result);
                s->metadata_verified = true;
            }
        } else {
            if (!stream_data(s, s->consumed, data, length))
                return stream_fail(s, COMPANION_U5_COTA_IMAGE_REJECTED);
            s->consumed += (uint32_t)length;
            length = 0U;
        }
    }
    return s->consumed != s->bytes || stream_finish(s);
}
bool companion_u5_cota_stream_take(companion_u5_cota_stream_t *s,
                                   companion_u5_cota_manifest_t *manifest) {
    if (s == NULL || manifest == NULL || !s->complete || s->result != COMPANION_U5_COTA_OK)
        return false;
    *manifest = s->candidate;
    companion_u5_cota_stream_abort(s);
    return true;
}
