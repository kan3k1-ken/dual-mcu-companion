#include "u5_cota_admission_journal.h"

#include "u5_cota_package.h"

#include <string.h>

#define ADMISSION_RECORD_MAGIC UINT32_C(0x314a4143) /* ASCII CAJ1, little endian. */
#define ADMISSION_RECORD_VERSION_LEGACY UINT16_C(1)
#define ADMISSION_RECORD_VERSION_BASELINE UINT16_C(2)
#define ADMISSION_RECORD_VERSION_DECISION UINT16_C(3)
#define ADMISSION_RECORD_VERSION_VERIFIED UINT16_C(4)
#define ADMISSION_RECORD_BASELINE_OFFSET COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET
#define ADMISSION_RECORD_BASELINE_CRC_OFFSET (ADMISSION_RECORD_BASELINE_OFFSET + 4U)
#define ADMISSION_RECORD_DECISION_MARKER_OFFSET ADMISSION_RECORD_BASELINE_CRC_OFFSET
#define ADMISSION_RECORD_DECISION_CRC_OFFSET (ADMISSION_RECORD_DECISION_MARKER_OFFSET + 4U)
#define ADMISSION_RECORD_DECISION_MARKER UINT32_C(0x31434455) /* ASCII UDC1. */
/* V4 uses the V3 marker position for the signed U5 image size. A subsequent
 * decision is still written in the existing V3 format and cannot resume staging. */
#define ADMISSION_RECORD_IMAGE_BYTES_OFFSET ADMISSION_RECORD_DECISION_MARKER_OFFSET
_Static_assert(ADMISSION_RECORD_DECISION_CRC_OFFSET + 4U <=
                   COMPANION_U5_COTA_ADMISSION_RECORD_BYTES,
               "Admission decision exceeds record");

static uint16_t read_le16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write_le16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void write_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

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

