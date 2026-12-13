#ifndef COMPANION_S3_STORAGE_SERVICE_H
#define COMPANION_S3_STORAGE_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_STORAGE_MAX_PATH_LENGTH (96U)
#define COMPANION_S3_STORAGE_MAX_PATH_BYTES (COMPANION_S3_STORAGE_MAX_PATH_LENGTH + 1U)
#define COMPANION_S3_STORAGE_SHA256_BYTES (32U)
#define COMPANION_S3_STORAGE_MAX_RECORDS (32U)
#define COMPANION_S3_STORAGE_MAX_EVENT_PHOTOS (4U)

#define COMPANION_S3_STORAGE_MODEL_MAX_BYTES (32U * 1024U * 1024U)
#define COMPANION_S3_STORAGE_TOKENIZER_MAX_BYTES (2U * 1024U * 1024U)
#define COMPANION_S3_STORAGE_PROFILE_MAX_BYTES (64U * 1024U)
#define COMPANION_S3_STORAGE_MEMORY_MAX_BYTES (64U * 1024U)
#define COMPANION_S3_STORAGE_CONFIG_MAX_BYTES (64U * 1024U)
#define COMPANION_S3_STORAGE_LOG_MAX_BYTES (64U * 1024U)
#define COMPANION_S3_STORAGE_PHOTO_MAX_BYTES (512U * 1024U)
#define COMPANION_S3_STORAGE_UPDATE_MAX_BYTES (16U * 1024U * 1024U)

typedef enum {
    COMPANION_S3_STORAGE_KIND_INVALID = 0,
    COMPANION_S3_STORAGE_KIND_MODEL,
    COMPANION_S3_STORAGE_KIND_TOKENIZER,
    COMPANION_S3_STORAGE_KIND_PROFILE,
    COMPANION_S3_STORAGE_KIND_MEMORY,
    COMPANION_S3_STORAGE_KIND_CONFIG,
    COMPANION_S3_STORAGE_KIND_LOG,
    COMPANION_S3_STORAGE_KIND_PHOTO,
    COMPANION_S3_STORAGE_KIND_UPDATE,
    COMPANION_S3_STORAGE_KIND_COUNT
} companion_s3_storage_kind_t;

typedef enum {
    COMPANION_S3_STORAGE_FILESYSTEM_UNKNOWN = 0,
    COMPANION_S3_STORAGE_FILESYSTEM_FAT32
} companion_s3_storage_filesystem_t;

typedef enum {
    COMPANION_S3_STORAGE_SPI_LEVEL_UNKNOWN = 0,
    COMPANION_S3_STORAGE_SPI_LEVEL_3V3
} companion_s3_storage_spi_level_t;

typedef enum {
    COMPANION_S3_STORAGE_REASON_OK = 0,
    COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT,
    COMPANION_S3_STORAGE_REASON_MOUNT_REJECTED,
    COMPANION_S3_STORAGE_REASON_NOT_MOUNTED,
    COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED,
    COMPANION_S3_STORAGE_REASON_PATH_REJECTED,
    COMPANION_S3_STORAGE_REASON_SIZE_REJECTED,
    COMPANION_S3_STORAGE_REASON_PROFILE_REQUIRED,
    COMPANION_S3_STORAGE_REASON_PENDING_EXISTS,
    COMPANION_S3_STORAGE_REASON_CAPACITY_REACHED,
    COMPANION_S3_STORAGE_REASON_PHOTO_LIMIT,
    COMPANION_S3_STORAGE_REASON_PHOTO_EXISTS,
    COMPANION_S3_STORAGE_REASON_NO_PENDING,
    COMPANION_S3_STORAGE_REASON_BYTE_COUNT_MISMATCH,
    COMPANION_S3_STORAGE_REASON_HASH_INVALID,
    COMPANION_S3_STORAGE_REASON_NOT_FOUND,
    COMPANION_S3_STORAGE_REASON_AUTH_REQUIRED,
    COMPANION_S3_STORAGE_REASON_PROFILE_ID_MISMATCH,
    COMPANION_S3_STORAGE_REASON_PROFILE_ONLY_REJECTED,
    COMPANION_S3_STORAGE_REASON_RECOVERY_FAILED
} companion_s3_storage_reason_t;

