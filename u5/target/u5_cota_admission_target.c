#include "u5_cota_admission_target.h"

#include "u5_cota_trust_policy_target.h"
#include "u5_cota_snapshot.h"
#include "u5_ota_image_confirmation_target.h"
#include "u5_ota_rollback_counter_target.h"
#include "u5_ota_partitions.h"

#include "stm32u5xx_hal.h"

#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

#define U5_MCUBOOT_IMAGE_MAGIC UINT32_C(0x96f3b83d)
#define U5_MCUBOOT_IMAGE_HEADER_BYTES 32U
#define U5_MCUBOOT_TLV_PROTECTED_MAGIC UINT16_C(0x6908)
#define U5_MCUBOOT_TLV_INFO_MAGIC UINT16_C(0x6907)
#define U5_MCUBOOT_TLV_SECURITY_COUNTER UINT16_C(0x0050)
#define U5_MCUBOOT_TLV_HEADER_BYTES 4U
#define U5_COTA_IMAGE_READ_CHUNK 512U
#define U5_COTA_MCUBOOT_SWAP_NONE 1 /* BOOT_SWAP_TYPE_NONE, also used by U5DS v1. */
#define U5_COTA_MCUBOOT_SWAP_TEST 2
#define U5_COTA_MCUBOOT_SWAP_REVERT 4

static const uint8_t k_admission_domain[] = "COTA-ADMISSION-V1";
static const uint8_t k_joint_decision_domain[] = "COTA-JOINT-DECISION-V1";

static bool joint_decision_id(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                              uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]) {
    struct tc_sha256_state_struct sha;
    return body != NULL && digest != NULL && tc_sha256_init(&sha) == TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, k_joint_decision_domain, sizeof(k_joint_decision_domain)) ==
               TC_CRYPTO_SUCCESS &&
           tc_sha256_update(&sha, body, U5_COTA_ADMIT_BODY_BYTES) == TC_CRYPTO_SUCCESS &&
           tc_sha256_final(digest, &sha) == TC_CRYPTO_SUCCESS;
}

static uint16_t read_le16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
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
    for (size_t index = 0U; index < length; ++index) {
        const uint8_t value_byte = (uint8_t)value[index];
        if (value_byte < 0x21U || value_byte > 0x7eU) {
            return false;
        }
    }
    return true;
}

/* An unbound first-source policy has no accepted manifest to invalidate.
 * Read back one protected same-root Trust successor without rebooting; bound
 * policies still require an exact generation. Environment/keys, empty journals,
 * confirmed image, floors and authenticated peer provenance are checked by the
 * callers. This helper neither writes storage nor accepts a peer-provided root. */
static bool source_trust_generation_matches(const companion_u5_cota_trust_state_t *cached,
                                            const companion_u5_cota_trust_state_t *current,
                                            bool bootstrap) {
    return (current->generation == cached->generation &&
            current->snapshot.epoch == cached->snapshot.epoch) ||
           (bootstrap && cached->generation != UINT32_MAX && cached->snapshot.epoch != UINT32_MAX &&
            current->generation == cached->generation + 1U &&
            current->snapshot.epoch == cached->snapshot.epoch + 1U);
}

static bool key_equal(const companion_u5_cota_key_t *left, const companion_u5_cota_key_t *right) {
    return left != NULL && right != NULL && left->enabled == right->enabled &&
           left->id_bytes == right->id_bytes &&
           memcmp(left->id, right->id, sizeof(left->id)) == 0 &&
           memcmp(left->public_key, right->public_key, sizeof(left->public_key)) == 0;
}

static bool policy_valid(const companion_u5_cota_policy_t *policy) {
    bool populated = false;
    if (policy == NULL || !valid_identifier(policy->environment, sizeof(policy->environment)) ||
        !valid_identifier(policy->channel, sizeof(policy->channel)) ||
        (strcmp(policy->environment, "development") != 0 &&
         strcmp(policy->environment, "release") != 0) ||
        (strcmp(policy->channel, "development") != 0 && strcmp(policy->channel, "beta") != 0 &&
         strcmp(policy->channel, "stable") != 0)) {
        return false;
    }
    for (size_t index = 0U; index < 2U; ++index) {
        const companion_u5_cota_key_t *key = &policy->keys[index];
        if (!valid_identifier(policy->hardware[index], sizeof(policy->hardware[index])) ||
            !valid_identifier(policy->current_version[index],
                              sizeof(policy->current_version[index]))) {
            return false;
        }
        if (!key->enabled) {
            continue;
        }
        if (key->id_bytes == 0U || key->id_bytes > sizeof(key->id) ||
            !companion_u5_cota_public_key_valid(key->public_key, sizeof(key->public_key)) ||
            !nonzero(key->id, key->id_bytes)) {
            return false;
        }
        populated = true;
    }
    if (!populated) {
        return false;
    }
    if (policy->keys[0].enabled && policy->keys[1].enabled &&
        ((policy->keys[0].id_bytes == policy->keys[1].id_bytes &&
          memcmp(policy->keys[0].id, policy->keys[1].id, policy->keys[0].id_bytes) == 0) ||
         memcmp(policy->keys[0].public_key, policy->keys[1].public_key,
                sizeof(policy->keys[0].public_key)) == 0)) {
        return false;
    }
    return true;
}

static bool policy_matches_trust(const companion_u5_cota_policy_t *policy,
                                 const companion_u5_cota_trust_snapshot_t *snapshot) {
    if (policy == NULL || snapshot == NULL ||
        strcmp(policy->environment, snapshot->environment) != 0) {
        return false;
    }
    return key_equal(&policy->keys[0], &snapshot->keys[0]) &&
           key_equal(&policy->keys[1], &snapshot->keys[1]);
}

static bool facts_equal(const companion_u5_cota_image_facts_t *left,
                        const companion_u5_cota_image_facts_t *right) {
    return left != NULL && right != NULL && left->valid == right->valid &&
           left->confirmed == right->confirmed &&
           left->candidate_running == right->candidate_running &&
           left->security_counter == right->security_counter &&
           left->rollback_floor == right->rollback_floor &&
           strcmp(left->hardware, right->hardware) == 0 &&
           strcmp(left->version, right->version) == 0 &&
           memcmp(left->image_hash, right->image_hash, sizeof(left->image_hash)) == 0;
}

static bool facts_usable(const companion_u5_cota_image_facts_t *facts) {
    return facts != NULL && facts->valid && facts->confirmed &&
           valid_identifier(facts->hardware, sizeof(facts->hardware)) &&
           valid_identifier(facts->version, sizeof(facts->version)) &&
           nonzero(facts->image_hash, sizeof(facts->image_hash));
}

static bool selections_equal(const u5_cota_admit_selection_t *left,
                             const u5_cota_admit_selection_t *right) {
    return left != NULL && right != NULL && left->transaction == right->transaction &&
           left->bytes == right->bytes && left->epoch == right->epoch &&
           memcmp(left->package, right->package, sizeof(left->package)) == 0 &&
           memcmp(left->policy, right->policy, sizeof(left->policy)) == 0;
}

static bool body_matches_selection(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                   const u5_cota_admit_selection_t *selection) {
    return body != NULL && selection != NULL && read_le32(body + 4U) == selection->transaction &&
           read_le32(body + 8U) == selection->bytes &&
           memcmp(body + 12U, selection->package, sizeof(selection->package)) == 0 &&
           read_le32(body + 76U) == selection->epoch &&
           memcmp(body + 80U, selection->policy, sizeof(selection->policy)) == 0;
}

static bool storage_slot_valid(uint8_t slot, size_t size) {
    return slot < COMPANION_U5_COTA_ADMISSION_SLOT_COUNT &&
           size == COMPANION_U5_COTA_ADMISSION_RECORD_BYTES;
}

bool companion_u5_cota_admission_target_parse_mcuboot_header(
    const uint8_t header[U5_MCUBOOT_IMAGE_HEADER_BYTES],
    companion_u5_cota_mcuboot_header_view_t *view) {
    if (header == NULL || view == NULL || read_le32(header) != U5_MCUBOOT_IMAGE_MAGIC) {
        return false;
    }
    *view = (companion_u5_cota_mcuboot_header_view_t){
        .header_size = read_le16(header + 8U),
        .protected_tlv_size = read_le16(header + 10U),
        .image_size = read_le32(header + 12U),
        .version_major = header[20U],
        .version_minor = header[21U],
        .version_revision = read_le16(header + 22U),
        .version_build = read_le32(header + 24U),
    };
    return true;
}

bool companion_u5_cota_admission_target_signed_image_bytes(
    const companion_u5_cota_mcuboot_header_view_t *header, const uint8_t protected_tlv[4],
    const uint8_t regular_tlv[4], uint32_t slot_bytes, uint32_t *signed_image_bytes) {
    uint32_t protected_start;
    uint32_t regular_start;
    uint16_t protected_bytes;
    uint16_t regular_bytes;

    if (header == NULL || protected_tlv == NULL || regular_tlv == NULL ||
        signed_image_bytes == NULL || slot_bytes < U5_MCUBOOT_IMAGE_HEADER_BYTES ||
        header->header_size < U5_MCUBOOT_IMAGE_HEADER_BYTES || header->header_size > slot_bytes ||
        header->image_size == 0U || header->image_size > slot_bytes - header->header_size ||
        header->protected_tlv_size < U5_MCUBOOT_TLV_HEADER_BYTES ||
        header->protected_tlv_size > slot_bytes - header->header_size - header->image_size) {
        return false;
    }
    protected_start = header->header_size + header->image_size;
    protected_bytes = read_le16(protected_tlv + 2U);
    if (read_le16(protected_tlv) != U5_MCUBOOT_TLV_PROTECTED_MAGIC ||
        protected_bytes != header->protected_tlv_size) {
        return false;
    }
    regular_start = protected_start + protected_bytes;
    if (regular_start > slot_bytes || slot_bytes - regular_start < U5_MCUBOOT_TLV_HEADER_BYTES ||
        read_le16(regular_tlv) != U5_MCUBOOT_TLV_INFO_MAGIC) {
        return false;
    }
    regular_bytes = read_le16(regular_tlv + 2U);
    if (regular_bytes < U5_MCUBOOT_TLV_HEADER_BYTES || regular_bytes > slot_bytes - regular_start) {
        return false;
    }
    *signed_image_bytes = regular_start + regular_bytes;
    return true;
}

