#include "profile_emotion_persistence.h"
#include "profile_name.h"

#include <limits.h>
#include <string.h>

#define COMPANION_U5_PROFILE_JOURNAL_MAGIC (0x554A5043UL)
#define COMPANION_U5_PROFILE_JOURNAL_REVISION (1U)
#define COMPANION_U5_PROFILE_JOURNAL_HEADER_BYTES (12U)
#define COMPANION_U5_PROFILE_JOURNAL_CRC_BYTES (4U)

typedef struct {
    uint8_t *bytes;
    size_t capacity;
    size_t position;
    bool valid;
} writer_t;

typedef struct {
    const uint8_t *bytes;
    size_t length;
    size_t position;
    bool valid;
} reader_t;

static uint32_t crc32(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_MAX;

    for (size_t index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 1U) == 0U ? crc >> 1U : (crc >> 1U) ^ 0xEDB88320UL;
        }
    }
    return ~crc;
}

static void write_u8(writer_t *writer, uint8_t value) {
    if (writer == NULL || !writer->valid || writer->position >= writer->capacity) {
        if (writer != NULL) {
            writer->valid = false;
        }
        return;
    }
    writer->bytes[writer->position++] = value;
}

static void write_u16(writer_t *writer, uint16_t value) {
    write_u8(writer, (uint8_t)value);
    write_u8(writer, (uint8_t)(value >> 8U));
}

static void write_u32(writer_t *writer, uint32_t value) {
    write_u16(writer, (uint16_t)value);
    write_u16(writer, (uint16_t)(value >> 16U));
}

static void write_bytes(writer_t *writer, const uint8_t *bytes, size_t length) {
    if (writer == NULL || !writer->valid || bytes == NULL ||
        length > writer->capacity - writer->position) {
        if (writer != NULL) {
            writer->valid = false;
        }
        return;
    }
    (void)memcpy(&writer->bytes[writer->position], bytes, length);
    writer->position += length;
}

static uint8_t read_u8(reader_t *reader) {
    if (reader == NULL || !reader->valid || reader->position >= reader->length) {
        if (reader != NULL) {
            reader->valid = false;
        }
        return 0U;
    }
    return reader->bytes[reader->position++];
}

static uint16_t read_u16(reader_t *reader) {
    const uint16_t low = read_u8(reader);
    return (uint16_t)(low | ((uint16_t)read_u8(reader) << 8U));
}

static uint32_t read_u32(reader_t *reader) {
    const uint32_t low = read_u16(reader);
    return low | ((uint32_t)read_u16(reader) << 16U);
}

static void read_bytes(reader_t *reader, uint8_t *bytes, size_t length) {
    if (reader == NULL || !reader->valid || bytes == NULL ||
        length > reader->length - reader->position) {
        if (reader != NULL) {
            reader->valid = false;
        }
        return;
    }
    (void)memcpy(bytes, &reader->bytes[reader->position], length);
    reader->position += length;
}

static bool is_boolean(uint8_t value) { return value <= 1U; }

