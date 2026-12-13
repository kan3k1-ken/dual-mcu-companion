#include "u5_cota_trust_policy.h"
#include "u5_cota_crypto.h"

#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

#define TRUST_RECORD_MAGIC UINT32_C(0x54525331)
#define TRUST_RECORD_VERSION UINT16_C(1)
#define TRUST_RECORD_SNAPSHOT_OFFSET COMPANION_U5_COTA_TRUST_RECORD_HEADER_BYTES
#define TRUST_RECORD_CRC_OFFSET                                                                    \
    (TRUST_RECORD_SNAPSHOT_OFFSET + COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES)
#define TRUST_SNAPSHOT_CANONICAL_BUFFER_BYTES 256U

_Static_assert(1U + 2U + (2U + COMPANION_U5_COTA_TRUST_ENVIRONMENT_BYTES) + 6U + 2U +
                       COMPANION_U5_COTA_TRUST_SLOT_COUNT *
                           (1U + 3U + COMPANION_U5_COTA_HASH_BYTES + 3U +
                            COMPANION_U5_COTA_PUBLIC_KEY_BYTES) <=
                   TRUST_SNAPSHOT_CANONICAL_BUFFER_BYTES,
               "Canonical trust snapshot encoding exceeds scratch buffer");

typedef struct {
    const uint8_t *data;
    size_t length;
    size_t position;
    bool valid;
} trust_reader_t;

typedef struct {
    uint8_t *data;
    size_t capacity;
    size_t position;
    bool valid;
} trust_writer_t;

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;
    if (bytes == NULL) {
        return 0U;
    }
    for (size_t index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ UINT32_C(0xedb88320) : crc >> 1U;
        }
    }
    return ~crc;
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static uint16_t read_le16(const uint8_t *bytes) {
    return (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U));
}

static void write_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static void write_le16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool text_equals(const char *value, const char *expected, size_t capacity) {
    size_t length = 0U;
    if (value == NULL || expected == NULL || capacity == 0U) {
        return false;
    }
    while (length < capacity && value[length] != '\0') {
        ++length;
    }
    return length < capacity && strcmp(value, expected) == 0;
}

static bool key_equal(const companion_u5_cota_key_t *left, const companion_u5_cota_key_t *right) {
    if (left == NULL || right == NULL || left->enabled != right->enabled) {
        return false;
    }
    if (!left->enabled) {
        return true;
    }
    return left->id_bytes == right->id_bytes &&
           memcmp(left->id, right->id, sizeof(left->id)) == 0 &&
           memcmp(left->public_key, right->public_key, sizeof(left->public_key)) == 0;
}

static bool append_byte(trust_writer_t *writer, uint8_t value) {
    if (writer == NULL || !writer->valid || writer->position >= writer->capacity) {
        if (writer != NULL) {
            writer->valid = false;
        }
        return false;
    }
    writer->data[writer->position++] = value;
    return true;
}

static bool append_bytes(trust_writer_t *writer, const uint8_t *bytes, size_t length) {
    if (writer == NULL || bytes == NULL || !writer->valid ||
        length > writer->capacity - writer->position) {
        if (writer != NULL) {
            writer->valid = false;
        }
        return false;
    }
    memcpy(writer->data + writer->position, bytes, length);
    writer->position += length;
    return true;
}

static bool append_uint(trust_writer_t *writer, uint32_t value) {
    if (value < 24U) {
        return append_byte(writer, (uint8_t)value);
    }
    if (value <= UINT8_MAX) {
        return append_byte(writer, 0x18U) && append_byte(writer, (uint8_t)value);
    }
    if (value <= UINT16_MAX) {
        return append_byte(writer, 0x19U) && append_byte(writer, (uint8_t)(value >> 8U)) &&
               append_byte(writer, (uint8_t)value);
    }
    return append_byte(writer, 0x1aU) && append_byte(writer, (uint8_t)(value >> 24U)) &&
           append_byte(writer, (uint8_t)(value >> 16U)) &&
           append_byte(writer, (uint8_t)(value >> 8U)) && append_byte(writer, (uint8_t)value);
}

static bool append_bytestring(trust_writer_t *writer, size_t length) {
    if (length < 24U) {
        return append_byte(writer, (uint8_t)(0x40U + length));
    }
    if (length <= UINT8_MAX) {
        return append_byte(writer, 0x58U) && append_byte(writer, (uint8_t)length);
    }
    return false;
}