static const uint32_t g_admission_slot_addresses[COMPANION_U5_COTA_ADMISSION_SLOT_COUNT] = {
    COMPANION_U5_OTA_ADMISSION_SLOT0_START,
    COMPANION_U5_OTA_ADMISSION_SLOT1_START,
};

static bool admission_target_read(void *context, uint8_t slot, uint8_t *record, size_t size) {
    (void)context;
    if (!storage_slot_valid(slot, size) || record == NULL) {
        return false;
    }
    memcpy(record, (const void *)(uintptr_t)g_admission_slot_addresses[slot], size);
    return true;
}

static bool admission_target_erase(void *context, uint8_t slot) {
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t page_error = UINT32_MAX;
    HAL_StatusTypeDef lock_status;
    bool success = false;
    (void)context;
    if (slot >= COMPANION_U5_COTA_ADMISSION_SLOT_COUNT || HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    erase.TypeErase = FLASH_TYPEERASE_PAGES;
    erase.Banks = FLASH_BANK_2;
    erase.Page = (g_admission_slot_addresses[slot] - UINT32_C(0x08100000)) /
                 COMPANION_U5_OTA_FLASH_PAGE_BYTES;
    erase.NbPages = 1U;
    if (HAL_FLASHEx_Erase(&erase, &page_error) == HAL_OK && page_error == UINT32_MAX) {
        success = true;
    }
    lock_status = HAL_FLASH_Lock();
    return success && lock_status == HAL_OK;
}

static bool admission_target_program(void *context, uint8_t slot, const uint8_t *record,
                                     size_t size) {
    HAL_StatusTypeDef lock_status;
    bool success = false;
    (void)context;
    if (!storage_slot_valid(slot, size) || record == NULL ||
        ((uintptr_t)record % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) != 0U ||
        (g_admission_slot_addresses[slot] % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) != 0U ||
        HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    for (size_t offset = 0U; offset < size; offset += COMPANION_U5_OTA_FLASH_PROGRAM_BYTES) {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_QUADWORD,
                              g_admission_slot_addresses[slot] + (uint32_t)offset,
                              (uint32_t)(uintptr_t)(record + offset)) != HAL_OK) {
            (void)HAL_FLASH_Lock();
            return false;
        }
    }
    success = memcmp((const void *)(uintptr_t)g_admission_slot_addresses[slot], record, size) == 0;
    lock_status = HAL_FLASH_Lock();
    return success && lock_status == HAL_OK;
}

static const companion_u5_cota_admission_storage_t *default_admission_storage(void) {
    static const companion_u5_cota_admission_storage_t storage = {
        .context = NULL,
        .read = admission_target_read,
        .erase = admission_target_erase,
        .program = admission_target_program,
    };
    return &storage;
}

static bool append_decimal(char *output, size_t capacity, size_t *used, uint32_t value) {
    char digits[10];
    size_t count = 0U;
    if (output == NULL || used == NULL || *used >= capacity) {
        return false;
    }
    do {
        digits[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U && count < sizeof(digits));
    if (count == 0U || count > capacity - *used - 1U) {
        return false;
    }
    while (count != 0U) {
        output[(*used)++] = digits[--count];
    }
    output[*used] = '\0';
    return true;
}

static bool make_version(char output[COMPANION_U5_COTA_TARGET_VERSION_BYTES],
                         const companion_u5_cota_mcuboot_header_view_t *header) {
    size_t used = 0U;
    if (output == NULL || header == NULL) {
        return false;
    }
    output[0] = '\0';
    memcpy(output, "u5-", 3U);
    used = 3U;
    if (!append_decimal(output, COMPANION_U5_COTA_TARGET_VERSION_BYTES, &used,
                        header->version_major) ||
        used >= COMPANION_U5_COTA_TARGET_VERSION_BYTES - 1U) {
        return false;
    }
    output[used++] = '.';
    if (!append_decimal(output, COMPANION_U5_COTA_TARGET_VERSION_BYTES, &used,
                        header->version_minor) ||
        used >= COMPANION_U5_COTA_TARGET_VERSION_BYTES - 1U) {
        return false;
    }
    output[used++] = '.';
    if (!append_decimal(output, COMPANION_U5_COTA_TARGET_VERSION_BYTES, &used,
                        header->version_revision) ||
        used >= COMPANION_U5_COTA_TARGET_VERSION_BYTES) {
        return false;
    }
    if (header->version_build != 0U) {
        if (used + 2U >= COMPANION_U5_COTA_TARGET_VERSION_BYTES) {
            return false;
        }
        output[used++] = '+';
        if (!append_decimal(output, COMPANION_U5_COTA_TARGET_VERSION_BYTES, &used,
                            header->version_build)) {
            return false;
        }
    }
    return used > 0U && used < COMPANION_U5_COTA_TARGET_VERSION_BYTES;
}

static bool read_primary_bytes(uint32_t offset, uint8_t *output, size_t length) {
    if (output == NULL || length == 0U || offset > COMPANION_U5_OTA_PRIMARY_BYTES ||
        length > COMPANION_U5_OTA_PRIMARY_BYTES - offset) {
        return false;
    }
    memcpy(output, (const void *)(uintptr_t)(COMPANION_U5_OTA_PRIMARY_START + offset), length);
    return true;
}

static bool target_primary_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    (void)context;
    return read_primary_bytes(offset, bytes, length);
}

bool companion_u5_cota_primary_measurement_begin(
    companion_u5_cota_primary_measurement_t *measurement, companion_u5_cota_primary_read_fn read,
    void *context) {
    uint32_t payload_end;
    if (measurement == NULL || read == NULL) {
        return false;
    }
    memset(measurement, 0, sizeof(*measurement));
    measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
    measurement->read = read;
    measurement->context = context;
    if (!read(context, 0U, measurement->header, sizeof(measurement->header)) ||
        !companion_u5_cota_admission_target_parse_mcuboot_header(measurement->header,
                                                                 &measurement->header_view)) {
        return false;
    }
    const companion_u5_cota_mcuboot_header_view_t *header = &measurement->header_view;
    if (header->header_size < U5_MCUBOOT_IMAGE_HEADER_BYTES || header->image_size == 0U ||
        header->image_size > COMPANION_U5_OTA_PRIMARY_BYTES - header->header_size ||
        header->protected_tlv_size < U5_MCUBOOT_TLV_HEADER_BYTES ||
        header->protected_tlv_size >
            COMPANION_U5_OTA_PRIMARY_BYTES - header->header_size - header->image_size) {
        return false;
    }
    payload_end = header->header_size + header->image_size;
    if (!read(context, payload_end, measurement->protected_tlv,
              sizeof(measurement->protected_tlv)) ||
        !read(context, payload_end + header->protected_tlv_size, measurement->regular_tlv,
              sizeof(measurement->regular_tlv)) ||
        !companion_u5_cota_admission_target_signed_image_bytes(
            header, measurement->protected_tlv, measurement->regular_tlv,
            COMPANION_U5_OTA_PRIMARY_BYTES, &measurement->signed_image_bytes) ||
        tc_sha256_init(&measurement->sha) != TC_CRYPTO_SUCCESS) {
        return false;
    }
    measurement->scan_offset = payload_end + U5_MCUBOOT_TLV_HEADER_BYTES;
    measurement->scan_end = payload_end + header->protected_tlv_size;
    measurement->state = COMPANION_U5_COTA_MEASURE_SCAN;
    return true;
}