static void write_record(writer_t *writer, const companion_u5_profile_record_t *record) {
    const bool occupied = record != NULL && record->occupied;

    write_u8(writer, occupied ? 1U : 0U);
    if (!occupied) {
        const uint8_t zeros[COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE] = {0};
        write_bytes(writer, zeros, COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
        write_u8(writer, 0U);
        write_bytes(writer, zeros, sizeof(zeros));
        for (uint8_t index = 0U; index < 30U; ++index) {
            write_u8(writer, 0U);
        }
        return;
    }
    write_bytes(writer, record->identity_key, sizeof(record->identity_key));
    write_u8(writer, record->display_name_length);
    write_bytes(writer, record->display_name, sizeof(record->display_name));
    write_u8(writer, (uint8_t)record->role);
    write_u8(writer, record->enabled ? 1U : 0U);
    write_u32(writer, record->authorization_epoch);
    write_u32(writer, record->preference_flags);
    write_u16(writer, record->familiarity);
    write_u16(writer, record->trust);
    write_u16(writer, record->interaction_count);
    write_u16(writer, (uint16_t)record->emotion_valence);
    write_u16(writer, record->emotion_arousal);
    write_u16(writer, record->emotion_confidence);
    write_u32(writer, record->emotion_updated_at_ms);
    write_u8(writer, record->has_emotion ? 1U : 0U);
    write_u8(writer, record->voice_evidence_used ? 1U : 0U);
    write_u8(writer, record->vision_evidence_used ? 1U : 0U);
    write_u8(writer, record->text_evidence_used ? 1U : 0U);
}

static bool read_record(reader_t *reader, companion_u5_profile_record_t *record) {
    uint8_t occupied;
    uint8_t enabled;
    uint8_t has_emotion;
    uint8_t voice_evidence_used;
    uint8_t vision_evidence_used;
    uint8_t text_evidence_used;

    if (reader == NULL || record == NULL) {
        return false;
    }
    *record = (companion_u5_profile_record_t){0};
    occupied = read_u8(reader);
    read_bytes(reader, record->identity_key, sizeof(record->identity_key));
    record->display_name_length = read_u8(reader);
    read_bytes(reader, record->display_name, sizeof(record->display_name));
    record->role = (companion_role_t)read_u8(reader);
    enabled = read_u8(reader);
    record->authorization_epoch = read_u32(reader);
    record->preference_flags = read_u32(reader);
    record->familiarity = read_u16(reader);
    record->trust = read_u16(reader);
    record->interaction_count = read_u16(reader);
    record->emotion_valence = (int16_t)read_u16(reader);
    record->emotion_arousal = read_u16(reader);
    record->emotion_confidence = read_u16(reader);
    record->emotion_updated_at_ms = read_u32(reader);
    has_emotion = read_u8(reader);
    voice_evidence_used = read_u8(reader);
    vision_evidence_used = read_u8(reader);
    text_evidence_used = read_u8(reader);
    if (!reader->valid || !is_boolean(occupied) || !is_boolean(enabled) ||
        !is_boolean(has_emotion) || !is_boolean(voice_evidence_used) ||
        !is_boolean(vision_evidence_used) || !is_boolean(text_evidence_used) ||
        record->role > COMPANION_ROLE_ADMINISTRATOR ||
        record->familiarity > COMPANION_U5_PROFILE_RELATIONSHIP_MAX ||
        record->trust > COMPANION_U5_PROFILE_RELATIONSHIP_MAX ||
        record->interaction_count > COMPANION_U5_PROFILE_INTERACTION_MAX ||
        record->emotion_valence < -1000 || record->emotion_valence > 1000 ||
        record->emotion_arousal > 1000U || record->emotion_confidence > 1000U) {
        return false;
    }
    record->occupied = occupied != 0U;
    record->enabled = enabled != 0U;
    record->has_emotion = has_emotion != 0U;
    record->voice_evidence_used = voice_evidence_used != 0U;
    record->vision_evidence_used = vision_evidence_used != 0U;
    record->text_evidence_used = text_evidence_used != 0U;
    if (!record->occupied) {
        *record = (companion_u5_profile_record_t){0};
        return true;
    }
    return record->display_name_length <= COMPANION_U5_PROFILE_DISPLAY_NAME_SIZE &&
           companion_profile_name_utf8_valid(record->display_name, record->display_name_length) &&
           record->role != COMPANION_ROLE_UNKNOWN;
}

static bool slot_header(const uint8_t *slot, size_t length, uint32_t *generation) {
    reader_t reader = {.bytes = slot, .length = length, .valid = slot != NULL};
    const uint32_t magic = read_u32(&reader);
    const uint16_t revision = read_u16(&reader);
    const uint16_t reserved = read_u16(&reader);
    const uint32_t parsed_generation = read_u32(&reader);
    uint32_t stored_crc;

    if (!reader.valid ||
        length <
            COMPANION_U5_PROFILE_JOURNAL_HEADER_BYTES + COMPANION_U5_PROFILE_JOURNAL_CRC_BYTES ||
        magic != COMPANION_U5_PROFILE_JOURNAL_MAGIC ||
        revision != COMPANION_U5_PROFILE_JOURNAL_REVISION || reserved != 0U ||
        parsed_generation == 0U) {
        return false;
    }
    stored_crc = (uint32_t)slot[length - 4U] | ((uint32_t)slot[length - 3U] << 8U) |
                 ((uint32_t)slot[length - 2U] << 16U) | ((uint32_t)slot[length - 1U] << 24U);
    if (crc32(slot, length - COMPANION_U5_PROFILE_JOURNAL_CRC_BYTES) != stored_crc) {
        return false;
    }
    if (generation != NULL) {
        *generation = parsed_generation;
    }
    return true;
}

static bool generation_is_newer(uint32_t candidate, uint32_t current) {
    return candidate != current && (int32_t)(candidate - current) > 0;
}

bool companion_u5_profile_journal_select_migration_source(
    const uint8_t *persistent, size_t persistent_length, const uint8_t *legacy,
    size_t legacy_length, companion_u5_profile_journal_source_t *source, uint32_t *generation) {
    uint32_t persistent_generation = 0U;
    uint32_t legacy_generation = 0U;
    const bool persistent_valid =
        slot_header(persistent, persistent_length, &persistent_generation);
    const bool legacy_valid = slot_header(legacy, legacy_length, &legacy_generation);

    if (source == NULL || generation == NULL) {
        return false;
    }
    *source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_NONE;
    *generation = 0U;
    if (!persistent_valid && !legacy_valid) {
        return false;
    }
    if (persistent_valid && !legacy_valid) {
        *source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT;
        *generation = persistent_generation;
        return true;
    }
    if (!persistent_valid) {
        *source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY;
        *generation = legacy_generation;
        return true;
    }
    if (persistent_generation == legacy_generation) {
        if (persistent_length != legacy_length ||
            memcmp(persistent, legacy, persistent_length) != 0) {
            return false;
        }
        *source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT;
        *generation = persistent_generation;
        return true;
    }
    if (generation_is_newer(persistent_generation, legacy_generation)) {
        *source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT;
        *generation = persistent_generation;
    } else if (generation_is_newer(legacy_generation, persistent_generation)) {
        *source = COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY;
        *generation = legacy_generation;
    } else {
        return false;
    }
    return true;
}

bool companion_u5_profile_journal_init(companion_u5_profile_journal_t *journal,
                                       const companion_u5_profile_journal_config_t *config) {
    if (journal == NULL || config == NULL || config->read_slot == NULL ||
        config->write_slot == NULL) {
        return false;
    }
    *journal = (companion_u5_profile_journal_t){
        .config = *config,
        .active_slot = UINT8_MAX,
        .initialized = true,
    };
    return true;
}

bool companion_u5_profile_journal_encode(const companion_u5_profile_emotion_service_t *service,
                                         uint32_t generation, uint8_t *slot, size_t slot_capacity,
                                         size_t *slot_length) {
    writer_t writer = {
        .bytes = slot, .capacity = slot_capacity, .valid = service != NULL && slot != NULL};
    const uint8_t zero_key[COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE] = {0};

    if (slot_length != NULL) {
        *slot_length = 0U;
    }
    if (!writer.valid || slot_length == NULL || generation == 0U) {
        return false;
    }
    write_u32(&writer, COMPANION_U5_PROFILE_JOURNAL_MAGIC);
    write_u16(&writer, COMPANION_U5_PROFILE_JOURNAL_REVISION);
    write_u16(&writer, 0U);
    write_u32(&writer, generation);
    write_u8(&writer, service->profile_state_available ? 1U : 0U);
    for (uint8_t index = 0U; index < COMPANION_U5_PROFILE_MAX_PROFILES; ++index) {
        write_record(&writer, &service->profiles[index]);
        write_u32(&writer, service->slot_epochs[index]);
    }
    for (uint8_t slot_index = 0U; slot_index < COMPANION_U5_PROFILE_MAX_PROFILES; ++slot_index) {
        for (uint8_t replay_index = 0U;
             replay_index < COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE; ++replay_index) {
            write_u32(&writer, service->replay_ids[slot_index][replay_index]);
        }
        write_u8(&writer, service->replay_counts[slot_index]);
        write_u8(&writer, service->replay_next[slot_index]);
        write_u8(&writer, service->replay_identity_present[slot_index] ? 1U : 0U);
        write_bytes(&writer,
                    service->replay_identity_present[slot_index]
                        ? service->replay_identity_keys[slot_index]
                        : zero_key,
                    COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
    }
    if (!writer.valid ||
        writer.position > writer.capacity - COMPANION_U5_PROFILE_JOURNAL_CRC_BYTES) {
        return false;
    }
    write_u32(&writer, crc32(slot, writer.position));
    if (!writer.valid) {
        return false;
    }
    *slot_length = writer.position;
    return true;
}

bool companion_u5_profile_journal_decode(const uint8_t *slot, size_t slot_length,
                                         companion_u5_profile_emotion_service_t *service,
                                         uint32_t *generation) {
    reader_t reader = {.bytes = slot, .length = slot_length, .valid = slot != NULL};
    uint32_t parsed_generation;
    uint8_t profile_state_available;

    if (service == NULL || !slot_header(slot, slot_length, &parsed_generation)) {
        if (service != NULL) {
            companion_u5_profile_emotion_init(service);
        }
        return false;
    }
    companion_u5_profile_emotion_init(service);
    (void)read_u32(&reader);
    (void)read_u16(&reader);
    (void)read_u16(&reader);
    (void)read_u32(&reader);
    profile_state_available = read_u8(&reader);
    if (!is_boolean(profile_state_available)) {
        companion_u5_profile_emotion_init(service);
        return false;
    }
    service->profile_state_available = profile_state_available != 0U;
    for (uint8_t index = 0U; index < COMPANION_U5_PROFILE_MAX_PROFILES; ++index) {
        if (!read_record(&reader, &service->profiles[index])) {
            companion_u5_profile_emotion_init(service);
            return false;
        }
        service->slot_epochs[index] = read_u32(&reader);
    }
    for (uint8_t slot_index = 0U; slot_index < COMPANION_U5_PROFILE_MAX_PROFILES; ++slot_index) {
        for (uint8_t replay_index = 0U;
             replay_index < COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE; ++replay_index) {
            service->replay_ids[slot_index][replay_index] = read_u32(&reader);
        }
        service->replay_counts[slot_index] = read_u8(&reader);
        service->replay_next[slot_index] = read_u8(&reader);
        {
            const uint8_t replay_identity_present = read_u8(&reader);
            if (!is_boolean(replay_identity_present)) {
                companion_u5_profile_emotion_init(service);
                return false;
            }
            service->replay_identity_present[slot_index] = replay_identity_present != 0U;
        }
        read_bytes(&reader, service->replay_identity_keys[slot_index],
                   COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE);
        if (!reader.valid ||
            service->replay_counts[slot_index] > COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE ||
            service->replay_next[slot_index] >= COMPANION_U5_PROFILE_OBSERVATION_HISTORY_SIZE) {
            companion_u5_profile_emotion_init(service);
            return false;
        }
    }
    (void)read_u32(&reader);
    if (!reader.valid || reader.position != slot_length) {
        companion_u5_profile_emotion_init(service);
        return false;
    }
    for (uint8_t left = 0U; left < COMPANION_U5_PROFILE_MAX_PROFILES; ++left) {
        if (!service->profiles[left].occupied) {
            continue;
        }
        if (!service->replay_identity_present[left] ||
            memcmp(service->profiles[left].identity_key, service->replay_identity_keys[left],
                   COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE) != 0) {
            companion_u5_profile_emotion_init(service);
            return false;
        }
        for (uint8_t right = (uint8_t)(left + 1U); right < COMPANION_U5_PROFILE_MAX_PROFILES;
             ++right) {
            if (service->profiles[right].occupied &&
                memcmp(service->profiles[left].identity_key, service->profiles[right].identity_key,
                       COMPANION_U5_PROFILE_IDENTITY_KEY_SIZE) == 0) {
                companion_u5_profile_emotion_init(service);
                return false;
            }
        }
    }
    if (generation != NULL) {
        *generation = parsed_generation;
    }
    return true;
}

bool companion_u5_profile_journal_select_newest(const uint8_t *slot_a, size_t slot_a_length,
                                                const uint8_t *slot_b, size_t slot_b_length,
                                                companion_u5_profile_emotion_service_t *service,
                                                uint32_t *generation, uint8_t *active_slot) {
    uint32_t generation_a = 0U;
    uint32_t generation_b = 0U;
    const bool valid_a = slot_header(slot_a, slot_a_length, &generation_a);
    const bool valid_b = slot_header(slot_b, slot_b_length, &generation_b);
    const uint8_t *selected_slot;
    size_t selected_length;
    uint8_t selected_index;

    if (service == NULL || (!valid_a && !valid_b) ||
        (valid_a && valid_b && generation_a == generation_b)) {
        if (service != NULL) {
            companion_u5_profile_emotion_init(service);
        }
        return false;
    }
    if (valid_a && (!valid_b || generation_is_newer(generation_a, generation_b))) {
        selected_slot = slot_a;
        selected_length = slot_a_length;
        selected_index = 0U;
    } else {
        selected_slot = slot_b;
        selected_length = slot_b_length;
        selected_index = 1U;
    }
    if (!companion_u5_profile_journal_decode(selected_slot, selected_length, service, generation)) {
        const uint8_t *fallback_slot = selected_index == 0U ? slot_b : slot_a;
        const size_t fallback_length = selected_index == 0U ? slot_b_length : slot_a_length;
        const uint8_t fallback_index = selected_index == 0U ? 1U : 0U;
        if (!companion_u5_profile_journal_decode(fallback_slot, fallback_length, service,
                                                 generation)) {
            return false;
        }
        selected_index = fallback_index;
    }
    if (active_slot != NULL) {
        *active_slot = selected_index;
    }
    return true;
}

bool companion_u5_profile_journal_restore(companion_u5_profile_journal_t *journal,
                                          companion_u5_profile_emotion_service_t *service) {
    uint8_t slot[COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES];
    size_t length = 0U;
    uint32_t generation_a = 0U;
    uint32_t generation_b = 0U;
    uint32_t restored_generation = 0U;
    bool valid_a;
    bool valid_b;
    uint8_t selected;
    uint8_t fallback;

    if (journal == NULL || !journal->initialized || service == NULL) {
        if (service != NULL) {
            companion_u5_profile_emotion_init(service);
        }
        return false;
    }
    journal->empty = false;
    journal->restore_fault = true;
    const bool read_a =
        journal->config.read_slot(journal->config.context, 0U, slot, sizeof(slot), &length);
    const bool empty_a = read_a && length == 0U;
    valid_a = read_a && slot_header(slot, length, &generation_a);
    length = 0U;
    const bool read_b =
        journal->config.read_slot(journal->config.context, 1U, slot, sizeof(slot), &length);
    const bool empty_b = read_b && length == 0U;
    valid_b = read_b && slot_header(slot, length, &generation_b);
    if ((!valid_a && !valid_b) || (valid_a && valid_b && generation_a == generation_b)) {
        companion_u5_profile_emotion_init(service);
        journal->empty = empty_a && empty_b;
        journal->restore_fault = !journal->empty;
        return false;
    }
    selected = valid_a && (!valid_b || generation_is_newer(generation_a, generation_b)) ? 0U : 1U;
    fallback = selected == 0U ? 1U : 0U;
    if (!journal->config.read_slot(journal->config.context, selected, slot, sizeof(slot),
                                   &length) ||
        !companion_u5_profile_journal_decode(slot, length, service, &restored_generation)) {
        const bool fallback_valid = fallback == 0U ? valid_a : valid_b;
        if (!fallback_valid ||
            !journal->config.read_slot(journal->config.context, fallback, slot, sizeof(slot),
                                       &length) ||
            !companion_u5_profile_journal_decode(slot, length, service, &restored_generation)) {
            companion_u5_profile_emotion_init(service);
            return false;
        }
        selected = fallback;
    }
    journal->generation = restored_generation;
    journal->active_slot = selected;
    journal->restore_fault = false;
    return true;
}

bool companion_u5_profile_journal_save(companion_u5_profile_journal_t *journal,
                                       const companion_u5_profile_emotion_service_t *service) {
    uint8_t encoded[COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES];
    /* Expected bytes are needed only until comparison, then reuse that
     * storage for semantic decoding to keep the runtime stack bounded. */
    union {
        uint8_t expected[COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES];
        companion_u5_profile_emotion_service_t decoded;
    } verification;
    size_t encoded_length = 0U;
    size_t verified_length = 0U;
    uint32_t verified_generation = 0U;
    uint32_t next_generation;
    uint8_t destination;

    if (journal == NULL || !journal->initialized || service == NULL) {
        return false;
    }
    next_generation = journal->generation + 1U;
    /* cppcheck-suppress knownConditionTrueFalse -- intentional uint32 wrap handling. */
    if (next_generation == 0U) {
        next_generation = 1U;
    }
    destination = journal->active_slot == 0U ? 1U : 0U;
    if (!companion_u5_profile_journal_encode(service, next_generation, verification.expected,
                                             sizeof(verification.expected), &encoded_length) ||
        !journal->config.write_slot(journal->config.context, destination, verification.expected,
                                    encoded_length) ||
        !journal->config.read_slot(journal->config.context, destination, encoded, sizeof(encoded),
                                   &verified_length) ||
        verified_length != encoded_length ||
        memcmp(encoded, verification.expected, encoded_length) != 0 ||
        !companion_u5_profile_journal_decode(encoded, verified_length, &verification.decoded,
                                             &verified_generation) ||
        verified_generation != next_generation) {
        return false;
    }
    journal->active_slot = destination;
    journal->generation = next_generation;
    journal->empty = false;
    return true;
}