static bool append_text(trust_writer_t *writer, const char *text, size_t capacity) {
    size_t length = 0U;
    if (text == NULL) {
        return false;
    }
    while (length < capacity && text[length] != '\0') {
        ++length;
    }
    if (length == 0U || length >= capacity || length > 23U) {
        return false;
    }
    return append_byte(writer, (uint8_t)(0x60U + length)) &&
           append_bytes(writer, (const uint8_t *)text, length);
}

static bool encode_slot(trust_writer_t *writer, const companion_u5_cota_key_t *key) {
    if (key == NULL || !key->enabled) {
        return append_byte(writer, 0xf6U);
    }
    return append_byte(writer, 0xa2U) && append_uint(writer, 1U) &&
           append_bytestring(writer, sizeof(key->id)) &&
           append_bytes(writer, key->id, sizeof(key->id)) && append_uint(writer, 2U) &&
           append_bytestring(writer, sizeof(key->public_key)) &&
           append_bytes(writer, key->public_key, sizeof(key->public_key));
}

static bool encode_snapshot_unchecked(const companion_u5_cota_trust_snapshot_t *snapshot,
                                      uint8_t *output, size_t capacity, size_t *length) {
    trust_writer_t writer = {.data = output, .capacity = capacity, .valid = true};
    if (snapshot == NULL || output == NULL || length == NULL || capacity == 0U) {
        return false;
    }
    if (!append_byte(&writer, 0xa4U) || !append_uint(&writer, 1U) || !append_uint(&writer, 1U) ||
        !append_uint(&writer, 2U) ||
        !append_text(&writer, snapshot->environment, sizeof(snapshot->environment)) ||
        !append_uint(&writer, 3U) || !append_uint(&writer, snapshot->epoch) ||
        !append_uint(&writer, 4U) || !append_byte(&writer, 0x82U) ||
        !encode_slot(&writer, &snapshot->keys[0]) || !encode_slot(&writer, &snapshot->keys[1]) ||
        !writer.valid) {
        return false;
    }
    *length = writer.position;
    return true;
}

static bool read_head(trust_reader_t *reader, uint8_t *major, uint32_t *value) {
    uint8_t initial;
    uint8_t additional;
    if (reader == NULL || major == NULL || value == NULL || !reader->valid ||
        reader->position >= reader->length) {
        return false;
    }
    initial = reader->data[reader->position++];
    *major = (uint8_t)(initial >> 5U);
    additional = (uint8_t)(initial & 0x1fU);
    if (additional < 24U) {
        *value = additional;
        return true;
    }
    if (additional == 24U) {
        if (reader->position >= reader->length || reader->data[reader->position] < 24U) {
            return false;
        }
        *value = reader->data[reader->position++];
        return true;
    }
    if (additional == 25U) {
        if (reader->length - reader->position < 2U) {
            return false;
        }
        *value =
            ((uint32_t)reader->data[reader->position] << 8U) | reader->data[reader->position + 1U];
        reader->position += 2U;
        return *value >= 256U;
    }
    if (additional == 26U) {
        if (reader->length - reader->position < 4U) {
            return false;
        }
        *value = ((uint32_t)reader->data[reader->position] << 24U) |
                 ((uint32_t)reader->data[reader->position + 1U] << 16U) |
                 ((uint32_t)reader->data[reader->position + 2U] << 8U) |
                 reader->data[reader->position + 3U];
        reader->position += 4U;
        return *value >= 65536U;
    }
    return false;
}

static bool expect_head(trust_reader_t *reader, uint8_t expected_major, uint32_t expected_value) {
    uint8_t major;
    uint32_t value;
    return read_head(reader, &major, &value) && major == expected_major && value == expected_value;
}

static bool read_uint(trust_reader_t *reader, uint32_t *value) {
    uint8_t major;
    return read_head(reader, &major, value) && major == 0U;
}

static bool read_bytes(trust_reader_t *reader, uint8_t *output, size_t expected_length) {
    uint8_t major;
    uint32_t length;
    if (!read_head(reader, &major, &length) || major != 2U || length != expected_length ||
        reader->length - reader->position < expected_length) {
        return false;
    }
    memcpy(output, reader->data + reader->position, expected_length);
    reader->position += expected_length;
    return true;
}