bool companion_u5_cota_primary_measurement_step(
    companion_u5_cota_primary_measurement_t *measurement) {
    uint8_t chunk[U5_COTA_IMAGE_READ_CHUNK];
    if (measurement == NULL || measurement->read == NULL ||
        measurement->state == COMPANION_U5_COTA_MEASURE_IDLE ||
        measurement->state == COMPANION_U5_COTA_MEASURE_FAILED) {
        return false;
    }
    if (measurement->state == COMPANION_U5_COTA_MEASURE_READY) {
        return true;
    }
    if (measurement->state == COMPANION_U5_COTA_MEASURE_SCAN) {
        uint8_t entry[4];
        uint16_t length;
        if (measurement->scan_offset == measurement->scan_end) {
            measurement->state = measurement->counter_found ? COMPANION_U5_COTA_MEASURE_HASH
                                                            : COMPANION_U5_COTA_MEASURE_FAILED;
            return measurement->state != COMPANION_U5_COTA_MEASURE_FAILED;
        }
        if (measurement->scan_offset > measurement->scan_end ||
            measurement->scan_end - measurement->scan_offset < sizeof(entry) ||
            !measurement->read(measurement->context, measurement->scan_offset, entry,
                               sizeof(entry))) {
            measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
            return false;
        }
        length = read_le16(entry + 2U);
        measurement->scan_offset += sizeof(entry);
        if (length > measurement->scan_end - measurement->scan_offset) {
            measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
            return false;
        }
        if (read_le16(entry) == U5_MCUBOOT_TLV_SECURITY_COUNTER) {
            if (measurement->counter_found || length != sizeof(uint32_t) ||
                !measurement->read(measurement->context, measurement->scan_offset, entry,
                                   sizeof(uint32_t))) {
                measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
                return false;
            }
            measurement->security_counter = read_le32(entry);
            measurement->counter_offset = measurement->scan_offset;
            measurement->counter_found = true;
        }
        measurement->scan_offset += length;
        return true;
    }
    if (measurement->state == COMPANION_U5_COTA_MEASURE_HASH) {
        if (measurement->hashed_bytes >= measurement->signed_image_bytes) {
            measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
            return false;
        }
        size_t count = measurement->signed_image_bytes - measurement->hashed_bytes;
        if (count > sizeof(chunk)) {
            count = sizeof(chunk);
        }
        if (count == 0U ||
            !measurement->read(measurement->context, measurement->hashed_bytes, chunk, count) ||
            tc_sha256_update(&measurement->sha, chunk, count) != TC_CRYPTO_SUCCESS) {
            measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
            return false;
        }
        measurement->hashed_bytes += (uint32_t)count;
        if (measurement->hashed_bytes == measurement->signed_image_bytes) {
            measurement->state = COMPANION_U5_COTA_MEASURE_VERIFY;
        }
        return true;
    }
    if (measurement->state == COMPANION_U5_COTA_MEASURE_VERIFY) {
        uint8_t header[U5_MCUBOOT_IMAGE_HEADER_BYTES];
        uint8_t protected_tlv[U5_MCUBOOT_TLV_HEADER_BYTES];
        uint8_t regular_tlv[U5_MCUBOOT_TLV_HEADER_BYTES];
        uint8_t counter_header[U5_MCUBOOT_TLV_HEADER_BYTES];
        uint8_t counter[sizeof(uint32_t)];
        const uint32_t payload_end =
            measurement->header_view.header_size + measurement->header_view.image_size;
        if (!measurement->read(measurement->context, 0U, header, sizeof(header)) ||
            !measurement->read(measurement->context, payload_end, protected_tlv,
                               sizeof(protected_tlv)) ||
            !measurement->read(measurement->context,
                               payload_end + measurement->header_view.protected_tlv_size,
                               regular_tlv, sizeof(regular_tlv)) ||
            !measurement->read(measurement->context,
                               measurement->counter_offset - U5_MCUBOOT_TLV_HEADER_BYTES,
                               counter_header, sizeof(counter_header)) ||
            !measurement->read(measurement->context, measurement->counter_offset, counter,
                               sizeof(counter)) ||
            memcmp(header, measurement->header, sizeof(header)) != 0 ||
            memcmp(protected_tlv, measurement->protected_tlv, sizeof(protected_tlv)) != 0 ||
            memcmp(regular_tlv, measurement->regular_tlv, sizeof(regular_tlv)) != 0 ||
            read_le16(counter_header) != U5_MCUBOOT_TLV_SECURITY_COUNTER ||
            read_le16(counter_header + 2U) != sizeof(uint32_t) ||
            read_le32(counter) != measurement->security_counter ||
            tc_sha256_final(measurement->digest, &measurement->sha) != TC_CRYPTO_SUCCESS) {
            memset(measurement->digest, 0, sizeof(measurement->digest));
            measurement->state = COMPANION_U5_COTA_MEASURE_FAILED;
            return false;
        }
        measurement->state = COMPANION_U5_COTA_MEASURE_READY;
        return true;
    }
    return false;
}

bool companion_u5_cota_primary_measurement_result(
    const companion_u5_cota_primary_measurement_t *measurement, uint32_t *image_bytes,
    uint8_t image_sha256[COMPANION_U5_COTA_HASH_BYTES], uint32_t *security_counter,
    companion_u5_cota_mcuboot_header_view_t *header_view) {
    if (measurement == NULL || measurement->state != COMPANION_U5_COTA_MEASURE_READY ||
        image_bytes == NULL || image_sha256 == NULL || security_counter == NULL ||
        header_view == NULL) {
        return false;
    }
    *image_bytes = measurement->signed_image_bytes;
    memcpy(image_sha256, measurement->digest, COMPANION_U5_COTA_HASH_BYTES);
    *security_counter = measurement->security_counter;
    *header_view = measurement->header_view;
    return true;
}

static bool read_running_image_identity_with_header(
    uint32_t *image_bytes, uint8_t image_sha256[COMPANION_U5_COTA_HASH_BYTES],
    uint32_t *security_counter, companion_u5_ota_image_state_t *confirmation_state,
    companion_u5_cota_mcuboot_header_view_t *measured_header) {
    companion_u5_ota_image_confirmation_t confirmation;
    companion_u5_ota_image_state_t state;
    companion_u5_cota_primary_measurement_t measurement;
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    uint32_t measured_bytes;
    uint32_t measured_counter;

    if (image_bytes == NULL || image_sha256 == NULL || security_counter == NULL ||
        confirmation_state == NULL || measured_header == NULL) {
        return false;
    }
    if (!companion_u5_cota_primary_measurement_begin(&measurement, target_primary_read, NULL)) {
        return false;
    }
    while (measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
        if (!companion_u5_cota_primary_measurement_step(&measurement)) {
            return false;
        }
    }
    if (!companion_u5_cota_primary_measurement_result(&measurement, &measured_bytes, digest,
                                                      &measured_counter, measured_header) ||
        !companion_u5_ota_image_confirmation_target_init(&confirmation) ||
        !companion_u5_ota_image_confirmation_state(&confirmation, &state)) {
        return false;
    }
    *image_bytes = measured_bytes;
    memcpy(image_sha256, digest, sizeof(digest));
    *security_counter = measured_counter;
    *confirmation_state = state;
    return true;
}

bool companion_u5_cota_admission_target_read_running_image_identity(
    uint32_t *image_bytes, uint8_t image_sha256[COMPANION_U5_COTA_HASH_BYTES],
    uint32_t *security_counter, companion_u5_ota_image_state_t *confirmation_state) {
    companion_u5_cota_mcuboot_header_view_t header_view;
    return read_running_image_identity_with_header(image_bytes, image_sha256, security_counter,
                                                   confirmation_state, &header_view);
}

bool companion_u5_cota_admission_target_read_local_facts(void *context,
                                                         companion_u5_cota_image_facts_t *facts) {
    companion_u5_cota_admission_target_t *target = context;
    companion_u5_ota_image_state_t confirmation_state;
    companion_u5_cota_mcuboot_header_view_t header_view;
    uint32_t image_bytes;

    if (target == NULL || facts == NULL) {
        return false;
    }
    memset(facts, 0, sizeof(*facts));
    if (!read_running_image_identity_with_header(&image_bytes, facts->image_hash,
                                                 &facts->security_counter, &confirmation_state,
                                                 &header_view) ||
        image_bytes == 0U || confirmation_state != COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED ||
        !make_version(facts->version, &header_view)) {
        return false;
    }
    memcpy(facts->hardware, "STM32U575", sizeof("STM32U575"));
    facts->rollback_floor = target->rollback.counter;
    facts->confirmed = true;
    facts->valid = true;
    return true;
}

static bool target_eligible(void *context, const u5_cota_admit_selection_t *selection) {
    companion_u5_cota_admission_target_t *target = context;
    if (target == NULL || selection == NULL || !target->bindable ||
        selection->epoch != target->trust.snapshot.epoch ||
        memcmp(selection->policy, target->policy_sha256, sizeof(target->policy_sha256)) != 0 ||
        !facts_usable(&target->local_facts)) {
        return false;
    }
    if (!target->journal.initialized) {
        return true;
    }
    return read_le32(target->journal.body + 4U) == selection->transaction &&
           read_le32(target->journal.body + 8U) == selection->bytes &&
           memcmp(target->journal.body + 12U, selection->package, 32U) == 0 &&
           read_le32(target->journal.body + 76U) == selection->epoch &&
           memcmp(target->journal.body + 80U, selection->policy, 32U) == 0;
}

static bool manifest_matches_facts(const companion_u5_cota_admission_target_t *target,
                                   const companion_u5_cota_manifest_t *manifest,
                                   const companion_u5_cota_image_facts_t *local,
                                   const companion_u5_cota_image_facts_t *peer) {
    if (target == NULL || manifest == NULL || local == NULL || peer == NULL ||
        strcmp(manifest->environment, target->policy.environment) != 0 ||
        strcmp(manifest->channel, target->policy.channel) != 0 || !facts_usable(local) ||
        !facts_usable(peer)) {
        return false;
    }
    const companion_u5_cota_image_facts_t *facts[2] = {local, peer};
    for (size_t index = 0U; index < 2U; ++index) {
        const companion_u5_cota_image_t *image = &manifest->images[index];
        if (strcmp(image->hardware, target->policy.hardware[index]) != 0 ||
            strcmp(image->from_version, target->policy.current_version[index]) != 0 ||
            strcmp(image->hardware, facts[index]->hardware) != 0 ||
            strcmp(image->from_version, facts[index]->version) != 0 ||
            facts[index]->rollback_floor != target->policy.rollback_floor[index] ||
            facts[index]->security_counter > target->policy.rollback_floor[index] ||
            image->security_counter <= target->policy.rollback_floor[index] ||
            image->security_counter <= facts[index]->security_counter ||
            !nonzero(image->sha256, sizeof(image->sha256))) {
            return false;
        }
    }
    return nonzero(manifest->manifest_sha256, sizeof(manifest->manifest_sha256));
}

static void put_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool target_build_body(void *context, const u5_cota_admit_selection_t *selection,
                              const companion_u5_cota_manifest_t *manifest,
                              uint8_t body[U5_COTA_ADMIT_BODY_BYTES]) {
    companion_u5_cota_admission_target_t *target = context;
    companion_u5_cota_image_facts_t local;
    companion_u5_cota_image_facts_t peer;
    if (target == NULL || selection == NULL || manifest == NULL || body == NULL ||
        !target->bindable || !target_eligible(target, selection) ||
        target->read_local_facts == NULL ||
        (target->read_peer_facts == NULL && target->read_peer_facts_bound == NULL) ||
        !target->read_local_facts(target->local_context, &local) ||
        (target->read_peer_facts_bound != NULL
             ? !target->read_peer_facts_bound(target->peer_context, selection, manifest, &peer)
             : !target->read_peer_facts(target->peer_context, manifest, &peer)) ||
        !manifest_matches_facts(target, manifest, &local, &peer)) {
        return false;
    }
    memset(body, 0, U5_COTA_ADMIT_BODY_BYTES);
    memcpy(body, "CJD1", 4U);
    put_le32(body + 4U, selection->transaction);
    put_le32(body + 8U, selection->bytes);
    memcpy(body + 12U, selection->package, 32U);
    memcpy(body + 44U, manifest->manifest_sha256, 32U);
    put_le32(body + 76U, selection->epoch);
    memcpy(body + 80U, selection->policy, 32U);
    memcpy(body + 112U, local.image_hash, 32U);
    memcpy(body + 144U, peer.image_hash, 32U);
    memcpy(body + 176U, manifest->images[0].sha256, 32U);
    memcpy(body + 208U, manifest->images[1].sha256, 32U);
    put_le32(body + 240U, local.security_counter);
    put_le32(body + 244U, peer.security_counter);
    put_le32(body + 248U, local.rollback_floor);
    put_le32(body + 252U, peer.rollback_floor);
    put_le32(body + 256U, manifest->images[0].security_counter);
    put_le32(body + 260U, manifest->images[1].security_counter);
    if (!companion_u5_cota_admission_body_validate(body)) {
        return false;
    }
    target->pending_selection = *selection;
    target->pending_manifest = *manifest;
    target->pending_local_facts = local;
    target->pending_peer_facts = peer;
    memcpy(target->pending_body, body, sizeof(target->pending_body));
    target->pending_valid = true;
    return true;
}