static bool erased(const uint8_t *record) {
    if (record == NULL) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_U5_COTA_ADMISSION_RECORD_BYTES; ++index) {
        if (record[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

static bool generation_after(uint32_t left, uint32_t right) {
    const uint32_t delta = left - right;
    return delta != 0U && delta < UINT32_C(0x80000000);
}

static bool hash_fields_valid(const uint8_t *body) {
    static const size_t offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    for (size_t index = 0U; index < sizeof(offsets) / sizeof(offsets[0]); ++index) {
        if (!nonzero(body + offsets[index], COMPANION_U5_COTA_HASH_BYTES)) {
            return false;
        }
    }
    return true;
}

bool companion_u5_cota_admission_body_validate(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES]) {
    if (body == NULL || memcmp(body, "CJD1", 4U) != 0 || read_le32(body + 4U) == 0U ||
        read_le32(body + 8U) <= COMPANION_U5_COTA_DATA_OFFSET ||
        read_le32(body + 8U) > COMPANION_U5_COTA_MAX_PACKAGE_BYTES || !hash_fields_valid(body)) {
        return false;
    }
    for (size_t index = 0U; index < 2U; ++index) {
        const uint32_t source = read_le32(body + 240U + index * 4U);
        const uint32_t floor = read_le32(body + 248U + index * 4U);
        const uint32_t target = read_le32(body + 256U + index * 4U);
        if (source > floor || floor >= target) {
            return false;
        }
    }
    return true;
}

static bool record_encode(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t generation,
                          uint32_t baseline_mask, bool with_baseline, bool with_decision,
                          uint32_t image_bytes, uint8_t *record, size_t size) {
    if (body == NULL || record == NULL || size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES ||
        generation == 0U || (with_decision && !with_baseline) ||
        !companion_u5_cota_admission_body_validate(body)) {
        return false;
    }
    memset(record, 0, size);
    write_le32(record, ADMISSION_RECORD_MAGIC);
    write_le16(record + 4U, with_decision ? ADMISSION_RECORD_VERSION_DECISION
                                          : (with_baseline ? ADMISSION_RECORD_VERSION_BASELINE
                                                           : ADMISSION_RECORD_VERSION_LEGACY));
    write_le16(record + 6U, 0U);
    write_le32(record + 8U, generation);
    write_le16(record + 12U, U5_COTA_ADMIT_BODY_BYTES);
    write_le16(record + 14U, 0U);
    memcpy(record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET, body, U5_COTA_ADMIT_BODY_BYTES);
    if (image_bytes != 0U) {
        if (!with_baseline || with_decision || baseline_mask == 0U ||
            image_bytes > COMPANION_U5_COTA_MAX_U5_IMAGE_BYTES ||
            image_bytes > read_le32(body + 8U) - COMPANION_U5_COTA_DATA_OFFSET) {
            return false;
        }
        write_le16(record + 4U, ADMISSION_RECORD_VERSION_VERIFIED);
        write_le32(record + ADMISSION_RECORD_BASELINE_OFFSET, baseline_mask);
        write_le32(record + ADMISSION_RECORD_IMAGE_BYTES_OFFSET, image_bytes);
        write_le32(record + ADMISSION_RECORD_DECISION_CRC_OFFSET,
                   crc32(record, ADMISSION_RECORD_DECISION_CRC_OFFSET));
        return true;
    }
    if (with_baseline) {
        if (baseline_mask == 0U) {
            return false;
        }
        write_le32(record + ADMISSION_RECORD_BASELINE_OFFSET, baseline_mask);
        if (with_decision) {
            write_le32(record + ADMISSION_RECORD_DECISION_MARKER_OFFSET,
                       ADMISSION_RECORD_DECISION_MARKER);
            write_le32(record + ADMISSION_RECORD_DECISION_CRC_OFFSET,
                       crc32(record, ADMISSION_RECORD_DECISION_CRC_OFFSET));
        } else {
            write_le32(record + ADMISSION_RECORD_BASELINE_CRC_OFFSET,
                       crc32(record, ADMISSION_RECORD_BASELINE_CRC_OFFSET));
        }
    } else {
        write_le32(record + COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET,
                   crc32(record, COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET));
    }
    return true;
}

bool companion_u5_cota_admission_record_encode(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                               uint32_t generation, uint8_t *record, size_t size) {
    return record_encode(body, generation, 0U, false, false, 0U, record, size);
}

bool companion_u5_cota_admission_record_encode_with_baseline(
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t generation, uint32_t baseline_mask,
    uint8_t *record, size_t size) {
    return record_encode(body, generation, baseline_mask, true, false, 0U, record, size);
}

#if defined(__GNUC__) || defined(__clang__)
#define ADMISSION_NOINLINE __attribute__((noinline))
#else
#define ADMISSION_NOINLINE
#endif

static bool record_validate_view(const uint8_t *record, size_t size, uint32_t *generation,
                                 uint32_t *baseline_mask, bool *baseline_valid,
                                 bool *decision_present, uint16_t *version_out,
                                 uint32_t *verified_image_bytes_out) {
    if (record == NULL || generation == NULL || baseline_mask == NULL || baseline_valid == NULL ||
        decision_present == NULL || version_out == NULL || verified_image_bytes_out == NULL ||
        size != COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) {
        return false;
    }
    const uint16_t version = read_le16(record + 4U);
    const bool verified = version == ADMISSION_RECORD_VERSION_VERIFIED;
    const size_t crc_offset = (version == ADMISSION_RECORD_VERSION_DECISION || verified)
                                  ? ADMISSION_RECORD_DECISION_CRC_OFFSET
                                  : (version == ADMISSION_RECORD_VERSION_BASELINE
                                         ? ADMISSION_RECORD_BASELINE_CRC_OFFSET
                                         : COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET);
    if (read_le32(record) != ADMISSION_RECORD_MAGIC ||
        (version != ADMISSION_RECORD_VERSION_LEGACY &&
         version != ADMISSION_RECORD_VERSION_BASELINE &&
         version != ADMISSION_RECORD_VERSION_DECISION && !verified) ||
        read_le16(record + 6U) != 0U || read_le32(record + 8U) == 0U ||
        read_le16(record + 12U) != U5_COTA_ADMIT_BODY_BYTES || read_le16(record + 14U) != 0U ||
        (version != ADMISSION_RECORD_VERSION_LEGACY &&
         read_le32(record + ADMISSION_RECORD_BASELINE_OFFSET) == 0U) ||
        (version == ADMISSION_RECORD_VERSION_DECISION &&
         read_le32(record + ADMISSION_RECORD_DECISION_MARKER_OFFSET) !=
             ADMISSION_RECORD_DECISION_MARKER) ||
        read_le32(record + crc_offset) != crc32(record, crc_offset)) {
        return false;
    }
    for (size_t index = crc_offset + COMPANION_U5_COTA_ADMISSION_RECORD_CRC_BYTES;
         index < COMPANION_U5_COTA_ADMISSION_RECORD_BYTES; ++index) {
        if (record[index] != 0U) {
            return false;
        }
    }
    const uint8_t *body = record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET;
    const uint32_t image_bytes = read_le32(record + ADMISSION_RECORD_IMAGE_BYTES_OFFSET);
    if (!companion_u5_cota_admission_body_validate(body) ||
        (verified && (image_bytes == 0U || image_bytes > COMPANION_U5_COTA_MAX_U5_IMAGE_BYTES ||
                      image_bytes > read_le32(body + 8U) - COMPANION_U5_COTA_DATA_OFFSET))) {
        return false;
    }
    *generation = read_le32(record + 8U);
    *baseline_valid = version != ADMISSION_RECORD_VERSION_LEGACY;
    *baseline_mask = *baseline_valid ? read_le32(record + ADMISSION_RECORD_BASELINE_OFFSET) : 0U;
    *decision_present = version == ADMISSION_RECORD_VERSION_DECISION;
    *version_out = version;
    *verified_image_bytes_out = verified ? image_bytes : 0U;
    return true;
}

static bool record_decode(const uint8_t *record, size_t size,
                          uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t *generation,
                          uint32_t *baseline_mask, bool *baseline_valid, bool *decision_present) {
    uint16_t version = 0U;
    uint32_t verified_image_bytes = 0U;
    if (body == NULL) {
        return false;
    }
    if (!record_validate_view(record, size, generation, baseline_mask, baseline_valid,
                              decision_present, &version, &verified_image_bytes)) {
        memset(body, 0, U5_COTA_ADMIT_BODY_BYTES);
        return false;
    }
    memcpy(body, record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET, U5_COTA_ADMIT_BODY_BYTES);
    return true;
}

bool companion_u5_cota_admission_record_decode(const uint8_t *record, size_t size,
                                               uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                               uint32_t *generation) {
    uint32_t baseline_mask;
    bool baseline_valid;
    bool decision_present;
    return record_decode(record, size, body, generation, &baseline_mask, &baseline_valid,
                         &decision_present);
}

bool companion_u5_cota_admission_select(const uint8_t *slot0, const uint8_t *slot1,
                                        companion_u5_cota_admission_state_t *selected) {
    uint32_t generations[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    uint32_t baseline_masks[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    bool baseline_valid[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {false, false};
    bool decision_present[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {false, false};
    uint16_t versions[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    uint32_t verified_bytes[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    const bool valid0 = record_validate_view(
        slot0, COMPANION_U5_COTA_ADMISSION_RECORD_BYTES, &generations[0], &baseline_masks[0],
        &baseline_valid[0], &decision_present[0], &versions[0], &verified_bytes[0]);
    const bool valid1 = record_validate_view(
        slot1, COMPANION_U5_COTA_ADMISSION_RECORD_BYTES, &generations[1], &baseline_masks[1],
        &baseline_valid[1], &decision_present[1], &versions[1], &verified_bytes[1]);
    uint8_t newest;

    if (selected == NULL || (!valid0 && !valid1)) {
        return false;
    }
    if (valid0 && valid1 && generations[0] == generations[1]) {
        if (memcmp(slot0, slot1, COMPANION_U5_COTA_ADMISSION_RECORD_BYTES) != 0) {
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
    const uint8_t *record = newest == 0U ? slot0 : slot1;
    *selected = (companion_u5_cota_admission_state_t){
        .generation = generations[newest],
        .peripheral_baseline_mask = baseline_masks[newest],
        .verified_image_bytes = verified_bytes[newest],
        .slot = newest,
        .initialized = true,
        .peripheral_baseline_valid = baseline_valid[newest],
        .decision_present = decision_present[newest],
    };
    memcpy(selected->body, record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET,
           sizeof(selected->body));
    return true;
}

companion_u5_cota_admission_load_result_t
companion_u5_cota_admission_load(const companion_u5_cota_admission_storage_t *storage,
                                 companion_u5_cota_admission_state_t *selected) {
    uint8_t record[COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    uint32_t generations[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    uint32_t baseline_masks[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    bool baseline_valid[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {false, false};
    bool decision_present[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {false, false};
    uint16_t versions[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    uint32_t verified_bytes[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {0U, 0U};
    bool erased0;
    bool erased1;
    bool valid0 = false;
    bool valid1 = false;
    uint8_t newest;
    if (selected != NULL) {
        memset(selected, 0, sizeof(*selected));
    }
    if (storage == NULL || selected == NULL || storage->read == NULL || storage->erase == NULL ||
        storage->program == NULL || !storage->read(storage->context, 0U, record, sizeof(record))) {
        return COMPANION_U5_COTA_ADMISSION_LOAD_IO_ERROR;
    }
    erased0 = erased(record);
    if (!erased0) {
        valid0 = record_validate_view(record, sizeof(record), &generations[0], &baseline_masks[0],
                                      &baseline_valid[0], &decision_present[0], &versions[0],
                                      &verified_bytes[0]);
        if (valid0) {
            memcpy(selected->body, record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET,
                   sizeof(selected->body));
        }
    }
    if (!storage->read(storage->context, 1U, record, sizeof(record))) {
        memset(selected, 0, sizeof(*selected));
        return COMPANION_U5_COTA_ADMISSION_LOAD_IO_ERROR;
    }
    erased1 = erased(record);
    if (erased0 && erased1) {
        memset(selected, 0, sizeof(*selected));
        return COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY;
    }
    if (!erased1) {
        valid1 = record_validate_view(record, sizeof(record), &generations[1], &baseline_masks[1],
                                      &baseline_valid[1], &decision_present[1], &versions[1],
                                      &verified_bytes[1]);
    }
    if (!valid0 && !valid1) {
        memset(selected, 0, sizeof(*selected));
        return COMPANION_U5_COTA_ADMISSION_LOAD_CORRUPT;
    }
    if (valid0 && valid1 && generations[0] == generations[1]) {
        if (versions[0] != versions[1] || baseline_masks[0] != baseline_masks[1] ||
            verified_bytes[0] != verified_bytes[1] ||
            memcmp(selected->body, record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET,
                   sizeof(selected->body)) != 0) {
            memset(selected, 0, sizeof(*selected));
            return COMPANION_U5_COTA_ADMISSION_LOAD_CORRUPT;
        }
        newest = 0U;
    } else if (valid0 && valid1 && !generation_after(generations[0], generations[1]) &&
               !generation_after(generations[1], generations[0])) {
        memset(selected, 0, sizeof(*selected));
        return COMPANION_U5_COTA_ADMISSION_LOAD_CORRUPT;
    } else {
        newest =
            !valid0 ? 1U : (!valid1 || generation_after(generations[0], generations[1]) ? 0U : 1U);
    }
    if (newest == 1U) {
        memcpy(selected->body, record + COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET,
               sizeof(selected->body));
    }
    selected->generation = generations[newest];
    selected->peripheral_baseline_mask = baseline_masks[newest];
    selected->verified_image_bytes = verified_bytes[newest];
    selected->slot = newest;
    selected->initialized = true;
    selected->peripheral_baseline_valid = baseline_valid[newest];
    selected->decision_present = decision_present[newest];
    return COMPANION_U5_COTA_ADMISSION_LOAD_VALID;
}

static ADMISSION_NOINLINE bool
encode_and_program_record(const companion_u5_cota_admission_storage_t *storage, uint8_t target_slot,
                          const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t next_generation,
                          uint32_t baseline_mask, bool with_baseline, bool with_decision,
                          uint32_t image_bytes) {
    /* STM32U5 QUADWORD programming requires an aligned source address. */
    _Alignas(16) uint8_t record[COMPANION_U5_COTA_ADMISSION_RECORD_BYTES];
    return record_encode(body, next_generation, baseline_mask, with_baseline, with_decision,
                         image_bytes, record, sizeof(record)) &&
           storage->erase(storage->context, target_slot) &&
           storage->program(storage->context, target_slot, record, sizeof(record));
}

static bool admission_write(const companion_u5_cota_admission_storage_t *storage,
                            const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t baseline_mask,
                            bool with_baseline, uint32_t image_bytes,
                            companion_u5_cota_admission_state_t *selected) {
    companion_u5_cota_admission_state_t state;
    uint8_t target_slot;
    uint32_t next_generation;
    const companion_u5_cota_admission_load_result_t load_result =
        companion_u5_cota_admission_load(storage, &state);

    if (storage == NULL || body == NULL || selected == NULL ||
        !companion_u5_cota_admission_body_validate(body) ||
        (load_result != COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY &&
         load_result != COMPANION_U5_COTA_ADMISSION_LOAD_VALID)) {
        return false;
    }
    if (load_result == COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY) {
        target_slot = 0U;
        next_generation = 1U;
    } else {
        if (state.generation == UINT32_MAX || state.decision_present) {
            return false;
        }
        target_slot = (uint8_t)(state.slot ^ 1U);
        next_generation = state.generation + 1U;
    }
    if (!encode_and_program_record(storage, target_slot, body, next_generation, baseline_mask,
                                   with_baseline, false, image_bytes)) {
        return false;
    }
    if (companion_u5_cota_admission_load(storage, &state) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        state.slot != target_slot || state.generation != next_generation ||
        memcmp(state.body, body, U5_COTA_ADMIT_BODY_BYTES) != 0 ||
        state.peripheral_baseline_valid != with_baseline ||
        state.peripheral_baseline_mask != baseline_mask || state.decision_present ||
        state.verified_image_bytes != image_bytes) {
        return false;
    }
    *selected = state;
    return true;
}

bool companion_u5_cota_admission_write(const companion_u5_cota_admission_storage_t *storage,
                                       const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                       companion_u5_cota_admission_state_t *selected) {
    return admission_write(storage, body, 0U, false, 0U, selected);
}

bool companion_u5_cota_admission_write_with_baseline(
    const companion_u5_cota_admission_storage_t *storage,
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t baseline_mask,
    companion_u5_cota_admission_state_t *selected) {
    return admission_write(storage, body, baseline_mask, true, 0U, selected);
}

bool companion_u5_cota_admission_write_verified(
    const companion_u5_cota_admission_storage_t *storage,
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t baseline_mask, uint32_t image_bytes,
    companion_u5_cota_admission_state_t *selected) {
    return image_bytes != 0U &&
           admission_write(storage, body, baseline_mask, true, image_bytes, selected);
}

bool companion_u5_cota_admission_write_decision(
    const companion_u5_cota_admission_storage_t *storage,
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], companion_u5_cota_decision_authorize_fn authorize,
    void *authorize_context, companion_u5_cota_admission_state_t *selected) {
    companion_u5_cota_admission_state_t state;
    uint8_t target_slot;
    uint32_t next_generation;
    uint32_t baseline_mask;
    if (storage == NULL || body == NULL || authorize == NULL || selected == NULL ||
        !companion_u5_cota_admission_body_validate(body) ||
        companion_u5_cota_admission_load(storage, &state) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !state.peripheral_baseline_valid || state.peripheral_baseline_mask == 0U ||
        memcmp(state.body, body, sizeof(state.body)) != 0 ||
        !authorize(authorize_context, body, &state)) {
        return false;
    }
    if (state.decision_present) {
        *selected = state;
        return true;
    }
    if (state.generation == UINT32_MAX) {
        return false;
    }
    target_slot = (uint8_t)(state.slot ^ 1U);
    next_generation = state.generation + 1U;
    baseline_mask = state.peripheral_baseline_mask;
    if (!encode_and_program_record(storage, target_slot, body, next_generation, baseline_mask, true,
                                   true, 0U) ||
        companion_u5_cota_admission_load(storage, &state) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !state.decision_present || state.slot != target_slot ||
        state.generation != next_generation || state.peripheral_baseline_mask != baseline_mask ||
        memcmp(state.body, body, sizeof(state.body)) != 0) {
        return false;
    }
    *selected = state;
    return true;
}