static bool read_bytes_view(trust_reader_t *reader, const uint8_t **bytes, size_t *length,
                            size_t maximum) {
    uint8_t major;
    uint32_t count;
    if (reader == NULL || bytes == NULL || length == NULL || !read_head(reader, &major, &count) ||
        major != 2U || count > maximum || reader->length - reader->position < count) {
        return false;
    }
    *bytes = reader->data + reader->position;
    *length = count;
    reader->position += count;
    return true;
}

static bool read_text(trust_reader_t *reader, char *output, size_t capacity) {
    uint8_t major;
    uint32_t length;
    if (output == NULL || capacity < 2U || !read_head(reader, &major, &length) || major != 3U ||
        length == 0U || length >= capacity || reader->length - reader->position < length) {
        return false;
    }
    for (uint32_t index = 0U; index < length; ++index) {
        uint8_t value = reader->data[reader->position + index];
        if (value < 0x21U || value > 0x7eU) {
            return false;
        }
        output[index] = (char)value;
    }
    output[length] = '\0';
    reader->position += length;
    return true;
}

static bool decode_slot(trust_reader_t *reader, companion_u5_cota_key_t *key) {
    uint32_t value;
    if (reader == NULL || key == NULL || reader->position >= reader->length) {
        return false;
    }
    if (reader->data[reader->position] == 0xf6U) {
        ++reader->position;
        memset(key, 0, sizeof(*key));
        return true;
    }
    if (!expect_head(reader, 5U, 2U) || !read_uint(reader, &value) || value != 1U ||
        !read_bytes(reader, key->id, sizeof(key->id)) || !read_uint(reader, &value) ||
        value != 2U || !read_bytes(reader, key->public_key, sizeof(key->public_key))) {
        return false;
    }
    key->id_bytes = (uint8_t)sizeof(key->id);
    key->enabled = true;
    return true;
}

static bool decode_snapshot_unchecked(const uint8_t *encoded, size_t length,
                                      companion_u5_cota_trust_snapshot_t *snapshot) {
    trust_reader_t reader = {.data = encoded, .length = length, .valid = encoded != NULL};
    uint32_t value;
    if (snapshot == NULL || encoded == NULL || length == 0U || !expect_head(&reader, 5U, 4U) ||
        !read_uint(&reader, &value) || value != 1U || !read_uint(&reader, &value) || value != 1U ||
        !read_uint(&reader, &value) || value != 2U ||
        !read_text(&reader, snapshot->environment, sizeof(snapshot->environment)) ||
        !read_uint(&reader, &value) || value != 3U || !read_uint(&reader, &snapshot->epoch) ||
        !read_uint(&reader, &value) || value != 4U || !expect_head(&reader, 4U, 2U) ||
        !decode_slot(&reader, &snapshot->keys[0]) || !decode_slot(&reader, &snapshot->keys[1]) ||
        reader.position != reader.length) {
        return false;
    }
    return true;
}

bool companion_u5_cota_trust_snapshot_validate(const companion_u5_cota_trust_snapshot_t *snapshot) {
    bool populated = false;
    if (snapshot == NULL ||
        (!text_equals(snapshot->environment, "development", sizeof(snapshot->environment)) &&
         !text_equals(snapshot->environment, "release", sizeof(snapshot->environment)))) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_U5_COTA_TRUST_SLOT_COUNT; ++index) {
        const companion_u5_cota_key_t *key = &snapshot->keys[index];
        if (!key->enabled) {
            if (key->id_bytes != 0U || nonzero(key->id, sizeof(key->id)) ||
                nonzero(key->public_key, sizeof(key->public_key))) {
                return false;
            }
            continue;
        }
        populated = true;
        if (key->id_bytes != sizeof(key->id) ||
            !companion_u5_cota_public_key_valid(key->public_key, sizeof(key->public_key))) {
            return false;
        }
        uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
        struct tc_sha256_state_struct sha;
        if (tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
            tc_sha256_update(&sha, key->public_key, sizeof(key->public_key)) != TC_CRYPTO_SUCCESS ||
            tc_sha256_final(digest, &sha) != TC_CRYPTO_SUCCESS ||
            memcmp(digest, key->id, sizeof(key->id)) != 0) {
            return false;
        }
        for (size_t other = index + 1U; other < COMPANION_U5_COTA_TRUST_SLOT_COUNT; ++other) {
            if (snapshot->keys[other].enabled &&
                (memcmp(key->id, snapshot->keys[other].id, sizeof(key->id)) == 0 ||
                 memcmp(key->public_key, snapshot->keys[other].public_key,
                        sizeof(key->public_key)) == 0)) {
                return false;
            }
        }
    }
    return populated;
}