static bool trust_current(const companion_u5_cota_admission_target_t *target) {
    companion_u5_cota_trust_state_t current;
    uint8_t digest[COMPANION_U5_COTA_HASH_BYTES];
    return target != NULL && target->trust_storage != NULL &&
           companion_u5_cota_trust_load(target->trust_storage, &current) &&
           current.generation == target->trust.generation &&
           current.snapshot.epoch == target->trust.snapshot.epoch &&
           companion_u5_cota_trust_snapshot_hash(&current.snapshot, digest) &&
           memcmp(digest, target->policy_sha256, sizeof(digest)) == 0 &&
           policy_matches_trust(&target->policy, &current.snapshot);
}

static bool target_publish(void *context, const u5_cota_admit_selection_t *selection,
                           const uint8_t *body, size_t length) {
    companion_u5_cota_admission_target_t *target = context;
    companion_u5_cota_image_facts_t local;
    companion_u5_cota_image_facts_t peer;
    companion_u5_ota_rollback_counter_t current_rollback;
    companion_u5_cota_admission_state_t current_journal;
    uint32_t pretrial_baseline_mask = 0U;
    if (target == NULL || selection == NULL || body == NULL || length != U5_COTA_ADMIT_BODY_BYTES ||
        !target->pending_valid || !selections_equal(selection, &target->pending_selection) ||
        !body_matches_selection(body, selection) ||
        memcmp(body, target->pending_body, length) != 0 || !target_eligible(target, selection) ||
        !trust_current(target) || target->read_local_facts == NULL ||
        (target->read_peer_facts == NULL && target->read_peer_facts_bound == NULL) ||
        !target->read_local_facts(target->local_context, &local) ||
        (target->read_peer_facts_bound != NULL
             ? !target->read_peer_facts_bound(target->peer_context, &target->pending_selection,
                                              &target->pending_manifest, &peer)
             : !target->read_peer_facts(target->peer_context, &target->pending_manifest, &peer)) ||
        !facts_usable(&local) || !facts_usable(&peer) ||
        !facts_equal(&local, &target->pending_local_facts) ||
        !facts_equal(&peer, &target->pending_peer_facts) ||
        !companion_u5_ota_rollback_counter_load(target->rollback_storage, &current_rollback) ||
        !companion_u5_cota_admission_body_validate(body)) {
        return false;
    }
    if (current_rollback.counter != target->rollback.counter ||
        current_rollback.generation != target->rollback.generation) {
        return false;
    }
    const companion_u5_cota_admission_load_result_t journal_result =
        companion_u5_cota_admission_load(target->admission_storage, &current_journal);
    if (journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_CORRUPT ||
        journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_IO_ERROR) {
        return false;
    }
    if (current_journal.initialized) {
        if (memcmp(current_journal.body, body, length) != 0 || current_journal.decision_present ||
            !current_journal.peripheral_baseline_valid) {
            return false;
        }
        if (current_journal.verified_image_bytes != 0U) {
            if (current_journal.verified_image_bytes != target->pending_manifest.images[0].bytes) {
                return false;
            }
            target->journal = current_journal;
            target->journal_result = journal_result;
            target->pending_valid = false;
            return true;
        }
        /* Upgrade an exact legacy admission only after full re-verification. */
        pretrial_baseline_mask = current_journal.peripheral_baseline_mask;
    } else if (target->read_pretrial_baseline == NULL ||
               !target->read_pretrial_baseline(target->pretrial_baseline_context,
                                               &pretrial_baseline_mask)) {
        return false;
    }
    if (!companion_u5_cota_admission_write_verified(
            target->admission_storage, body, pretrial_baseline_mask,
            target->pending_manifest.images[0].bytes, &target->journal)) {
        return false;
    }
    target->journal_result = COMPANION_U5_COTA_ADMISSION_LOAD_VALID;
    target->pending_valid = false;
    return memcmp(target->journal.body, body, length) == 0;
}

static bool install_resume_identity(void *context, uint32_t transaction,
                                    const companion_u5_cota_snapshot_t *peer,
                                    companion_u5_cota_image_identity_t *identity,
                                    bool trial_resume) {
    companion_u5_cota_snapshot_target_t *target = context;
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_ota_image_state_t state;
    uint8_t trust_hash[32], primary_hash[32];
    companion_u5_cota_mcuboot_header_view_t header;
    uint32_t primary_bytes, counter;
    const uint16_t trial_flags =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE | COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    if (target == NULL || !target->initialized || target->admission == NULL ||
        target->candidate_owner == NULL || target->candidate_fault ||
        target->read_swap_type == NULL ||
        !target->read_image_state(target->image_state_context, &state) || peer == NULL ||
        identity == NULL || transaction == 0U || !companion_u5_cota_snapshot_validate(peer) ||
        peer->flags != trial_flags || !peer->candidate_running || peer->trial_attempts == 0U ||
        peer->active_transaction != transaction || strcmp(peer->hardware, "ESP32-S3-N16R8") != 0 ||
        !companion_u5_cota_primary_measurement_result(&target->measurement, &primary_bytes,
                                                      primary_hash, &counter, &header) ||
        !companion_u5_cota_trust_load(target->admission->trust_storage, &target->scratch_trust) ||
        !companion_u5_cota_trust_snapshot_hash(&target->scratch_trust.snapshot, trust_hash) ||
        !companion_u5_ota_rollback_counter_load(target->admission->rollback_storage, &rollback) ||
        companion_u5_cota_admission_load(target->admission->admission_storage,
                                         &target->scratch_admission) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !target->scratch_admission.peripheral_baseline_valid ||
        target->scratch_admission.decision_present ||
        target->scratch_admission.verified_image_bytes == 0U) {
        return false;
    }
    const companion_u5_cota_trust_state_t *trust = &target->scratch_trust;
    const companion_u5_cota_admission_state_t *record = &target->scratch_admission;
    const uint8_t *body = record->body;
    if (read_le32(body + 4U) != transaction || peer->trust_epoch != trust->snapshot.epoch ||
        trust->snapshot.epoch != read_le32(body + 76U) ||
        memcmp(peer->trust_sha256, trust_hash, sizeof(trust_hash)) != 0 ||
        memcmp(body + 80U, trust_hash, sizeof(trust_hash)) != 0 ||
        memcmp(body + 12U, peer->active_package_sha256, 32U) != 0 ||
        memcmp(body + 208U, peer->image_sha256, 32U) != 0 ||
        rollback.counter != read_le32(body + 248U) ||
        peer->rollback_floor != read_le32(body + 252U) ||
        peer->security_counter != read_le32(body + 260U)) {
        return false;
    }
    const int swap_type = target->read_swap_type(target->swap_type_context);
    if (state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED) {
        if (target->candidate_recorded ||
            (swap_type != U5_COTA_MCUBOOT_SWAP_NONE &&
             !(trial_resume && swap_type == U5_COTA_MCUBOOT_SWAP_TEST)) ||
            memcmp(body + 112U, primary_hash, sizeof(primary_hash)) != 0 ||
            counter != read_le32(body + 240U) || counter != rollback.counter) {
            return false;
        }
    } else if (!trial_resume || state != COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE ||
               swap_type != U5_COTA_MCUBOOT_SWAP_REVERT || !target->candidate_recorded ||
               !target->candidate_owner->candidate_boot_recorded ||
               target->candidate_owner->recorded_transaction != transaction ||
               memcmp(target->candidate_owner->recorded_image_sha256, primary_hash, 32U) != 0 ||
               primary_bytes != record->verified_image_bytes ||
               memcmp(body + 176U, primary_hash, sizeof(primary_hash)) != 0 ||
               counter != read_le32(body + 256U) || counter <= rollback.counter) {
        return false;
    }
    struct tc_sha256_state_struct sha;
    companion_u5_cota_image_identity_t result = {.image_bytes = record->verified_image_bytes,
                                                 .security_counter = read_le32(body + 256U)};
    if (tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, k_admission_domain, sizeof(k_admission_domain)) !=
            TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, body, sizeof(record->body)) != TC_CRYPTO_SUCCESS ||
        tc_sha256_final(result.admission_sha256, &sha) != TC_CRYPTO_SUCCESS) {
        return false;
    }
    memcpy(result.manifest_sha256, body + 44U, 32U);
    memcpy(result.image_sha256, body + 176U, 32U);
    *identity = result;
    return true;
}

bool companion_u5_cota_snapshot_target_install_resume(
    void *context, uint32_t transaction, const companion_u5_cota_snapshot_t *peer,
    companion_u5_cota_image_identity_t *identity) {
    return install_resume_identity(context, transaction, peer, identity, false);
}

bool companion_u5_cota_snapshot_target_trial_resume(void *context, uint32_t transaction,
                                                    const companion_u5_cota_snapshot_t *peer,
                                                    companion_u5_cota_image_identity_t *identity) {
    return install_resume_identity(context, transaction, peer, identity, true);
}

