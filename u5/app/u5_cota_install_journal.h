#ifndef COMPANION_U5_COTA_INSTALL_JOURNAL_H
#define COMPANION_U5_COTA_INSTALL_JOURNAL_H

#include "u5_cota_image_transfer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_COTA_INSTALL_HEADER_BYTES 128U
#define COMPANION_U5_COTA_INSTALL_RECORD_BYTES 16U
#define COMPANION_U5_COTA_INSTALL_SNAPSHOT_OFFSET 128U
#define COMPANION_U5_COTA_INSTALL_COMMIT_OFFSET 144U
#define COMPANION_U5_COTA_INSTALL_RECORD_OFFSET 160U
#define COMPANION_U5_COTA_INSTALL_PROGRESS_UNIT_BYTES 16U
#define COMPANION_U5_COTA_INSTALL_RECOVERY_READ_BUDGET 512U

typedef struct {
    void *context;
    bool (*read)(void *context, uint32_t offset, uint8_t *bytes, size_t length);
    /* Erases exactly one journal page at a relative, page-aligned offset. */
    bool (*erase_page)(void *context, uint32_t offset);
    bool (*program)(void *context, uint32_t offset, const uint8_t *bytes, size_t length);
    bool (*read_image)(void *context, uint32_t offset, uint8_t *bytes, size_t length);
} companion_u5_cota_install_storage_t;

typedef enum {
    COMPANION_U5_COTA_INSTALL_LOAD_EMPTY = 0,
    COMPANION_U5_COTA_INSTALL_LOAD_VALID,
    COMPANION_U5_COTA_INSTALL_LOAD_CORRUPT,
    COMPANION_U5_COTA_INSTALL_LOAD_IO_ERROR,
    COMPANION_U5_COTA_INSTALL_LOAD_UNSUPPORTED,
    COMPANION_U5_COTA_INSTALL_LOAD_PENDING,
} companion_u5_cota_install_load_result_t;

typedef enum {
    COMPANION_U5_COTA_INSTALL_RECORD_PROGRESS = 1,
    COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY = 2,
    COMPANION_U5_COTA_INSTALL_RECORD_FINISHED = 3,
    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING = 4,
    COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_ARMED = 5,
    COMPANION_U5_COTA_INSTALL_RECORD_CANDIDATE_BOOT = 6,
} companion_u5_cota_install_record_type_t;

typedef struct {
    companion_u5_cota_image_identity_t identity;
    uint32_t transaction;
    uint32_t committed_bytes;
    uint32_t prefix_crc32;
    uint32_t generation;
    uint32_t page_offset;
    uint32_t next_record_offset;
    bool initialized;
    bool rotate_before_append;
    bool erase_ready;
    bool finished;
    bool trial_pending;
    bool trial_armed;
    uint8_t trial_attempts;
} companion_u5_cota_install_journal_t;

typedef struct {
    const companion_u5_cota_install_storage_t *storage;
    companion_u5_cota_install_journal_t selected;
    uint32_t offset;
    uint32_t prefix_crc32;
    uint8_t phase;
    companion_u5_cota_install_load_result_t result;
} companion_u5_cota_install_recovery_t;

/* Storage must outlive recovery. Start performs no I/O; step reads at most
 * RECOVERY_READ_BUDGET bytes and never erases or programs. selected is usable
 * only when result is LOAD_VALID. */
bool companion_u5_cota_install_recovery_start(const companion_u5_cota_install_storage_t *storage,
                                              companion_u5_cota_install_recovery_t *recovery);
companion_u5_cota_install_load_result_t
companion_u5_cota_install_recovery_step(companion_u5_cota_install_recovery_t *recovery);
/* Consumes a completed recovery result; an EMPTY result permits first-page
 * creation without a second synchronous full-journal scan. Single owner only. */
bool companion_u5_cota_install_journal_begin_recovered(
    companion_u5_cota_install_recovery_t *recovery, uint32_t transaction,
    const companion_u5_cota_image_identity_t *identity,
    companion_u5_cota_install_journal_t *journal);

uint32_t companion_u5_cota_install_crc32(const uint8_t *bytes, size_t length);
bool companion_u5_cota_install_header_encode(
    uint32_t transaction, const companion_u5_cota_image_identity_t *identity,
    uint8_t header[COMPANION_U5_COTA_INSTALL_HEADER_BYTES]);
bool companion_u5_cota_install_header_decode(
    const uint8_t header[COMPANION_U5_COTA_INSTALL_HEADER_BYTES], uint32_t *transaction,
    companion_u5_cota_image_identity_t *identity);
/* Synchronous convenience for desktop/maintenance callers, not runtime. */
companion_u5_cota_install_load_result_t
companion_u5_cota_install_journal_load(const companion_u5_cota_install_storage_t *storage,
                                       companion_u5_cota_install_journal_t *journal);
bool companion_u5_cota_install_journal_begin(const companion_u5_cota_install_storage_t *storage,
                                             uint32_t transaction,
                                             const companion_u5_cota_image_identity_t *identity,
                                             companion_u5_cota_install_journal_t *journal);
bool companion_u5_cota_install_journal_append(const companion_u5_cota_install_storage_t *storage,
                                              companion_u5_cota_install_journal_t *journal,
                                              companion_u5_cota_install_record_type_t type,
                                              uint32_t value, uint32_t data_crc32);
bool companion_u5_cota_install_journal_commit_progress(
    const companion_u5_cota_install_storage_t *storage,
    companion_u5_cota_install_journal_t *journal, uint32_t committed_bytes, uint32_t data_crc32);
/* Caller must first independently measure the unconfirmed candidate in Primary.
 * This record is never inferred from TRIAL_ARMED or a transport acknowledgement. */
bool companion_u5_cota_install_journal_record_candidate_boot(
    const companion_u5_cota_install_storage_t *storage,
    companion_u5_cota_install_journal_t *journal);
bool companion_u5_cota_install_journal_layout_fits(uint32_t image_bytes);

#endif