bool companion_u5_cota_trust_snapshot_encode(const companion_u5_cota_trust_snapshot_t *snapshot,
                                             uint8_t *output, size_t capacity, size_t *length) {
    if (length != NULL) {
        *length = 0U;
    }
    if (!companion_u5_cota_trust_snapshot_validate(snapshot) || output == NULL || length == NULL ||
        !encode_snapshot_unchecked(snapshot, output, capacity, length) ||
        *length > COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES) {
        return false;
    }
    return true;
}

static bool hash_bytes(const uint8_t *bytes, size_t length,
                       uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]) {
    struct tc_sha256_state_struct sha;
    return bytes != NULL && digest != NULL && tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, bytes, length) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS;
}

bool companion_u5_cota_trust_snapshot_decode(const uint8_t *encoded, size_t length,
                                             companion_u5_cota_trust_snapshot_t *snapshot) {
    uint8_t canonical[TRUST_SNAPSHOT_CANONICAL_BUFFER_BYTES];
    size_t canonical_length = 0U;
    if (encoded == NULL || snapshot == NULL || length == 0U ||
        length > COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES ||
        !decode_snapshot_unchecked(encoded, length, snapshot) ||
        !companion_u5_cota_trust_snapshot_validate(snapshot) ||
        !encode_snapshot_unchecked(snapshot, canonical, sizeof(canonical), &canonical_length) ||
        canonical_length != length || memcmp(canonical, encoded, length) != 0) {
        if (snapshot != NULL) {
            memset(snapshot, 0, sizeof(*snapshot));
        }
        return false;
    }
    return true;
}

bool companion_u5_cota_trust_snapshot_hash(const companion_u5_cota_trust_snapshot_t *snapshot,
                                           uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]) {
    uint8_t encoded[TRUST_SNAPSHOT_CANONICAL_BUFFER_BYTES];
    size_t length = 0U;
    if (digest == NULL ||
        !companion_u5_cota_trust_snapshot_encode(snapshot, encoded, sizeof(encoded), &length) ||
        !hash_bytes(encoded, length, digest)) {
        if (digest != NULL) {
            memset(digest, 0, COMPANION_U5_COTA_HASH_BYTES);
        }
        return false;
    }
    return true;
}