void companion_u5_cota_admission_target_abort(void *context) {
    companion_u5_cota_admission_target_t *target = context;
    if (target == NULL) {
        return;
    }
    target->pending_valid = false;
    memset(&target->pending_manifest, 0, sizeof(target->pending_manifest));
    memset(&target->pending_selection, 0, sizeof(target->pending_selection));
    memset(&target->pending_local_facts, 0, sizeof(target->pending_local_facts));
    memset(&target->pending_peer_facts, 0, sizeof(target->pending_peer_facts));
    memset(target->pending_body, 0, sizeof(target->pending_body));
}

bool companion_u5_cota_admission_target_init(
    companion_u5_cota_admission_target_t *target,
    const companion_u5_cota_admission_target_config_t *config) {
    const companion_u5_cota_trust_storage_t *trust_storage;
    const companion_u5_ota_rollback_storage_t *rollback_storage;
    const companion_u5_cota_admission_storage_t *admission_storage;
    companion_u5_cota_admission_load_result_t journal_result;
    if (target == NULL || config == NULL || target->initialized || config->workspace == NULL ||
        config->read_local_facts == NULL || config->deadline_ms == 0U ||
        config->deadline_ms > INT32_MAX || config->read_timeout_ms == 0U ||
        config->read_timeout_ms > INT32_MAX) {
        return false;
    }
    if (config->trust_storage == NULL && config->rollback_storage == NULL &&
        config->admission_storage == NULL) {
        trust_storage = companion_u5_cota_trust_target_storage();
        rollback_storage = companion_u5_ota_rollback_target_storage();
        admission_storage = default_admission_storage();
    } else if (config->trust_storage == NULL || config->rollback_storage == NULL ||
               config->admission_storage == NULL) {
        return false;
    } else {
        trust_storage = config->trust_storage;
        rollback_storage = config->rollback_storage;
        admission_storage = config->admission_storage;
    }
    memset(target, 0, sizeof(*target));
    target->initialized = true;
    target->journal_result = COMPANION_U5_COTA_ADMISSION_LOAD_IO_ERROR;
    target->workspace = config->workspace;
    target->source_policy_allowed = config->policy == NULL;
    target->trust_storage = trust_storage;
    target->rollback_storage = rollback_storage;
    target->admission_storage = admission_storage;
    target->read_local_facts = config->read_local_facts;
    target->local_context = config->local_context;
    target->read_peer_facts = config->read_peer_facts;
    target->read_peer_facts_bound = config->read_peer_facts_bound;
    target->peer_context = config->peer_context;
    target->read_pretrial_baseline = config->read_pretrial_baseline;
    target->pretrial_baseline_context = config->pretrial_baseline_context;
    target->deadline_ms = config->deadline_ms;
    target->read_timeout_ms = config->read_timeout_ms;

    if (!companion_u5_cota_trust_load(target->trust_storage, &target->trust)) {
        target->status = COMPANION_U5_COTA_TARGET_TRUST_UNAVAILABLE;
        return true;
    }
    if (!companion_u5_ota_rollback_counter_load(target->rollback_storage, &target->rollback)) {
        target->status = COMPANION_U5_COTA_TARGET_ROLLBACK_UNAVAILABLE;
        return true;
    }
    journal_result = companion_u5_cota_admission_load(target->admission_storage, &target->journal);
    target->journal_result = journal_result;
    if (journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_CORRUPT ||
        journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_IO_ERROR) {
        target->status = COMPANION_U5_COTA_TARGET_JOURNAL_UNAVAILABLE;
        return true;
    }
    if (config->policy == NULL || !policy_valid(config->policy) ||
        !policy_matches_trust(config->policy, &target->trust.snapshot) ||
        !companion_u5_cota_trust_snapshot_hash(&target->trust.snapshot, target->policy_sha256)) {
        target->status = COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE;
        return true;
    }
    target->policy = *config->policy;
    if (!target->read_local_facts(target->local_context, &target->local_facts) ||
        !facts_usable(&target->local_facts) ||
        strcmp(target->local_facts.hardware, target->policy.hardware[0]) != 0 ||
        target->local_facts.rollback_floor != target->rollback.counter) {
        target->status = COMPANION_U5_COTA_TARGET_LOCAL_FACTS_UNAVAILABLE;
        return true;
    }
    if (target->read_peer_facts == NULL && target->read_peer_facts_bound == NULL) {
        target->status = COMPANION_U5_COTA_TARGET_PEER_FACTS_UNAVAILABLE;
        return true;
    }
    target->bindable = true;
    target->status = COMPANION_U5_COTA_TARGET_READY;
    return true;
}

bool companion_u5_cota_admission_target_is_ready(
    const companion_u5_cota_admission_target_t *target) {
    return target != NULL && target->initialized && target->bindable &&
           target->status == COMPANION_U5_COTA_TARGET_READY;
}

static bool release_unpersisted_policy(void *context) {
    companion_u5_cota_admission_target_t *target = context;
    if (!target->source_policy_allowed || !target->bindable || target->journal.initialized ||
        target->journal_result != COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY) {
        return false;
    }
    target->bindable = false;
    target->status = COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE;
    memset(&target->policy, 0, sizeof(target->policy));
    memset(target->policy_sha256, 0, sizeof(target->policy_sha256));
    memset(&target->local_facts, 0, sizeof(target->local_facts));
    return true;
}

bool companion_u5_cota_admission_target_runtime_config(
    companion_u5_cota_admission_target_t *target, companion_cota_runtime_admit_config_t *config) {
    if (!companion_u5_cota_admission_target_is_ready(target) || config == NULL) {
        return false;
    }
    *config = (companion_cota_runtime_admit_config_t){
        .policy = &target->policy,
        .workspace = target->workspace,
        .policy_sha256 = {0U},
        .policy_epoch = target->trust.snapshot.epoch,
        .deadline_ms = target->deadline_ms,
        .read_timeout_ms = target->read_timeout_ms,
        .eligible = target_eligible,
        .build_body = target_build_body,
        .publish = target_publish,
        .abort = companion_u5_cota_admission_target_abort,
        .release_unpersisted = target->source_policy_allowed ? release_unpersisted_policy : NULL,
        .context = target,
    };
    memcpy(config->policy_sha256, target->policy_sha256, sizeof(config->policy_sha256));
    return true;
}

/* cppcheck-suppress constParameterPointer -- runtime callback ABI requires void *. */
bool companion_u5_cota_source_policy_ready(void *context) {
    const companion_u5_cota_source_policy_context_t *source = context;
    if (source == NULL || source->admission == NULL || source->snapshot == NULL ||
        !source->admission->initialized || source->admission->bindable ||
        !source->admission->source_policy_allowed ||
        source->admission->status != COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE ||
        !source->snapshot->initialized || source->snapshot->admission != source->admission ||
        source->snapshot->candidate_fault || source->snapshot->candidate_recorded ||
        source->snapshot->measurement.state != COMPANION_U5_COTA_MEASURE_READY ||
        (source->snapshot->candidate_owner != NULL &&
         source->snapshot->candidate_recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_EMPTY)) {
        return false;
    }
    if (source->admission->journal.initialized) {
        const companion_u5_cota_admission_state_t *journal = &source->admission->journal;
        return source->admission->journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_VALID &&
               journal->peripheral_baseline_valid && !journal->decision_present &&
               source->snapshot->candidate_owner != NULL &&
               source->snapshot->read_swap_type != NULL &&
               source->snapshot->read_swap_type(source->snapshot->swap_type_context) ==
                   U5_COTA_MCUBOOT_SWAP_NONE;
    }
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
    if (source->snapshot->candidate_owner == NULL) {
        return false;
    }
#endif
    return true;
}

static bool source_admission_matches(const companion_u5_cota_admission_target_t *target,
                                     companion_u5_cota_admission_load_result_t result,
                                     const companion_u5_cota_admission_state_t *journal,
                                     const companion_u5_cota_image_facts_t *local,
                                     const companion_u5_cota_snapshot_t *peer,
                                     const uint8_t trust_sha256[32]) {
    if (result != target->journal_result) {
        return false;
    }
    if (result == COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY) {
        return !journal->initialized && !target->journal.initialized;
    }
    const uint8_t *body = journal->body;
    /* Restore only the pre-install worker for the exact record loaded at boot.
     * The worker still revalidates the signed package before accepting ADMIT. */
    return result == COMPANION_U5_COTA_ADMISSION_LOAD_VALID && journal->initialized &&
           target->journal.initialized && journal->generation == target->journal.generation &&
           journal->peripheral_baseline_valid && !journal->decision_present &&
           journal->peripheral_baseline_mask == target->journal.peripheral_baseline_mask &&
           memcmp(body, target->journal.body, sizeof(journal->body)) == 0 &&
           read_le32(body + 76U) == peer->trust_epoch &&
           memcmp(body + 80U, trust_sha256, 32U) == 0 &&
           memcmp(body + 112U, local->image_hash, 32U) == 0 &&
           memcmp(body + 144U, peer->image_sha256, 32U) == 0 &&
           read_le32(body + 240U) == local->security_counter &&
           read_le32(body + 244U) == peer->security_counter &&
           read_le32(body + 248U) == local->rollback_floor &&
           read_le32(body + 252U) == peer->rollback_floor;
}

