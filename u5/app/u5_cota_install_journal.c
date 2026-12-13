#include "u5_cota_install_journal.h"
#include "u5_ota_partitions.h"
#include <string.h>
#define INSTALL_HEADER_MAGIC UINT32_C(0x314a4943)
#define INSTALL_COMMIT_MAGIC UINT32_C(0x33434a43)
#define INSTALL_HEADER_VERSION UINT16_C(3)
#define INSTALL_PAGE_COUNT                                                                         \
    (COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES / COMPANION_U5_OTA_FLASH_PAGE_BYTES)
_Static_assert(INSTALL_PAGE_COUNT == 6U, "Journal rotation requires the six Reserved pages");
_Static_assert(COMPANION_U5_COTA_INSTALL_RECORD_OFFSET % 16U == 0U, "Unaligned journal records");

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

static uint32_t extend_crc32(uint32_t prefix, const uint8_t *bytes, size_t length) {
    uint32_t crc = ~prefix;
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

static bool identity_valid(const companion_u5_cota_image_identity_t *identity) {
    return identity != NULL && identity->image_bytes != 0U &&
           identity->image_bytes <= COMPANION_U5_OTA_SECONDARY_BYTES &&
           identity->security_counter != 0U &&
           nonzero(identity->manifest_sha256, sizeof(identity->manifest_sha256)) &&
           nonzero(identity->admission_sha256, sizeof(identity->admission_sha256)) &&
           nonzero(identity->image_sha256, sizeof(identity->image_sha256));
}

static bool erased(const uint8_t *bytes, size_t length) {
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        if (bytes[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

uint32_t companion_u5_cota_install_crc32(const uint8_t *bytes, size_t length) {
    return extend_crc32(0U, bytes, length);
}

bool companion_u5_cota_install_journal_layout_fits(uint32_t image_bytes) {
    return image_bytes != 0U && image_bytes <= COMPANION_U5_OTA_SECONDARY_BYTES;
}

bool companion_u5_cota_install_header_encode(
    uint32_t transaction, const companion_u5_cota_image_identity_t *identity,
    uint8_t header[COMPANION_U5_COTA_INSTALL_HEADER_BYTES]) {
    if (transaction == 0U || !identity_valid(identity) ||
        !companion_u5_cota_install_journal_layout_fits(identity->image_bytes) || header == NULL) {
        return false;
    }
    memset(header, 0, COMPANION_U5_COTA_INSTALL_HEADER_BYTES);
    write_le32(header, INSTALL_HEADER_MAGIC);
    write_le16(header + 4U, INSTALL_HEADER_VERSION);
    write_le16(header + 6U, COMPANION_U5_COTA_INSTALL_HEADER_BYTES);
    write_le32(header + 8U, transaction);
    write_le32(header + 12U, identity->image_bytes);
    write_le32(header + 16U, identity->security_counter);
    memcpy(header + 24U, identity->manifest_sha256, 32U);
    memcpy(header + 56U, identity->admission_sha256, 32U);
    memcpy(header + 88U, identity->image_sha256, 32U);
    write_le32(header + 124U, companion_u5_cota_install_crc32(header, 124U));
    return true;
}

bool companion_u5_cota_install_header_decode(
    const uint8_t header[COMPANION_U5_COTA_INSTALL_HEADER_BYTES], uint32_t *transaction,
    companion_u5_cota_image_identity_t *identity) {
    if (header == NULL || transaction == NULL || identity == NULL ||
        read_le32(header) != INSTALL_HEADER_MAGIC ||
        read_le16(header + 4U) != INSTALL_HEADER_VERSION ||
        read_le16(header + 6U) != COMPANION_U5_COTA_INSTALL_HEADER_BYTES ||
        read_le32(header + 8U) == 0U || read_le32(header + 20U) != 0U ||
        read_le32(header + 120U) != 0U ||
        read_le32(header + 124U) != companion_u5_cota_install_crc32(header, 124U)) {
        return false;
    }
    memset(identity, 0, sizeof(*identity));
    identity->image_bytes = read_le32(header + 12U);
    identity->security_counter = read_le32(header + 16U);
    memcpy(identity->manifest_sha256, header + 24U, 32U);
    memcpy(identity->admission_sha256, header + 56U, 32U);
    memcpy(identity->image_sha256, header + 88U, 32U);
    if (!identity_valid(identity) ||
        !companion_u5_cota_install_journal_layout_fits(identity->image_bytes)) {
        memset(identity, 0, sizeof(*identity));
        return false;
    }
    *transaction = read_le32(header + 8U);
    return true;
}

static bool storage_valid(const companion_u5_cota_install_storage_t *s) {
    return s != NULL && s->read != NULL && s->erase_page != NULL && s->program != NULL &&
           s->read_image != NULL;
}

static uint32_t state_bits(const companion_u5_cota_install_journal_t *j) {
    return (j->erase_ready ? 1U : 0U) | (j->finished ? 2U : 0U) | (j->trial_pending ? 4U : 0U) |
           (j->trial_armed ? 8U : 0U) | ((uint32_t)j->trial_attempts << 4U);
}

static bool snapshot_valid(companion_u5_cota_install_journal_t *j, uint32_t flags) {
    const uint32_t stage = flags & 15U;
    const uint32_t attempts = flags >> 4U;
    if ((stage != 0U && stage != 1U && stage != 3U && stage != 7U && stage != 15U) ||
        attempts > 3U || (attempts != 0U && stage != 7U && stage != 15U) || j->generation == 0U ||
        j->committed_bytes > j->identity.image_bytes ||
        (j->committed_bytes != j->identity.image_bytes && j->committed_bytes % 16U != 0U) ||
        (stage == 0U && j->committed_bytes != 0U) ||
        (j->committed_bytes == 0U && j->prefix_crc32 != 0U) ||
        (stage >= 3U && j->committed_bytes != j->identity.image_bytes)) {
        return false;
    }
    j->erase_ready = (flags & 1U) != 0U;
    j->finished = (flags & 2U) != 0U;
    j->trial_pending = (flags & 4U) != 0U;
    j->trial_armed = (flags & 8U) != 0U;
    j->trial_attempts = (uint8_t)attempts;
    return true;
}

static companion_u5_cota_install_load_result_t
empty_range(const companion_u5_cota_install_storage_t *s, uint32_t offset, uint32_t end) {
    uint8_t bytes[256];
    while (offset < end) {
        const uint32_t count = end - offset < sizeof(bytes) ? end - offset : sizeof(bytes);
        if (!s->read(s->context, offset, bytes, count)) {
            return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
        }
        if (!erased(bytes, count)) {
            return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
        }
        offset += count;
    }
    return COMPANION_U5_COTA_INSTALL_LOAD_EMPTY;
}

/* Every record carries CRC of the entire committed image prefix, not just the
 * last chunk. Rotation can retire older records without losing readback proof. */
static companion_u5_cota_install_load_result_t apply_record(companion_u5_cota_install_journal_t *j,
                                                            const uint8_t record[16]) {
    const uint32_t type = read_le32(record);
    const uint32_t value = read_le32(record + 4U);
    const uint32_t crc = read_le32(record + 8U);
    if (read_le32(record + 12U) != companion_u5_cota_install_crc32(record, 12U)) {
        return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
    }
    if (type == COMPANION_U5_COTA_INSTALL_RECORD_PROGRESS) {
        if (!j->erase_ready || j->finished || value <= j->committed_bytes ||
            value > j->identity.image_bytes ||
            value - j->committed_bytes > COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES ||
            (value != j->identity.image_bytes && value % 16U != 0U)) {
            return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
        }
        j->committed_bytes = value;
        j->prefix_crc32 = crc;
        return COMPANION_U5_COTA_INSTALL_LOAD_VALID;
    }
    if (type == COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY) {
        if (state_bits(j) != 0U || j->committed_bytes != 0U || value != 0U || crc != 0U) {
            return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
        }
        j->erase_ready = true;
        return COMPANION_U5_COTA_INSTALL_LOAD_VALID;
    }
    if (type == COMPANION_U5_COTA_INSTALL_RECORD_CANDIDATE_BOOT) {
        if (((state_bits(j) & 15U) != 7U && (state_bits(j) & 15U) != 15U) ||
            j->trial_attempts >= 3U || value != (uint32_t)j->trial_attempts + 1U ||
            j->committed_bytes != j->identity.image_bytes || crc != j->prefix_crc32) {
            return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
        }
        j->trial_attempts = (uint8_t)value;
        return COMPANION_U5_COTA_INSTALL_LOAD_VALID;
    }
    if (value != j->identity.image_bytes || j->committed_bytes != value || crc != j->prefix_crc32) {
        return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
    }
    if (type == COMPANION_U5_COTA_INSTALL_RECORD_FINISHED && state_bits(j) == 1U) {
        j->finished = true;
    } else if (type == COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING && state_bits(j) == 3U) {
        j->trial_pending = true;
    } else if (type == COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED &&
               (state_bits(j) & 15U) == 7U) {
        j->trial_armed = true;
    } else {
        return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
    }
    return COMPANION_U5_COTA_INSTALL_LOAD_VALID;
}

enum {
    RECOVERY_HEADERS = 1,
    RECOVERY_EMPTY,
    RECOVERY_PREFIX,
    RECOVERY_RECORDS,
    RECOVERY_TAIL,
    RECOVERY_DONE
};

bool companion_u5_cota_install_recovery_start(const companion_u5_cota_install_storage_t *s,
                                              companion_u5_cota_install_recovery_t *r) {
    if (r == NULL) {
        return false;
    }
    memset(r, 0, sizeof(*r));
    r->result = COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    r->phase = RECOVERY_DONE;
    if (!storage_valid(s)) {
        return false;
    }
    r->storage = s;
    r->result = COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    r->phase = RECOVERY_HEADERS;
    return true;
}

static companion_u5_cota_install_load_result_t
recover_header(companion_u5_cota_install_recovery_t *r) {
    const companion_u5_cota_install_storage_t *s = r->storage;
    const uint32_t page = r->offset;
    uint8_t header[COMPANION_U5_COTA_INSTALL_HEADER_BYTES];
    uint8_t snapshot[16];
    uint8_t commit[16];
    if (page == COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES) {
        r->offset = 0U;
        r->phase = r->selected.initialized ? RECOVERY_RECORDS : RECOVERY_EMPTY;
        return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    }
    r->offset += COMPANION_U5_OTA_FLASH_PAGE_BYTES;
    companion_u5_cota_install_journal_t candidate = {0};
    if (!s->read(s->context, page, header, sizeof(header)) ||
        !s->read(s->context, page + COMPANION_U5_COTA_INSTALL_SNAPSHOT_OFFSET, snapshot,
                 sizeof(snapshot)) ||
        !s->read(s->context, page + COMPANION_U5_COTA_INSTALL_COMMIT_OFFSET, commit,
                 sizeof(commit))) {
        return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    }
    if (read_le32(header) == INSTALL_HEADER_MAGIC &&
        (read_le16(header + 4U) == 1U || read_le16(header + 4U) == 2U)) {
        return COMPANION_U5_COTA_INSTALL_LOAD_UNSUPPORTED;
    }
    if (!companion_u5_cota_install_header_decode(header, &candidate.transaction,
                                                 &candidate.identity) ||
        read_le32(commit) != INSTALL_COMMIT_MAGIC ||
        read_le32(commit + 4U) != read_le32(header + 124U) ||
        read_le32(commit + 8U) != companion_u5_cota_install_crc32(snapshot, sizeof(snapshot)) ||
        read_le32(commit + 12U) != companion_u5_cota_install_crc32(commit, 12U)) {
        /* Uncommitted/retired pages cannot advance progress. A surviving
         * older snapshot may conservatively replay data after reset. */
        return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    }
    candidate.generation = read_le32(snapshot);
    candidate.committed_bytes = read_le32(snapshot + 4U);
    candidate.prefix_crc32 = read_le32(snapshot + 8U);
    candidate.page_offset = page;
    candidate.next_record_offset = page + COMPANION_U5_COTA_INSTALL_RECORD_OFFSET;
    candidate.initialized = true;
    if (!snapshot_valid(&candidate, read_le32(snapshot + 12U)) ||
        (candidate.generation - 1U) % INSTALL_PAGE_COUNT !=
            page / COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
        return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
    }
    if (r->selected.initialized &&
        (candidate.transaction != r->selected.transaction ||
         !companion_u5_cota_image_identity_equal(&candidate.identity, &r->selected.identity) ||
         candidate.generation == r->selected.generation)) {
        return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
    }
    if (!r->selected.initialized || candidate.generation > r->selected.generation) {
        r->selected = candidate;
    }

    return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
}

static companion_u5_cota_install_load_result_t
finish_records(companion_u5_cota_install_recovery_t *r) {
    if (r->selected.trial_pending) {
        /* A completed scratch swap may have replaced Secondary with the old
         * image. The
         * owner must now check the measured Primary candidate. */
        return COMPANION_U5_COTA_INSTALL_LOAD_VALID;
    }
    r->offset = 0U;
    r->prefix_crc32 = 0U;
    r->phase = RECOVERY_PREFIX;
    return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
}

static companion_u5_cota_install_load_result_t
recover_slice(companion_u5_cota_install_recovery_t *r) {
    const companion_u5_cota_install_storage_t *s = r->storage;
    uint8_t bytes[256];
    if (r->phase == RECOVERY_HEADERS) {
        return recover_header(r);
    }
    if (r->phase == RECOVERY_PREFIX) {
        const uint32_t left = r->selected.committed_bytes - r->offset;
        const uint32_t count = left < sizeof(bytes) ? left : sizeof(bytes);
        if (count != 0U) {
            if (!s->read_image(s->context, r->offset, bytes, count)) {
                return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
            }
            r->prefix_crc32 = extend_crc32(r->prefix_crc32, bytes, count);
            r->offset += count;
        }
        if (r->offset == r->selected.committed_bytes) {
            if (r->prefix_crc32 != r->selected.prefix_crc32) {
                return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
            }
            return COMPANION_U5_COTA_INSTALL_LOAD_VALID;
        }
        return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    }
    if (r->phase == RECOVERY_RECORDS) {
        uint8_t record[16];
        companion_u5_cota_install_load_result_t result;
        const uint32_t end = r->selected.page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES;
        if (r->selected.next_record_offset == end) {
            return finish_records(r);
        }
        if (!s->read(s->context, r->selected.next_record_offset, record, sizeof(record))) {
            return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
        }
        if (erased(record, sizeof(record))) {
            r->offset = r->selected.next_record_offset + sizeof(record);
            r->phase = RECOVERY_TAIL;
            return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
        }
        /* Prefix verification runs after record replay unless MCUboot may
         * already have
         * swapped Secondary away. */
        result = apply_record(&r->selected, record);
        if (result != COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
            return result;
        }
        r->selected.next_record_offset += sizeof(record);
        return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    }
    if (r->phase == RECOVERY_EMPTY || r->phase == RECOVERY_TAIL) {
        const uint32_t end = r->phase == RECOVERY_EMPTY
                                 ? COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES
                                 : r->selected.page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES;
        const uint32_t count = end - r->offset < sizeof(bytes) ? end - r->offset : sizeof(bytes);
        if (count != 0U) {
            if (!s->read(s->context, r->offset, bytes, count)) {
                return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
            }
            if (!erased(bytes, count)) {
                return COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT;
            }
            r->offset += count;
        }
        if (r->offset == end) {
            return r->phase == RECOVERY_EMPTY ? COMPANION_U5_COTA_INSTALL_LOAD_EMPTY
                                              : finish_records(r);
        }
        return COMPANION_U5_COTA_INSTALL_LOAD_PENDING;
    }
    return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
}

companion_u5_cota_install_load_result_t
companion_u5_cota_install_recovery_step(companion_u5_cota_install_recovery_t *r) {
    if (r == NULL || !storage_valid(r->storage)) {
        return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    }
    if (r->phase == RECOVERY_DONE) {
        return r->result;
    }
    r->result = recover_slice(r);
    if (r->result != COMPANION_U5_COTA_INSTALL_LOAD_PENDING) {
        r->phase = RECOVERY_DONE;
        if (r->result == COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
            /* Apparent FF cannot prove untouched ECC after interrupted programming. */
            r->selected.rotate_before_append = true;
        } else {
            memset(&r->selected, 0, sizeof(r->selected));
        }
    }
    return r->result;
}

companion_u5_cota_install_load_result_t
companion_u5_cota_install_journal_load(const companion_u5_cota_install_storage_t *s,
                                       companion_u5_cota_install_journal_t *j) {
    companion_u5_cota_install_recovery_t recovery;
    companion_u5_cota_install_load_result_t result;
    if (j == NULL) {
        return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    }
    memset(j, 0, sizeof(*j));
    if (!companion_u5_cota_install_recovery_start(s, &recovery)) {
        return COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    }
    do {
        result = companion_u5_cota_install_recovery_step(&recovery);
    } while (result == COMPANION_U5_COTA_INSTALL_LOAD_PENDING);
    if (result == COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
        *j = recovery.selected;
    }
    return result;
}

static bool program_checked(const companion_u5_cota_install_storage_t *s, uint32_t offset,
                            const uint8_t *bytes, size_t length) {
    uint8_t stored[COMPANION_U5_COTA_INSTALL_HEADER_BYTES];
    return length <= sizeof(stored) && s->read(s->context, offset, stored, length) &&
           erased(stored, length) && s->program(s->context, offset, bytes, length) &&
           s->read(s->context, offset, stored, length) && memcmp(stored, bytes, length) == 0;
}

/* Commit the replacement before discarding the old page. Every programmed
 * quadword is fresh since its page erase. No generation wrap is allowed. */
static bool open_page(const companion_u5_cota_install_storage_t *s,
                      companion_u5_cota_install_journal_t *j) {
    _Alignas(16) uint8_t header[COMPANION_U5_COTA_INSTALL_HEADER_BYTES];
    _Alignas(16) uint8_t snapshot[16];
    _Alignas(16) uint8_t commit[16];
    const uint32_t generation = j->generation + 1U;
    const uint32_t page = j->generation == 0U
                              ? 0U
                              : (j->page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES) %
                                    COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES;
    if (j->generation == UINT32_MAX ||
        !companion_u5_cota_install_header_encode(j->transaction, &j->identity, header)) {
        return false;
    }
    write_le32(snapshot, generation);
    write_le32(snapshot + 4U, j->committed_bytes);
    write_le32(snapshot + 8U, j->prefix_crc32);
    write_le32(snapshot + 12U, state_bits(j));
    write_le32(commit, INSTALL_COMMIT_MAGIC);
    write_le32(commit + 4U, read_le32(header + 124U));
    write_le32(commit + 8U, companion_u5_cota_install_crc32(snapshot, sizeof(snapshot)));
    write_le32(commit + 12U, companion_u5_cota_install_crc32(commit, 12U));
    if (!s->erase_page(s->context, page) ||
        empty_range(s, page, page + COMPANION_U5_OTA_FLASH_PAGE_BYTES) !=
            COMPANION_U5_COTA_INSTALL_LOAD_EMPTY ||
        !program_checked(s, page, header, sizeof(header)) ||
        !program_checked(s, page + COMPANION_U5_COTA_INSTALL_SNAPSHOT_OFFSET, snapshot,
                         sizeof(snapshot)) ||
        !program_checked(s, page + COMPANION_U5_COTA_INSTALL_COMMIT_OFFSET, commit,
                         sizeof(commit))) {
        return false;
    }
    j->generation = generation;
    j->page_offset = page;
    j->next_record_offset = page + COMPANION_U5_COTA_INSTALL_RECORD_OFFSET;
    j->initialized = true;
    j->rotate_before_append = false;
    return true;
}

bool companion_u5_cota_install_journal_begin_recovered(
    companion_u5_cota_install_recovery_t *r, uint32_t transaction,
    const companion_u5_cota_image_identity_t *identity, companion_u5_cota_install_journal_t *j) {
    companion_u5_cota_install_journal_t loaded = {0};
    if (r == NULL || !storage_valid(r->storage) || r->phase != RECOVERY_DONE || j == NULL ||
        transaction == 0U || !identity_valid(identity)) {
        return false;
    }
    if (r->result == COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
        if (r->selected.transaction != transaction ||
            !companion_u5_cota_image_identity_equal(&r->selected.identity, identity)) {
            return false;
        }
        *j = r->selected;
        return true;
    }
    if (r->result != COMPANION_U5_COTA_INSTALL_LOAD_EMPTY) {
        return false;
    }
    /* Consume the exclusive owner's empty proof before the first write. */
    r->result = COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR;
    loaded.identity = *identity;
    loaded.transaction = transaction;
    if (!open_page(r->storage, &loaded)) {
        return false;
    }
    *j = loaded;
    return true;
}

bool companion_u5_cota_install_journal_begin(const companion_u5_cota_install_storage_t *s,
                                             uint32_t transaction,
                                             const companion_u5_cota_image_identity_t *identity,
                                             companion_u5_cota_install_journal_t *j) {
    companion_u5_cota_install_recovery_t recovery;
    if (!companion_u5_cota_install_recovery_start(s, &recovery)) {
        return false;
    }
    while (companion_u5_cota_install_recovery_step(&recovery) ==
           COMPANION_U5_COTA_INSTALL_LOAD_PENDING) {
    }
    return companion_u5_cota_install_journal_begin_recovered(&recovery, transaction, identity, j);
}

static bool append_record(const companion_u5_cota_install_storage_t *s,
                          companion_u5_cota_install_journal_t *j,
                          companion_u5_cota_install_record_type_t type, uint32_t value,
                          uint32_t crc) {
    _Alignas(16) uint8_t record[16];
    companion_u5_cota_install_journal_t next;
    if (!storage_valid(s) || j == NULL || !j->initialized) {
        return false;
    }
    write_le32(record, (uint32_t)type);
    write_le32(record + 4U, value);
    write_le32(record + 8U, crc);
    write_le32(record + 12U, companion_u5_cota_install_crc32(record, 12U));
    next = *j;
    if (apply_record(&next, record) != COMPANION_U5_COTA_INSTALL_LOAD_VALID) {
        return false;
    }
    if (j->rotate_before_append ||
        j->next_record_offset == j->page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
        if (!open_page(s, j)) {
            return false;
        }
    }
    if (j->next_record_offset < j->page_offset + COMPANION_U5_COTA_INSTALL_RECORD_OFFSET ||
        j->next_record_offset + sizeof(record) >
            j->page_offset + COMPANION_U5_OTA_FLASH_PAGE_BYTES ||
        !program_checked(s, j->next_record_offset, record, sizeof(record))) {
        return false;
    }
    next.generation = j->generation;
    next.page_offset = j->page_offset;
    next.next_record_offset = j->next_record_offset + sizeof(record);
    next.rotate_before_append = false;
    *j = next;
    return true;
}

bool companion_u5_cota_install_journal_append(const companion_u5_cota_install_storage_t *s,
                                              companion_u5_cota_install_journal_t *j,
                                              companion_u5_cota_install_record_type_t type,
                                              uint32_t value, uint32_t data_crc32) {
    if (j == NULL || type == COMPANION_U5_COTA_INSTALL_RECORD_PROGRESS ||
        type == COMPANION_U5_COTA_INSTALL_RECORD_CANDIDATE_BOOT || data_crc32 != 0U) {
        return false;
    }
    return append_record(s, j, type, value, j->prefix_crc32);
}

bool companion_u5_cota_install_journal_record_candidate_boot(
    const companion_u5_cota_install_storage_t *s, companion_u5_cota_install_journal_t *j) {
    if (j == NULL || !j->trial_pending || j->trial_attempts >= 3U) {
        return false;
    }
    return append_record(s, j, COMPANION_U5_COTA_INSTALL_RECORD_CANDIDATE_BOOT,
                         (uint32_t)j->trial_attempts + 1U, j->prefix_crc32);
}

bool companion_u5_cota_install_journal_commit_progress(const companion_u5_cota_install_storage_t *s,
                                                       companion_u5_cota_install_journal_t *j,
                                                       uint32_t committed_bytes,
                                                       uint32_t data_crc32) {
    uint8_t bytes[COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES];
    uint32_t count;
    if (!storage_valid(s) || j == NULL || !j->initialized || !j->erase_ready || j->finished ||
        committed_bytes <= j->committed_bytes || committed_bytes > j->identity.image_bytes ||
        committed_bytes - j->committed_bytes > sizeof(bytes) ||
        (committed_bytes != j->identity.image_bytes && committed_bytes % 16U != 0U)) {
        return false;
    }
    count = committed_bytes - j->committed_bytes;
    if (!s->read_image(s->context, j->committed_bytes, bytes, count) ||
        companion_u5_cota_install_crc32(bytes, count) != data_crc32) {
        return false;
    }
    return append_record(s, j, COMPANION_U5_COTA_INSTALL_RECORD_PROGRESS, committed_bytes,
                         extend_crc32(j->prefix_crc32, bytes, count));
}