static bool record_is_erased(const uint8_t *record) {
    if (record == NULL) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_U5_COTA_TRUST_RECORD_BYTES; ++index) {
        if (record[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

bool companion_u5_cota_trust_record_encode(const companion_u5_cota_trust_snapshot_t *snapshot,
                                           uint32_t generation, uint8_t *record, size_t size) {
    size_t encoded_length = 0U;
    uint32_t checksum;
    if (record == NULL || size != COMPANION_U5_COTA_TRUST_RECORD_BYTES || generation == 0U) {
        return false;
    }
    memset(record, 0, size);
    if (!companion_u5_cota_trust_snapshot_encode(snapshot, record + TRUST_RECORD_SNAPSHOT_OFFSET,
                                                 COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES,
                                                 &encoded_length)) {
        memset(record, 0, size);
        return false;
    }
    write_le32(record, TRUST_RECORD_MAGIC);
    write_le16(record + 4U, TRUST_RECORD_VERSION);
    write_le16(record + 6U, 0U);
    write_le32(record + 8U, generation);
    write_le16(record + 12U, (uint16_t)encoded_length);
    write_le16(record + 14U, 0U);
    checksum = crc32(record, TRUST_RECORD_CRC_OFFSET);
    write_le32(record + TRUST_RECORD_CRC_OFFSET, checksum);
    return true;
}

bool companion_u5_cota_trust_record_decode(const uint8_t *record, size_t size,
                                           companion_u5_cota_trust_snapshot_t *snapshot,
                                           uint32_t *generation) {
    uint16_t snapshot_length;
    uint32_t stored_crc;
    if (record == NULL || snapshot == NULL || generation == NULL ||
        size != COMPANION_U5_COTA_TRUST_RECORD_BYTES || read_le32(record) != TRUST_RECORD_MAGIC ||
        read_le16(record + 4U) != TRUST_RECORD_VERSION || read_le16(record + 6U) != 0U ||
        read_le32(record + 8U) == 0U || read_le16(record + 14U) != 0U) {
        return false;
    }
    snapshot_length = read_le16(record + 12U);
    if (snapshot_length == 0U || snapshot_length > COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES) {
        return false;
    }
    for (size_t index = snapshot_length; index < COMPANION_U5_COTA_TRUST_SNAPSHOT_MAX_BYTES;
         ++index) {
        if (record[TRUST_RECORD_SNAPSHOT_OFFSET + index] != 0U) {
            return false;
        }
    }
    for (size_t index = TRUST_RECORD_CRC_OFFSET + COMPANION_U5_COTA_TRUST_RECORD_CRC_BYTES;
         index < COMPANION_U5_COTA_TRUST_RECORD_BYTES; ++index) {
        if (record[index] != 0U) {
            return false;
        }
    }
    stored_crc = read_le32(record + TRUST_RECORD_CRC_OFFSET);
    if (stored_crc != crc32(record, TRUST_RECORD_CRC_OFFSET)) {
        return false;
    }
    if (!companion_u5_cota_trust_snapshot_decode(record + TRUST_RECORD_SNAPSHOT_OFFSET,
                                                 snapshot_length, snapshot)) {
        return false;
    }
    *generation = read_le32(record + 8U);
    return true;
}

static bool generation_after(uint32_t left, uint32_t right) {
    uint32_t delta = left - right;
    return delta != 0U && delta < UINT32_C(0x80000000);
}

bool companion_u5_cota_trust_select(const uint8_t *slot0, const uint8_t *slot1,
                                    companion_u5_cota_trust_state_t *selected) {
    companion_u5_cota_trust_snapshot_t snapshots[2];
    uint32_t generations[2] = {0U, 0U};
    const bool valid0 = companion_u5_cota_trust_record_decode(
        slot0, COMPANION_U5_COTA_TRUST_RECORD_BYTES, &snapshots[0], &generations[0]);
    const bool valid1 = companion_u5_cota_trust_record_decode(
        slot1, COMPANION_U5_COTA_TRUST_RECORD_BYTES, &snapshots[1], &generations[1]);
    uint8_t newest;
    if (selected == NULL || (!valid0 && !valid1)) {
        return false;
    }
    if (valid0 && valid1 && generations[0] == generations[1]) {
        const uint16_t length0 = read_le16(slot0 + 12U);
        const uint16_t length1 = read_le16(slot1 + 12U);
        if (length0 != length1 || memcmp(slot0 + TRUST_RECORD_SNAPSHOT_OFFSET,
                                         slot1 + TRUST_RECORD_SNAPSHOT_OFFSET, length0) != 0) {
            return false;
        }
        newest = 0U;
    } else if (valid0 && valid1 && !generation_after(generations[0], generations[1]) &&
               !generation_after(generations[1], generations[0])) {
        return false;
    } else {
        newest =
            !valid0 ? 1U : (!valid1 || generation_after(generations[0], generations[1]) ? 0U : 1U);
    }
    *selected = (companion_u5_cota_trust_state_t){
        .generation = generations[newest],
        .slot = newest,
        .initialized = true,
        .snapshot = snapshots[newest],
    };
    return true;
}

bool companion_u5_cota_trust_load(const companion_u5_cota_trust_storage_t *storage,
                                  companion_u5_cota_trust_state_t *selected) {
    uint8_t record[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    companion_u5_cota_trust_snapshot_t snapshots[2];
    uint32_t generations[2] = {0U, 0U};
    uint8_t digest0[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t digest1[COMPANION_U5_COTA_HASH_BYTES];
    uint16_t length0 = 0U;
    bool erased0;
    bool erased1;
    bool valid0 = false;
    bool valid1 = false;
    uint8_t newest;
    if (storage == NULL || selected == NULL || storage->read == NULL || storage->erase == NULL ||
        storage->program == NULL || !storage->read(storage->context, 0U, record, sizeof(record))) {
        return false;
    }
    erased0 = record_is_erased(record);
    if (!erased0) {
        valid0 = companion_u5_cota_trust_record_decode(record, sizeof(record), &snapshots[0],
                                                       &generations[0]);
        if (valid0) {
            length0 = read_le16(record + 12U);
            if (!hash_bytes(record + TRUST_RECORD_SNAPSHOT_OFFSET, length0, digest0)) {
                return false;
            }
        }
    }
    if (!storage->read(storage->context, 1U, record, sizeof(record))) {
        return false;
    }
    erased1 = record_is_erased(record);
    if (erased0 && erased1) {
        return false;
    }
    if (!erased1) {
        valid1 = companion_u5_cota_trust_record_decode(record, sizeof(record), &snapshots[1],
                                                       &generations[1]);
    }
    if (!valid0 && !valid1) {
        return false;
    }
    if (valid0 && valid1 && generations[0] == generations[1]) {
        const uint16_t length1 = read_le16(record + 12U);
        if (length0 != length1 ||
            !hash_bytes(record + TRUST_RECORD_SNAPSHOT_OFFSET, length1, digest1) ||
            memcmp(digest0, digest1, sizeof(digest0)) != 0) {
            return false;
        }
        newest = 0U;
    } else if (valid0 && valid1 && !generation_after(generations[0], generations[1]) &&
               !generation_after(generations[1], generations[0])) {
        return false;
    } else {
        newest =
            !valid0 ? 1U : (!valid1 || generation_after(generations[0], generations[1]) ? 0U : 1U);
    }
    *selected = (companion_u5_cota_trust_state_t){
        .generation = generations[newest],
        .slot = newest,
        .initialized = true,
        .snapshot = snapshots[newest],
    };
    return true;
}

static bool write_and_verify(const companion_u5_cota_trust_storage_t *storage, uint8_t slot,
                             const uint8_t *record, companion_u5_cota_trust_state_t *selected) {
    uint8_t verify[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    companion_u5_cota_trust_snapshot_t snapshot;
    uint32_t generation;
    if (storage == NULL || record == NULL || selected == NULL || slot >= 2U ||
        !storage->erase(storage->context, slot) ||
        !storage->program(storage->context, slot, record, COMPANION_U5_COTA_TRUST_RECORD_BYTES) ||
        !storage->read(storage->context, slot, verify, sizeof(verify)) ||
        memcmp(verify, record, sizeof(verify)) != 0 ||
        !companion_u5_cota_trust_record_decode(verify, sizeof(verify), &snapshot, &generation)) {
        return false;
    }
    *selected = (companion_u5_cota_trust_state_t){
        .generation = generation, .slot = slot, .initialized = true, .snapshot = snapshot};
    return true;
}

bool companion_u5_cota_trust_provision(const companion_u5_cota_trust_storage_t *storage,
                                       const companion_u5_cota_trust_snapshot_t *snapshot,
                                       companion_u5_cota_trust_state_t *selected) {
    uint8_t record[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    if (storage == NULL || snapshot == NULL || selected == NULL || storage->read == NULL ||
        storage->erase == NULL || storage->program == NULL ||
        !storage->read(storage->context, 0U, record, sizeof(record)) || !record_is_erased(record) ||
        !storage->read(storage->context, 1U, record, sizeof(record)) || !record_is_erased(record) ||
        !companion_u5_cota_trust_record_encode(snapshot, 1U, record, sizeof(record))) {
        return false;
    }
    return write_and_verify(storage, 0U, record, selected);
}

bool companion_u5_cota_trust_commit_successor(
    const companion_u5_cota_trust_storage_t *storage,
    const companion_u5_cota_trust_snapshot_t *successor,
    const uint8_t predecessor_hash[COMPANION_U5_COTA_HASH_BYTES],
    companion_u5_cota_trust_state_t *selected) {
    companion_u5_cota_trust_state_t current;
    uint8_t current_hash[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t record[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    size_t changed = 0U;
    if (storage == NULL || successor == NULL || predecessor_hash == NULL || selected == NULL ||
        !companion_u5_cota_trust_load(storage, &current) ||
        !companion_u5_cota_trust_snapshot_validate(successor) ||
        !companion_u5_cota_trust_snapshot_hash(&current.snapshot, current_hash) ||
        memcmp(current_hash, predecessor_hash, sizeof(current_hash)) != 0 ||
        strcmp(current.snapshot.environment, successor->environment) != 0 ||
        current.snapshot.epoch == UINT32_MAX || current.generation == UINT32_MAX ||
        successor->epoch != current.snapshot.epoch + 1U) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_U5_COTA_TRUST_SLOT_COUNT; ++index) {
        if (!key_equal(&current.snapshot.keys[index], &successor->keys[index])) {
            ++changed;
        }
    }
    if (changed != 1U ||
        ((current.snapshot.keys[0].enabled == successor->keys[0].enabled) &&
         (current.snapshot.keys[1].enabled == successor->keys[1].enabled)) ||
        !companion_u5_cota_trust_record_encode(successor, current.generation + 1U, record,
                                               sizeof(record))) {
        return false;
    }
    return write_and_verify(storage, (uint8_t)(current.slot ^ 1U), record, selected);
}

static bool reaffirm_signature_structure(const uint8_t *protected_bytes, size_t protected_length,
                                         const uint8_t *payload, size_t payload_length,
                                         uint8_t *output, size_t output_capacity,
                                         size_t *output_length) {
    static const uint8_t context[] = "Signature1";
    static const uint8_t aad[] = "COMPANION-COTA-KEY-V1";
    trust_writer_t writer = {.data = output, .capacity = output_capacity, .valid = true};
    if (protected_bytes == NULL || payload == NULL || output == NULL || output_length == NULL ||
        !append_byte(&writer, 0x84U) ||
        !append_text(&writer, (const char *)context, sizeof(context)) ||
        !append_bytestring(&writer, protected_length) ||
        !append_bytes(&writer, protected_bytes, protected_length) ||
        !append_bytestring(&writer, sizeof(aad) - 1U) ||
        !append_bytes(&writer, aad, sizeof(aad) - 1U) ||
        !append_bytestring(&writer, payload_length) ||
        !append_bytes(&writer, payload, payload_length) || !writer.valid) {
        return false;
    }
    *output_length = writer.position;
    return true;
}

bool companion_u5_cota_trust_verify_reaffirm(const uint8_t *capsule, size_t capsule_bytes,
                                             const companion_u5_cota_trust_snapshot_t *current,
                                             companion_u5_cota_trust_snapshot_t *successor,
                                             bool *already_applied) {
    trust_reader_t envelope = {.data = capsule, .length = capsule_bytes, .valid = capsule != NULL};
    trust_reader_t protected_reader;
    trust_reader_t payload_reader;
    const uint8_t *protected_bytes, *payload_bytes, *signature;
    size_t protected_length, payload_length, signature_length;
    uint8_t signer_id[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t predecessor_hash[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t signature_structure[COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES + 128U];
    size_t signature_structure_length = 0U;
    char action[16], environment[COMPANION_U5_COTA_TRUST_ENVIRONMENT_BYTES];
    uint32_t value, epoch, slot;
    companion_u5_cota_trust_snapshot_t predecessor, target;
    const companion_u5_cota_key_t *signer = NULL;
    struct tc_sha256_state_struct sha;
    bool applied;

    if (capsule == NULL || capsule_bytes == 0U ||
        capsule_bytes > COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES || current == NULL ||
        successor == NULL || already_applied == NULL ||
        !companion_u5_cota_trust_snapshot_validate(current) || !expect_head(&envelope, 6U, 18U) ||
        !expect_head(&envelope, 4U, 4U) ||
        !read_bytes_view(&envelope, &protected_bytes, &protected_length, 64U) ||
        !expect_head(&envelope, 5U, 0U) ||
        !read_bytes_view(&envelope, &payload_bytes, &payload_length,
                         COMPANION_U5_COTA_TRUST_REAFFIRM_MAX_BYTES) ||
        !read_bytes_view(&envelope, &signature, &signature_length,
                         COMPANION_U5_COTA_SIGNATURE_BYTES) ||
        signature_length != COMPANION_U5_COTA_SIGNATURE_BYTES ||
        envelope.position != envelope.length) {
        return false;
    }

    protected_reader =
        (trust_reader_t){.data = protected_bytes, .length = protected_length, .valid = true};
    if (!expect_head(&protected_reader, 5U, 2U) || !read_uint(&protected_reader, &value) ||
        value != 1U || !expect_head(&protected_reader, 1U, 6U) ||
        !read_uint(&protected_reader, &value) || value != 4U ||
        !read_bytes(&protected_reader, signer_id, sizeof(signer_id)) ||
        protected_reader.position != protected_reader.length) {
        return false;
    }

    payload_reader =
        (trust_reader_t){.data = payload_bytes, .length = payload_length, .valid = true};
    if (!expect_head(&payload_reader, 5U, 8U) || !read_uint(&payload_reader, &value) ||
        value != 1U || !read_uint(&payload_reader, &value) || value != 1U ||
        !read_uint(&payload_reader, &value) || value != 2U ||
        !read_text(&payload_reader, action, sizeof(action)) || strcmp(action, "reaffirm") != 0 ||
        !read_uint(&payload_reader, &value) || value != 3U ||
        !read_text(&payload_reader, environment, sizeof(environment)) ||
        !read_uint(&payload_reader, &value) || value != 4U || !read_uint(&payload_reader, &epoch) ||
        epoch == 0U || !read_uint(&payload_reader, &value) || value != 5U ||
        !read_bytes(&payload_reader, predecessor_hash, sizeof(predecessor_hash)) ||
        !read_uint(&payload_reader, &value) || value != 6U || !read_uint(&payload_reader, &slot) ||
        slot >= COMPANION_U5_COTA_TRUST_SLOT_COUNT || !read_uint(&payload_reader, &value) ||
        value != 7U) {
        return false;
    }
    uint8_t target_id[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t target_public_key[COMPANION_U5_COTA_PUBLIC_KEY_BYTES];
    if (!read_bytes(&payload_reader, target_id, sizeof(target_id)) ||
        !read_uint(&payload_reader, &value) || value != 8U ||
        !read_bytes(&payload_reader, target_public_key, sizeof(target_public_key)) ||
        payload_reader.position != payload_reader.length ||
        strcmp(environment, current->environment) != 0 || !current->keys[slot].enabled ||
        memcmp(current->keys[slot].id, target_id, sizeof(target_id)) != 0 ||
        memcmp(current->keys[slot].public_key, target_public_key, sizeof(target_public_key)) != 0) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_U5_COTA_TRUST_SLOT_COUNT; ++index) {
        if (current->keys[index].enabled && current->keys[index].id_bytes == sizeof(signer_id) &&
            memcmp(current->keys[index].id, signer_id, sizeof(signer_id)) == 0) {
            signer = &current->keys[index];
            break;
        }
    }
    if (signer == NULL ||
        !reaffirm_signature_structure(protected_bytes, protected_length, payload_bytes,
                                      payload_length, signature_structure,
                                      sizeof(signature_structure), &signature_structure_length) ||
        tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, signature_structure, signature_structure_length) !=
            TC_CRYPTO_SUCCESS ||
        tc_sha256_final(digest, &sha) != TC_CRYPTO_SUCCESS ||
        !companion_u5_cota_verify_es256(signer->public_key, sizeof(signer->public_key), digest,
                                        sizeof(digest), signature, signature_length)) {
        return false;
    }

    applied = epoch == current->epoch;
    if (applied) {
        if (current->epoch == 0U) {
            return false;
        }
        predecessor = *current;
        predecessor.epoch = current->epoch - 1U;
        target = *current;
    } else {
        if (current->epoch == UINT32_MAX || epoch != current->epoch + 1U) {
            return false;
        }
        predecessor = *current;
        target = *current;
        target.epoch = epoch;
    }
    if (!companion_u5_cota_trust_snapshot_hash(&predecessor, digest) ||
        memcmp(digest, predecessor_hash, sizeof(digest)) != 0 ||
        !companion_u5_cota_trust_snapshot_hash(&target, digest)) {
        return false;
    }
    *successor = target;
    *already_applied = applied;
    return true;
}

bool companion_u5_cota_trust_commit_reaffirm(const companion_u5_cota_trust_storage_t *storage,
                                             const uint8_t *capsule, size_t capsule_bytes,
                                             companion_u5_cota_trust_state_t *selected,
                                             bool *already_applied) {
    companion_u5_cota_trust_state_t current;
    companion_u5_cota_trust_snapshot_t successor;
    uint8_t record[COMPANION_U5_COTA_TRUST_RECORD_BYTES];
    bool applied;
    if (storage == NULL || selected == NULL || already_applied == NULL ||
        !companion_u5_cota_trust_load(storage, &current) ||
        !companion_u5_cota_trust_verify_reaffirm(capsule, capsule_bytes, &current.snapshot,
                                                 &successor, &applied)) {
        return false;
    }
    if (applied) {
        *selected = current;
        *already_applied = true;
        return true;
    }
    if (current.generation == UINT32_MAX ||
        !companion_u5_cota_trust_record_encode(&successor, current.generation + 1U, record,
                                               sizeof(record)) ||
        !write_and_verify(storage, (uint8_t)(current.slot ^ 1U), record, selected)) {
        return false;
    }
    *already_applied = false;
    return true;
}

bool companion_u5_cota_trust_counter_admits(uint32_t floor, uint32_t candidate) {
    return candidate > floor;
}