bool companion_u5_cota_source_policy_prepare(void *context,
                                             const companion_u5_cota_snapshot_t *peer,
                                             const u5_cota_snapshot_provenance_t *provenance,
                                             uint32_t now_ms,
                                             companion_cota_runtime_admit_config_t *config) {
    const companion_u5_cota_source_policy_context_t *source = context;
    const uint16_t source_flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                                  COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                  COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    companion_u5_cota_trust_state_t trust;
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_cota_admission_state_t journal;
    companion_u5_cota_image_facts_t local = {0};
    companion_u5_cota_mcuboot_header_view_t header;
    companion_u5_ota_image_state_t image_state;
    uint8_t trust_sha256[32];
    uint32_t image_bytes;
    if (config == NULL || !companion_u5_cota_source_policy_ready(context) || peer == NULL ||
        provenance == NULL || !nonzero(provenance->session, sizeof(provenance->session)) ||
        provenance->request_sequence == 0U || provenance->received_at_ms == 0U ||
        now_ms - provenance->received_at_ms > COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS ||
        !companion_u5_cota_snapshot_validate(peer) || peer->flags != source_flags ||
        peer->candidate_running || peer->trial_attempts != 0U || peer->active_transaction != 0U ||
        peer->security_counter == 0U || peer->security_counter != peer->rollback_floor ||
        strcmp(peer->hardware, "ESP32-S3-N16R8") != 0) {
        return false;
    }
    companion_u5_cota_admission_target_t *target = source->admission;
    if (!companion_u5_cota_trust_load(target->trust_storage, &trust) ||
        !source_trust_generation_matches(&target->trust, &trust, true) ||
        strcmp(trust.snapshot.environment, target->trust.snapshot.environment) != 0 ||
        !key_equal(&trust.snapshot.keys[0], &target->trust.snapshot.keys[0]) ||
        !key_equal(&trust.snapshot.keys[1], &target->trust.snapshot.keys[1]) ||
        !companion_u5_cota_trust_snapshot_hash(&trust.snapshot, trust_sha256) ||
        peer->trust_epoch != trust.snapshot.epoch ||
        memcmp(peer->trust_sha256, trust_sha256, sizeof(trust_sha256)) != 0 ||
        !companion_u5_ota_rollback_counter_load(target->rollback_storage, &rollback) ||
        rollback.generation != target->rollback.generation ||
        rollback.counter != target->rollback.counter ||
        source->snapshot->read_image_state == NULL ||
        !source->snapshot->read_image_state(source->snapshot->image_state_context, &image_state) ||
        image_state != COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED ||
        !companion_u5_cota_primary_measurement_result(&source->snapshot->measurement, &image_bytes,
                                                      local.image_hash, &local.security_counter,
                                                      &header) ||
        image_bytes == 0U || local.security_counter == 0U ||
        local.security_counter != rollback.counter || !make_version(local.version, &header) ||
        (target->read_peer_facts == NULL && target->read_peer_facts_bound == NULL)) {
        return false;
    }
    memcpy(local.hardware, "STM32U575", sizeof("STM32U575"));
    local.rollback_floor = rollback.counter;
    local.confirmed = true;
    local.valid = true;
    const companion_u5_cota_admission_load_result_t journal_result =
        companion_u5_cota_admission_load(target->admission_storage, &journal);
    if (!source_admission_matches(target, journal_result, &journal, &local, peer, trust_sha256)) {
        return false;
    }
    /* Keys come only from protected local storage; the peer supplies no root. */
    target->policy = (companion_u5_cota_policy_t){0};
    memcpy(target->policy.environment, trust.snapshot.environment,
           sizeof(target->policy.environment));
    const char *channel =
        strcmp(trust.snapshot.environment, "release") == 0 ? "stable" : "development";
    memcpy(target->policy.channel, channel, strlen(channel) + 1U);
    memcpy(target->policy.keys, trust.snapshot.keys, sizeof(target->policy.keys));
    memcpy(target->policy.hardware[0], local.hardware, sizeof(local.hardware));
    memcpy(target->policy.hardware[1], peer->hardware, sizeof(peer->hardware));
    memcpy(target->policy.current_version[0], local.version, sizeof(local.version));
    memcpy(target->policy.current_version[1], peer->version, sizeof(peer->version));
    target->policy.rollback_floor[0] = local.rollback_floor;
    target->policy.rollback_floor[1] = peer->rollback_floor;
    if (!policy_valid(&target->policy) || !facts_usable(&local) ||
        !policy_matches_trust(&target->policy, &trust.snapshot)) {
        memset(&target->policy, 0, sizeof(target->policy));
        return false;
    }
    /* Publish the refreshed cache only after the exact new peer/local source
     * pair and all protected journal/image/floor checks passed together. */
    target->trust = trust;
    target->local_facts = local;
    memcpy(target->policy_sha256, trust_sha256, sizeof(target->policy_sha256));
    target->bindable = true;
    target->status = COMPANION_U5_COTA_TARGET_READY;
    return companion_u5_cota_admission_target_runtime_config(target, config);
}

static bool target_image_state_read(void *context, companion_u5_ota_image_state_t *state) {
    companion_u5_ota_image_confirmation_t confirmation;
    (void)context;
    return companion_u5_ota_image_confirmation_target_init(&confirmation) &&
           companion_u5_ota_image_confirmation_state(&confirmation, state);
}

static bool install_binding(const companion_u5_cota_snapshot_target_t *target,
                            const companion_u5_cota_trust_state_t *trust,
                            const companion_u5_cota_admission_state_t *admission,
                            uint32_t image_bytes, const uint8_t image_sha256[32],
                            uint32_t security_counter) {
    const companion_u5_cota_install_journal_t *journal = &target->candidate_recovery.selected;
    const uint8_t *body = admission->body;
    uint8_t trust_sha256[32];
    struct tc_sha256_state_struct sha;

    if (target->candidate_recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_VALID ||
        !journal->initialized || !journal->finished || !journal->trial_pending ||
        journal->transaction == 0U || journal->trial_attempts > 3U ||
        journal->committed_bytes != journal->identity.image_bytes || !admission->initialized ||
        !companion_u5_cota_admission_body_validate(body) ||
        !companion_u5_cota_trust_snapshot_hash(&trust->snapshot, trust_sha256) ||
        read_le32(body + 4U) != journal->transaction ||
        read_le32(body + 76U) != trust->snapshot.epoch ||
        memcmp(body + 80U, trust_sha256, sizeof(trust_sha256)) != 0 ||
        security_counter != read_le32(body + 256U) || image_bytes == 0U ||
        image_bytes != journal->identity.image_bytes ||
        security_counter != journal->identity.security_counter ||
        memcmp(body + 44U, journal->identity.manifest_sha256, 32U) != 0 ||
        memcmp(body + 176U, image_sha256, 32U) != 0 ||
        memcmp(journal->identity.image_sha256, image_sha256, 32U) != 0 ||
        tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, k_admission_domain, sizeof(k_admission_domain)) !=
            TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, body, U5_COTA_ADMIT_BODY_BYTES) != TC_CRYPTO_SUCCESS) {
        return false;
    }
    return tc_sha256_final(trust_sha256, &sha) == TC_CRYPTO_SUCCESS &&
           memcmp(journal->identity.admission_sha256, trust_sha256, sizeof(trust_sha256)) == 0;
}

static bool candidate_binding(const companion_u5_cota_snapshot_target_t *target,
                              const companion_u5_cota_trust_state_t *trust,
                              const companion_u5_ota_rollback_counter_t *rollback,
                              const companion_u5_cota_admission_state_t *admission,
                              uint32_t image_bytes, const uint8_t image_sha256[32],
                              uint32_t security_counter,
                              companion_u5_cota_image_identity_t *identity) {
    if (rollback->counter < read_le32(admission->body + 248U) ||
        security_counter <= rollback->counter ||
        !install_binding(target, trust, admission, image_bytes, image_sha256, security_counter)) {
        return false;
    }
    *identity = target->candidate_recovery.selected.identity;
    return true;
}

bool companion_u5_cota_snapshot_target_init(companion_u5_cota_snapshot_target_t *target,
                                            companion_u5_cota_admission_target_t *admission,
                                            companion_u5_cota_primary_read_fn read_primary,
                                            void *primary_context,
                                            companion_u5_cota_image_state_fn read_image_state,
                                            void *image_state_context) {
    if (target == NULL || admission == NULL || !admission->initialized ||
        admission->trust_storage == NULL || admission->rollback_storage == NULL ||
        admission->admission_storage == NULL) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    atomic_init(&target->last_failure_diagnostic, COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE);
    target->admission = admission;
    target->read_image_state =
        read_image_state != NULL ? read_image_state : target_image_state_read;
    target->image_state_context = image_state_context;
    target->initialized = true;
    (void)companion_u5_cota_primary_measurement_begin(
        &target->measurement, read_primary != NULL ? read_primary : target_primary_read,
        primary_context);
    return true;
}

bool companion_u5_cota_snapshot_target_bind_candidate(companion_u5_cota_snapshot_target_t *target,
                                                      companion_u5_cota_install_owner_t *owner) {
    if (target == NULL || !target->initialized || target->candidate_owner != NULL ||
        owner == NULL || !owner->initialized ||
        !companion_u5_cota_install_recovery_start(&owner->config.journal_storage,
                                                  &target->candidate_recovery)) {
        return false;
    }
    target->candidate_owner = owner;
    return true;
}

bool companion_u5_cota_snapshot_target_bind_swap_type(companion_u5_cota_snapshot_target_t *target,
                                                      companion_u5_cota_swap_type_fn read_swap_type,
                                                      void *context) {
    if (target == NULL || !target->initialized || target->read_swap_type != NULL ||
        read_swap_type == NULL) {
        return false;
    }
    target->read_swap_type = read_swap_type;
    target->swap_type_context = context;
    return true;
}

static void snapshot_record_diagnostic(companion_u5_cota_snapshot_target_t *target,
                                       uint8_t diagnostic) {
    target->diagnostic = diagnostic;
    if (diagnostic != COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE) {
        atomic_store_explicit(&target->last_failure_diagnostic, diagnostic, memory_order_release);
    }
}