typedef struct {
    bool accepted;
    companion_s3_storage_reason_t reason;
} companion_s3_storage_result_t;

typedef struct {
    bool card_identified;
    companion_s3_storage_filesystem_t filesystem;
    companion_s3_storage_spi_level_t spi_level;
    uint32_t measured_supply_mv;
} companion_s3_storage_mount_facts_t;

typedef struct {
    uint32_t byte_count;
    uint32_t profile_id;
    uint8_t sha256[COMPANION_S3_STORAGE_SHA256_BYTES];
} companion_s3_storage_write_manifest_t;

typedef struct {
    uint32_t written_byte_count;
    bool hash_valid;
    uint8_t sha256[COMPANION_S3_STORAGE_SHA256_BYTES];
} companion_s3_storage_commit_evidence_t;

typedef struct {
    bool authorized;
    bool profile_only;
    uint32_t profile_id;
} companion_s3_storage_delete_request_t;

typedef struct {
    bool in_use;
    companion_s3_storage_kind_t kind;
    uint32_t byte_count;
    uint32_t profile_id;
    uint8_t sha256[COMPANION_S3_STORAGE_SHA256_BYTES];
    char path[COMPANION_S3_STORAGE_MAX_PATH_BYTES];
} companion_s3_storage_record_t;

typedef struct {
    bool mounted;
    bool degraded;
    companion_s3_storage_record_t records[COMPANION_S3_STORAGE_MAX_RECORDS];
    uint32_t record_count;
    companion_s3_storage_record_t pending_record;
} companion_s3_storage_t;

/*
 * Owner: S3 application storage policy; callers own the service object and
 * serialize all calls. Path APIs require a caller-supplied readable byte
 * capacity that includes the NUL terminator. Valid inputs are bounded metadata
 * and adapter evidence. Storage path components use only ASCII letters,
 * digits, '.', '_' and '-' and reject repeated separators and dot traversal.
 * Return/error: invalid or contradictory inputs are rejected without changing
 * committed records. Call context: task or host-test, never an ISR. This
 * interface does not allocate, block, log, access a peripheral, or retain
 * media bytes; the target adapter performs all storage I/O.
 */
void companion_s3_storage_init(companion_s3_storage_t *service);

companion_s3_storage_result_t
companion_s3_storage_mount(companion_s3_storage_t *service,
                           const companion_s3_storage_mount_facts_t *facts);

bool companion_s3_storage_is_mounted(const companion_s3_storage_t *service);
bool companion_s3_storage_is_degraded(const companion_s3_storage_t *service);
bool companion_s3_storage_has_pending(const companion_s3_storage_t *service);
uint32_t companion_s3_storage_count(const companion_s3_storage_t *service);

bool companion_s3_storage_classify_path(const char *path, size_t path_capacity,
                                        companion_s3_storage_kind_t *kind);
uint32_t companion_s3_storage_max_bytes(companion_s3_storage_kind_t kind);

companion_s3_storage_result_t
companion_s3_storage_begin(companion_s3_storage_t *service, const char *path, size_t path_capacity,
                           const companion_s3_storage_write_manifest_t *manifest);

companion_s3_storage_result_t
companion_s3_storage_commit(companion_s3_storage_t *service,
                            const companion_s3_storage_commit_evidence_t *evidence);

companion_s3_storage_result_t companion_s3_storage_abort(companion_s3_storage_t *service);

companion_s3_storage_result_t companion_s3_storage_find(const companion_s3_storage_t *service,
                                                        const char *path, size_t path_capacity,
                                                        companion_s3_storage_record_t *record);

companion_s3_storage_result_t
companion_s3_storage_delete(companion_s3_storage_t *service, const char *path, size_t path_capacity,
                            const companion_s3_storage_delete_request_t *request);

companion_s3_storage_result_t
companion_s3_storage_mark_recovery_required(companion_s3_storage_t *service);

companion_s3_storage_result_t companion_s3_storage_recover(companion_s3_storage_t *service,
                                                           bool recovery_succeeded);

#endif