void companion_u5_cota_snapshot_target_step(companion_u5_cota_snapshot_target_t *target) {
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_cota_image_identity_t identity;
    companion_u5_ota_image_state_t image_state;
    uint8_t image_sha256[32];
    uint32_t image_bytes;
    uint32_t security_counter;
    companion_u5_cota_mcuboot_header_view_t header;

    if (target == NULL || !target->initialized) {
        return;
    }
    if (target->measurement.state != COMPANION_U5_COTA_MEASURE_READY &&
        target->measurement.state != COMPANION_U5_COTA_MEASURE_FAILED) {
        (void)companion_u5_cota_primary_measurement_step(&target->measurement);
        return;
    }
    if (target->measurement.state != COMPANION_U5_COTA_MEASURE_READY ||
        target->candidate_owner == NULL || target->candidate_recorded || target->candidate_fault) {
        return;
    }
    if (target->candidate_recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING) {
        (void)companion_u5_cota_install_recovery_step(&target->candidate_recovery);
        return;
    }
    if (target->candidate_recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_VALID ||
        !target->read_image_state(target->image_state_context, &image_state) ||
        image_state != COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE) {
        return;
    }
    if (target->candidate_recovery.selected.trial_attempts >= 3U) {
        target->candidate_fault = true;
        return;
    }
    if (!target->candidate_owner->config.stable_power(target->candidate_owner->config.context) ||
        !target->candidate_owner->config.safety_ok(target->candidate_owner->config.context)) {
        return;
    }
    if (!companion_u5_cota_primary_measurement_result(&target->measurement, &image_bytes,
                                                      image_sha256, &security_counter, &header) ||
        !companion_u5_cota_trust_load(target->admission->trust_storage, &target->scratch_trust) ||
        !companion_u5_ota_rollback_counter_load(target->admission->rollback_storage, &rollback) ||
        companion_u5_cota_admission_load(target->admission->admission_storage,
                                         &target->scratch_admission) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !candidate_binding(target, &target->scratch_trust, &rollback, &target->scratch_admission,
                           image_bytes, image_sha256, security_counter, &identity) ||
        !companion_u5_cota_install_owner_record_measured_candidate_boot(
            target->candidate_owner, &target->candidate_recovery,
            target->candidate_recovery.selected.transaction, &identity)) {
        target->candidate_fault = true;
        return;
    }
    target->candidate_recorded = true;
}

#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
static bool matches_recovery_pin(const uint8_t *bytes, size_t count, const char *hex) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0U; i < count; ++i) {
        const uint8_t byte = bytes[i];
        if (digits[byte >> 4U] != hex[2U * i] || digits[byte & 15U] != hex[2U * i + 1U])
            return false;
    }
    return true;
}

static bool recovery_predecessor_matches(companion_u5_cota_snapshot_target_t *target,
                                         const char predecessor_sha256[65]) {
    const companion_u5_cota_install_journal_t *retained = &target->candidate_recovery.selected;
    const companion_u5_cota_primary_measurement_t *old = &target->usb_recovery_predecessor;
    return retained->trial_armed && retained->trial_attempts != 0U &&
           old->security_counter == target->usb_recovery_floor &&
           matches_recovery_pin(old->digest, sizeof(old->digest), predecessor_sha256) &&
           companion_u5_cota_admission_load(target->admission->admission_storage,
                                           &target->scratch_admission) ==
               COMPANION_U5_COTA_ADMISSION_LOAD_VALID &&
           target->scratch_admission.decision_present &&
           target->scratch_admission.peripheral_baseline_valid &&
           companion_u5_cota_trust_load(target->admission->trust_storage, &target->scratch_trust) &&
           install_binding(target, &target->scratch_trust, &target->scratch_admission,
                           old->signed_image_bytes, old->digest, old->security_counter);
}

void companion_u5_cota_usb_recovery_step(companion_u5_cota_snapshot_target_t *target,
                                        const char predecessor_sha256[65], uint32_t now_ms,
                                        bool safe_and_quiet) {
    companion_u5_ota_image_state_t image_state;
    companion_u5_ota_rollback_counter_t rollback;

    if (target == NULL || !target->initialized ||
        target->usb_recovery_status >= COMPANION_U5_USB_RECOVERY_RESET_REQUIRED)
        return;
    const bool continuously_ready =
        target->usb_recovery_status == COMPANION_U5_USB_RECOVERY_READY &&
        now_ms - target->usb_recovery_last_sample_at_ms <= 100U;
    target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_CHECKING;
    if (target->measurement.state == COMPANION_U5_COTA_MEASURE_FAILED) {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
        return;
    }
    if (target->measurement.state != COMPANION_U5_COTA_MEASURE_READY)
        return;

    const uint32_t counter = target->measurement.security_counter;
    if (target->read_swap_type == NULL ||
        !target->read_image_state(target->image_state_context, &image_state) ||
        !companion_u5_ota_rollback_counter_load(target->admission->rollback_storage, &rollback)) {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
        return;
    }
    target->usb_recovery_floor = rollback.counter;
    const int swap = target->read_swap_type(target->swap_type_context);
    if (image_state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED && swap == U5_COTA_MCUBOOT_SWAP_NONE &&
        rollback.counter == counter) {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_PERSISTENT;
        return;
    }
    if (image_state != COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE ||
        swap != U5_COTA_MCUBOOT_SWAP_REVERT || counter <= rollback.counter) {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
        return;
    }
    if (!safe_and_quiet ||
        target->candidate_recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING)
        return;
    if (target->candidate_recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_VALID ||
        target->candidate_owner == NULL || target->candidate_recorded) {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
        return;
    }
    companion_u5_cota_primary_measurement_t *old = &target->usb_recovery_predecessor;
    if (old->state == COMPANION_U5_COTA_MEASURE_IDLE) {
        const companion_u5_cota_install_storage_t *storage =
            &target->candidate_owner->config.journal_storage;
        if (!companion_u5_cota_primary_measurement_begin(old, storage->read_image, storage->context))
            target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
        return;
    }
    if (old->state != COMPANION_U5_COTA_MEASURE_READY) {
        if (!companion_u5_cota_primary_measurement_step(old) ||
            (old->state == COMPANION_U5_COTA_MEASURE_READY &&
             !recovery_predecessor_matches(target, predecessor_sha256)))
            target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
        return;
    }

    target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_READY;
    target->usb_recovery_last_sample_at_ms = now_ms;
    if (!continuously_ready)
        target->usb_recovery_healthy_since_ms = now_ms;
    if (now_ms - target->usb_recovery_healthy_since_ms < 2000U)
        return;

    companion_u5_ota_image_confirmation_t confirmation;
    if (recovery_predecessor_matches(target, predecessor_sha256) &&
        companion_u5_ota_image_confirmation_target_init(&confirmation) &&
        companion_u5_ota_image_confirm(&confirmation) &&
        target->read_swap_type(target->swap_type_context) == U5_COTA_MCUBOOT_SWAP_NONE) {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_RESET_REQUIRED;
    } else {
        target->usb_recovery_status = COMPANION_U5_USB_RECOVERY_REFUSED;
    }
}
#endif

bool companion_u5_cota_snapshot_target_read(void *context, uint32_t transaction, uint32_t now_ms,
                                            companion_u5_cota_snapshot_t *snapshot) {
    companion_u5_cota_snapshot_target_t *target = context;
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_cota_admission_load_result_t admission_result;
    companion_u5_cota_mcuboot_header_view_t header;
    companion_u5_ota_image_state_t image_state;
    char version[COMPANION_U5_COTA_TARGET_VERSION_BYTES];
    uint32_t image_bytes;
    uint32_t security_counter;
    const uint8_t *body;
    const bool candidate = target != NULL && target->candidate_recorded;
    companion_u5_cota_image_identity_t identity;
    uint8_t attempt_record[COMPANION_U5_COTA_INSTALL_RECORD_BYTES];

    if (target == NULL) {
        return false;
    }
    target->diagnostic = COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE;
    if (!target->initialized || snapshot == NULL || now_ms == 0U) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_REQUEST_CONTEXT_INVALID);
        return false;
    }
    companion_u5_cota_trust_state_t *trust = &target->scratch_trust;
    companion_u5_cota_admission_state_t *admission = &target->scratch_admission;
    static companion_u5_cota_snapshot_t s_result;
    companion_u5_cota_snapshot_t *result = &s_result;
    memset(result, 0, sizeof(*result));
    if (target->measurement.state != COMPANION_U5_COTA_MEASURE_READY) {
        snapshot_record_diagnostic(target,
                                   target->measurement.state == COMPANION_U5_COTA_MEASURE_FAILED
                                       ? COMPANION_U5_COTA_SNAPSHOT_DIAG_MEASUREMENT_FAILED
                                       : COMPANION_U5_COTA_SNAPSHOT_DIAG_MEASUREMENT_PENDING);
        goto fail;
    }
    if (!companion_u5_cota_primary_measurement_result(
            &target->measurement, &image_bytes, result->image_sha256, &security_counter, &header) ||
        image_bytes == 0U) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_MEASUREMENT_FAILED);
        goto fail;
    }
    if (!target->read_image_state(target->image_state_context, &image_state)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_IMAGE_STATE_READ);
        goto fail;
    }
    if (image_state != COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED &&
        image_state != COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_IMAGE_STATE_UNCONFIRMED);
        goto fail;
    }
    if (!companion_u5_cota_trust_load(target->admission->trust_storage, trust)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_READ);
        goto fail;
    }
    if (!companion_u5_ota_rollback_counter_load(target->admission->rollback_storage, &rollback)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_ROLLBACK_READ);
        goto fail;
    }
    if (!companion_u5_cota_trust_snapshot_hash(&trust->snapshot, result->trust_sha256)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_HASH);
        goto fail;
    }
    if (!make_version(version, &header) || strlen(version) >= sizeof(result->version)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_VERSION);
        goto fail;
    }
    admission_result =
        companion_u5_cota_admission_load(target->admission->admission_storage, admission);
    if (transaction == 0U) {
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
        /* An install-enabled image must prove that its install journal was
         * bound and reconciled; a failed binding is not an empty journal. */
        if (target->candidate_owner == NULL) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_OWNER);
            goto fail;
        }
#endif
        const bool bootstrap =
            !target->admission->bindable && target->admission->source_policy_allowed &&
            target->admission->status == COMPANION_U5_COTA_TARGET_POLICY_UNAVAILABLE;
        if (!target->admission->bindable && !bootstrap) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_BINDING);
            goto fail;
        }
        if (admission_result != COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL);
            goto fail;
        }
        if (image_state != COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED || target->candidate_recorded ||
            target->candidate_fault) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_STATE);
            goto fail;
        }
        if (target->candidate_owner != NULL &&
            target->candidate_recovery.result != COMPANION_U5_COTA_INSTALL_LOAD_EMPTY) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL);
            goto fail;
        }
        if (security_counter == 0U || security_counter < rollback.counter ||
            (bootstrap && security_counter != rollback.counter)) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_COUNTER_RELATION);
            goto fail;
        }
        if (!source_trust_generation_matches(&target->admission->trust, trust, bootstrap)) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_GENERATION);
            goto fail;
        }
        if (strcmp(trust->snapshot.environment, target->admission->trust.snapshot.environment) !=
                0 ||
            !key_equal(&trust->snapshot.keys[0], &target->admission->trust.snapshot.keys[0]) ||
            !key_equal(&trust->snapshot.keys[1], &target->admission->trust.snapshot.keys[1])) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_BINDING);
            goto fail;
        }
        if (rollback.generation != target->admission->rollback.generation ||
            rollback.counter != target->admission->rollback.counter) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_ROLLBACK_BINDING);
            goto fail;
        }
        if (!bootstrap && (memcmp(result->trust_sha256, target->admission->policy_sha256,
                                  sizeof(result->trust_sha256)) != 0 ||
                           memcmp(result->image_sha256, target->admission->local_facts.image_hash,
                                  sizeof(result->image_sha256)) != 0 ||
                           security_counter != target->admission->local_facts.security_counter ||
                           rollback.counter != target->admission->local_facts.rollback_floor ||
                           strcmp(version, target->admission->local_facts.version) != 0)) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_LOCAL_IDENTITY);
            goto fail;
        }
        result->flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                        COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                        COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
        result->security_counter = security_counter;
        result->rollback_floor = rollback.counter;
        result->trust_epoch = trust->snapshot.epoch;
        result->observed_timestamp_ms = now_ms;
        memcpy(result->hardware, "STM32U575", sizeof("STM32U575"));
        memcpy(result->version, version, strlen(version) + 1U);
        if (!companion_u5_cota_snapshot_validate(result)) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_SNAPSHOT_VALIDATION);
            goto fail;
        }
        *snapshot = *result;
        return true;
    }
    if (admission_result != COMPANION_U5_COTA_ADMISSION_LOAD_VALID || !admission->initialized ||
        !companion_u5_cota_admission_body_validate(admission->body)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL);
        goto fail;
    }
    body = admission->body;
    if (read_le32(body + 4U) != transaction) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_BINDING);
        goto fail;
    }
    if (read_le32(body + 76U) != trust->snapshot.epoch) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_GENERATION);
        goto fail;
    }
    if (memcmp(body + 80U, result->trust_sha256, sizeof(result->trust_sha256)) != 0) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_BINDING);
        goto fail;
    }
    if (security_counter < rollback.counter || rollback.counter < read_le32(body + 248U)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_COUNTER_RELATION);
        goto fail;
    }
    /* The no-install resume uses this source proof before granting package
     * access. Keep that grant behind the U5 worker's own source-pair rebind. */
    if (image_state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED &&
        target->admission->source_policy_allowed && !target->admission->bindable &&
        !admission->decision_present && target->candidate_owner != NULL &&
        target->candidate_recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_EMPTY &&
        (target->candidate_owner->resume_peer_transaction != transaction ||
         now_ms - target->candidate_owner->resume_peer_received_ms >
             COMPANION_U5_COTA_PEER_FACTS_MAX_AGE_MS)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_BINDING);
        goto fail;
    }
    if (image_state == COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE) {
        const companion_u5_cota_install_journal_t *journal = &target->candidate_recovery.selected;
        if (!candidate || target->candidate_fault || target->candidate_owner == NULL) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL);
            goto fail;
        }
        if (!candidate_binding(target, trust, &rollback, admission, image_bytes,
                               result->image_sha256, security_counter, &identity)) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_LOCAL_IDENTITY);
            goto fail;
        }
        if (journal->transaction != transaction || journal->trial_attempts == 0U ||
            !target->candidate_owner->candidate_boot_recorded ||
            target->candidate_owner->recorded_transaction != transaction ||
            target->candidate_owner->recorded_trial_attempts != journal->trial_attempts ||
            memcmp(target->candidate_owner->recorded_image_sha256, result->image_sha256,
                   sizeof(result->image_sha256)) != 0) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL);
            goto fail;
        }
        if (journal->next_record_offset < sizeof(attempt_record) ||
            !target->candidate_owner->config.journal_storage.read(
                target->candidate_owner->config.journal_storage.context,
                journal->next_record_offset - sizeof(attempt_record), attempt_record,
                sizeof(attempt_record))) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL);
            goto fail;
        }
        if (read_le32(attempt_record) != COMPANION_U5_COTA_INSTALL_RECORD_CANDIDATE_BOOT ||
            read_le32(attempt_record + 4U) != journal->trial_attempts ||
            read_le32(attempt_record + 8U) != journal->prefix_crc32 ||
            read_le32(attempt_record + 12U) !=
                companion_u5_cota_install_crc32(attempt_record, 12U)) {
            snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL);
            goto fail;
        }
        result->candidate_running = true;
        result->trial_attempts = journal->trial_attempts;
        result->flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    } else if (!((security_counter == read_le32(body + 240U) &&
                  memcmp(result->image_sha256, body + 112U, sizeof(result->image_sha256)) == 0) ||
                 (security_counter == read_le32(body + 256U) &&
                  memcmp(result->image_sha256, body + 176U, sizeof(result->image_sha256)) == 0))) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_LOCAL_IDENTITY);
        goto fail;
    } else {
        result->flags = COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED;
    }
    result->flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                     COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE;
    if (admission->decision_present) {
        /* A durable decision belongs to the candidate pair. A later source
         * image with a surviving record needs recovery, not a success claim. */
        if (security_counter != read_le32(body + 256U) ||
            memcmp(result->image_sha256, body + 176U, sizeof(result->image_sha256)) != 0 ||
            !joint_decision_id(body, result->durable_decision_sha256)) {
            snapshot_record_diagnostic(target,
                                       COMPANION_U5_COTA_SNAPSHOT_DIAG_JOINT_DECISION_BINDING);
            goto fail;
        }
        result->flags |= COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    }
    result->security_counter = security_counter;
    result->rollback_floor = rollback.counter;
    result->trust_epoch = trust->snapshot.epoch;
    result->active_transaction = transaction;
    result->observed_timestamp_ms = now_ms;
    memcpy(result->active_package_sha256, body + 12U, sizeof(result->active_package_sha256));
    memcpy(result->hardware, "STM32U575", sizeof("STM32U575"));
    memcpy(result->version, version, strlen(version) + 1U);
    if (!companion_u5_cota_snapshot_validate(result)) {
        snapshot_record_diagnostic(target, COMPANION_U5_COTA_SNAPSHOT_DIAG_SNAPSHOT_VALIDATION);
        goto fail;
    }
    *snapshot = *result;
    return true;

fail:
    memset(result, 0, sizeof(*result));
    return false;
}

uint8_t companion_u5_cota_snapshot_target_peer_error_class(void *context) {
    const companion_u5_cota_snapshot_target_t *target = context;
    if (target == NULL) {
        return 4U;
    }
    switch (target->diagnostic) {
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_IMAGE_STATE_UNCONFIRMED:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_ADMISSION_JOURNAL:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_SOURCE_STATE:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_INSTALL_JOURNAL:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_COUNTER_RELATION:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_GENERATION:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_TRUST_BINDING:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_ROLLBACK_BINDING:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_LOCAL_IDENTITY:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_SNAPSHOT_VALIDATION:
    case COMPANION_U5_COTA_SNAPSHOT_DIAG_JOINT_DECISION_BINDING:
        return 2U;
    default:
        return 4U;
    }
}

bool companion_u5_cota_snapshot_target_read_durable_state(void *context, uint8_t *response,
                                                          size_t capacity, size_t *length) {
    companion_u5_cota_snapshot_target_t *target = context;
    companion_u5_ota_image_state_t image_state = COMPANION_U5_OTA_IMAGE_STATE_INVALID;
    if (target == NULL || response == NULL || capacity < COMPANION_COTA_DURABLE_STATE_BYTES ||
        length == NULL || !target->initialized || target->admission == NULL ||
        target->read_image_state == NULL || target->read_swap_type == NULL ||
        !target->read_image_state(target->image_state_context, &image_state)) {
        return false;
    }
    memset(response, 0, COMPANION_COTA_DURABLE_STATE_BYTES);
    memcpy(response, "U5DS", 4U);
    response[4] = 1U;
    put_le32(response + 8U, (uint32_t)target->read_swap_type(target->swap_type_context));
    response[12] = (uint8_t)image_state;
    response[13] = (uint8_t)target->admission->journal_result;
    if (target->admission->journal_result == COMPANION_U5_COTA_ADMISSION_LOAD_VALID) {
        response[14] = 1U;
        put_le32(response + 16U, read_le32(target->admission->journal.body + 4U));
    }
    response[20] =
        target->candidate_owner == NULL ? UINT8_MAX : (uint8_t)target->candidate_recovery.result;
    if (target->candidate_owner != NULL &&
        target->candidate_recovery.result == COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
        response[21] = 1U;
        put_le32(response + 22U, target->candidate_recovery.selected.transaction);
    }
    /* U5DS v1 peers reject diagnostic values above 19. New details stay local. */
    response[5] = target->diagnostic <= COMPANION_U5_COTA_SNAPSHOT_DIAG_SNAPSHOT_VALIDATION
                      ? target->diagnostic
                      : COMPANION_U5_COTA_SNAPSHOT_DIAG_NONE;
    *length = COMPANION_COTA_DURABLE_STATE_BYTES;
    return true;
}
