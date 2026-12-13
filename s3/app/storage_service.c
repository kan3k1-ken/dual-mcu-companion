#include "storage_service.h"

#include <stddef.h>
#include <string.h>

static companion_s3_storage_result_t rejected(companion_s3_storage_reason_t reason) {
    return (companion_s3_storage_result_t){.accepted = false, .reason = reason};
}

static companion_s3_storage_result_t accepted(void) {
    return (companion_s3_storage_result_t){.accepted = true,
                                           .reason = COMPANION_S3_STORAGE_REASON_OK};
}

static bool valid_kind(companion_s3_storage_kind_t kind) {
    return (kind > COMPANION_S3_STORAGE_KIND_INVALID) && (kind < COMPANION_S3_STORAGE_KIND_COUNT);
}

static bool profile_kind(companion_s3_storage_kind_t kind) {
    return (kind == COMPANION_S3_STORAGE_KIND_PROFILE) ||
           (kind == COMPANION_S3_STORAGE_KIND_MEMORY);
}

static bool control_byte(unsigned char byte) { return (byte < 0x20U) || (byte == 0x7FU); }

static bool safe_path_byte(unsigned char byte) {
    return ((byte >= (unsigned char)'a') && (byte <= (unsigned char)'z')) ||
           ((byte >= (unsigned char)'A') && (byte <= (unsigned char)'Z')) ||
           ((byte >= (unsigned char)'0') && (byte <= (unsigned char)'9')) ||
           byte == (unsigned char)'/' || byte == (unsigned char)'.' || byte == (unsigned char)'_' ||
           byte == (unsigned char)'-';
}

static bool hash_present(const uint8_t hash[COMPANION_S3_STORAGE_SHA256_BYTES]) {
    size_t index;

    for (index = 0U; index < COMPANION_S3_STORAGE_SHA256_BYTES; ++index) {
        if (hash[index] != 0U) {
            return true;
        }
    }
    return false;
}

static bool inspect_path(const char *path, size_t path_capacity, size_t *path_length) {
    size_t scan_limit;
    size_t index;

    if ((path == NULL) || (path_length == NULL) || (path_capacity == 0U)) {
        return false;
    }

    scan_limit = path_capacity;
    if (scan_limit > COMPANION_S3_STORAGE_MAX_PATH_BYTES) {
        scan_limit = COMPANION_S3_STORAGE_MAX_PATH_BYTES;
    }
    for (index = 0U; index < scan_limit; ++index) {
        const unsigned char byte = (unsigned char)path[index];

        if (byte == 0U) {
            *path_length = index;
            return true;
        }
        if (control_byte(byte) || !safe_path_byte(byte) || (byte == (unsigned char)'\\')) {
            return false;
        }
        if ((index > 0U) && (path[index - 1U] == '/') && (byte == '/')) {
            return false;
        }
        if ((index > 0U) && (path[index - 1U] == '.') && (byte == '.')) {
            return false;
        }
    }
    return false;
}

static bool has_prefix(const char *path, size_t path_length, const char *prefix) {
    const size_t prefix_length = strlen(prefix);

    return (path_length >= prefix_length) && (strncmp(path, prefix, prefix_length) == 0);
}

static bool has_dot_component(const char *path, size_t path_length) {
    size_t component_start = 0U;
    size_t index;

    for (index = 0U; index <= path_length; ++index) {
        if ((index == path_length) || (path[index] == '/')) {
            if (((index - component_start) == 1U) && (path[component_start] == '.')) {
                return true;
            }
            component_start = index + 1U;
        }
    }
    return false;
}

bool companion_s3_storage_classify_path(const char *path, size_t path_capacity,
                                        companion_s3_storage_kind_t *kind) {
    static const char *const prefixes[] = {
        "/models/", "/tokenizers/", "/profiles/", "/memory/",
        "/config/", "/logs/",       "/photos/",   "/ota/staging/",
    };
    static const companion_s3_storage_kind_t kinds[] = {
        COMPANION_S3_STORAGE_KIND_MODEL,   COMPANION_S3_STORAGE_KIND_TOKENIZER,
        COMPANION_S3_STORAGE_KIND_PROFILE, COMPANION_S3_STORAGE_KIND_MEMORY,
        COMPANION_S3_STORAGE_KIND_CONFIG,  COMPANION_S3_STORAGE_KIND_LOG,
        COMPANION_S3_STORAGE_KIND_PHOTO,   COMPANION_S3_STORAGE_KIND_UPDATE,
    };
    size_t path_length = 0U;
    size_t index;

    if (kind == NULL) {
        return false;
    }
    *kind = COMPANION_S3_STORAGE_KIND_INVALID;
    if (!inspect_path(path, path_capacity, &path_length)) {
        return false;
    }

    if ((path_length == 0U) || (path_length > COMPANION_S3_STORAGE_MAX_PATH_LENGTH) ||
        (path[path_length - 1U] == '/')) {
        return false;
    }
    if (has_dot_component(path, path_length)) {
        return false;
    }

    for (index = 0U; index < (sizeof(prefixes) / sizeof(prefixes[0])); ++index) {
        if (has_prefix(path, path_length, prefixes[index]) &&
            (path_length > strlen(prefixes[index]))) {
            *kind = kinds[index];
            return true;
        }
    }
    return false;
}

uint32_t companion_s3_storage_max_bytes(companion_s3_storage_kind_t kind) {
    if (!valid_kind(kind)) {
        return 0U;
    }
    switch (kind) {
    case COMPANION_S3_STORAGE_KIND_MODEL:
        return COMPANION_S3_STORAGE_MODEL_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_TOKENIZER:
        return COMPANION_S3_STORAGE_TOKENIZER_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_PROFILE:
        return COMPANION_S3_STORAGE_PROFILE_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_MEMORY:
        return COMPANION_S3_STORAGE_MEMORY_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_CONFIG:
        return COMPANION_S3_STORAGE_CONFIG_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_LOG:
        return COMPANION_S3_STORAGE_LOG_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_PHOTO:
        return COMPANION_S3_STORAGE_PHOTO_MAX_BYTES;
    case COMPANION_S3_STORAGE_KIND_UPDATE:
        return COMPANION_S3_STORAGE_UPDATE_MAX_BYTES;
    default:
        return 0U;
    }
}

static void clear_record(companion_s3_storage_record_t *record) {
    (void)memset(record, 0, sizeof(*record));
}

static void clear_records(companion_s3_storage_t *service) {
    uint32_t index;

    for (index = 0U; index < COMPANION_S3_STORAGE_MAX_RECORDS; ++index) {
        clear_record(&service->records[index]);
    }
    service->record_count = 0U;
}

static void copy_path(char *destination, const char *source) {
    size_t index;

    for (index = 0U; index < COMPANION_S3_STORAGE_MAX_PATH_BYTES; ++index) {
        destination[index] = source[index];
        if (destination[index] == '\0') {
            return;
        }
    }
    destination[COMPANION_S3_STORAGE_MAX_PATH_LENGTH] = '\0';
}

static int32_t record_index(const companion_s3_storage_t *service, const char *path) {
    uint32_t index;

    for (index = 0U; index < service->record_count; ++index) {
        if (service->records[index].in_use && (strcmp(service->records[index].path, path) == 0)) {
            return (int32_t)index;
        }
    }
    return -1;
}

static uint32_t photo_count(const companion_s3_storage_t *service) {
    uint32_t count = 0U;
    uint32_t index;

    for (index = 0U; index < service->record_count; ++index) {
        if (service->records[index].in_use &&
            (service->records[index].kind == COMPANION_S3_STORAGE_KIND_PHOTO)) {
            ++count;
        }
    }
    return count;
}

void companion_s3_storage_init(companion_s3_storage_t *service) {
    if (service != NULL) {
        (void)memset(service, 0, sizeof(*service));
    }
}

companion_s3_storage_result_t
companion_s3_storage_mount(companion_s3_storage_t *service,
                           const companion_s3_storage_mount_facts_t *facts) {
    if ((service == NULL) || (facts == NULL)) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    /* A remount attempt cannot leave an unverified media session active. */
    service->mounted = false;
    clear_record(&service->pending_record);
    if (!facts->card_identified || (facts->filesystem != COMPANION_S3_STORAGE_FILESYSTEM_FAT32) ||
        (facts->spi_level != COMPANION_S3_STORAGE_SPI_LEVEL_3V3) ||
        (facts->measured_supply_mv < 3000U) || (facts->measured_supply_mv > 3600U)) {
        return rejected(COMPANION_S3_STORAGE_REASON_MOUNT_REJECTED);
    }
    /* Mount facts do not identify a media instance or prove inventory
     * reconciliation. Never expose records from a prior card/session. */
    clear_records(service);
    service->degraded = false;
    service->mounted = true;
    return accepted();
}

bool companion_s3_storage_is_mounted(const companion_s3_storage_t *service) {
    return (service != NULL) && service->mounted;
}

bool companion_s3_storage_is_degraded(const companion_s3_storage_t *service) {
    return (service != NULL) && service->degraded;
}

bool companion_s3_storage_has_pending(const companion_s3_storage_t *service) {
    return (service != NULL) && service->pending_record.in_use;
}

uint32_t companion_s3_storage_count(const companion_s3_storage_t *service) {
    return (service != NULL) ? service->record_count : 0U;
}

companion_s3_storage_result_t
companion_s3_storage_begin(companion_s3_storage_t *service, const char *path, size_t path_capacity,
                           const companion_s3_storage_write_manifest_t *manifest) {
    companion_s3_storage_kind_t kind;
    int32_t existing_index;

    if ((service == NULL) || (path == NULL) || (manifest == NULL)) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!service->mounted) {
        return rejected(COMPANION_S3_STORAGE_REASON_NOT_MOUNTED);
    }
    if (service->degraded) {
        return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED);
    }
    if (service->pending_record.in_use) {
        return rejected(COMPANION_S3_STORAGE_REASON_PENDING_EXISTS);
    }
    if (!companion_s3_storage_classify_path(path, path_capacity, &kind)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PATH_REJECTED);
    }
    if (manifest->byte_count > companion_s3_storage_max_bytes(kind)) {
        return rejected(COMPANION_S3_STORAGE_REASON_SIZE_REJECTED);
    }
    if (!hash_present(manifest->sha256)) {
        return rejected(COMPANION_S3_STORAGE_REASON_HASH_INVALID);
    }
    if (profile_kind(kind) && (manifest->profile_id == 0U)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PROFILE_REQUIRED);
    }

    existing_index = record_index(service, path);
    if ((kind == COMPANION_S3_STORAGE_KIND_PHOTO) && (existing_index >= 0)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PHOTO_EXISTS);
    }
    if ((existing_index < 0) && (service->record_count >= COMPANION_S3_STORAGE_MAX_RECORDS)) {
        return rejected(COMPANION_S3_STORAGE_REASON_CAPACITY_REACHED);
    }
    if ((kind == COMPANION_S3_STORAGE_KIND_PHOTO) &&
        (photo_count(service) >= COMPANION_S3_STORAGE_MAX_EVENT_PHOTOS)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PHOTO_LIMIT);
    }

    clear_record(&service->pending_record);
    service->pending_record.in_use = true;
    service->pending_record.kind = kind;
    service->pending_record.byte_count = manifest->byte_count;
    service->pending_record.profile_id = manifest->profile_id;
    (void)memcpy(service->pending_record.sha256, manifest->sha256,
                 sizeof(service->pending_record.sha256));
    copy_path(service->pending_record.path, path);
    return accepted();
}

companion_s3_storage_result_t
companion_s3_storage_commit(companion_s3_storage_t *service,
                            const companion_s3_storage_commit_evidence_t *evidence) {
    int32_t existing_index;

    if ((service == NULL) || (evidence == NULL)) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!service->mounted) {
        return rejected(COMPANION_S3_STORAGE_REASON_NOT_MOUNTED);
    }
    if (service->degraded) {
        return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED);
    }
    if (!service->pending_record.in_use) {
        return rejected(COMPANION_S3_STORAGE_REASON_NO_PENDING);
    }
    if (evidence->written_byte_count != service->pending_record.byte_count) {
        return rejected(COMPANION_S3_STORAGE_REASON_BYTE_COUNT_MISMATCH);
    }
    if (!evidence->hash_valid ||
        (memcmp(evidence->sha256, service->pending_record.sha256, sizeof(evidence->sha256)) != 0)) {
        return rejected(COMPANION_S3_STORAGE_REASON_HASH_INVALID);
    }

    existing_index = record_index(service, service->pending_record.path);
    if (existing_index >= 0) {
        service->records[existing_index] = service->pending_record;
    } else {
        if (service->record_count >= COMPANION_S3_STORAGE_MAX_RECORDS) {
            return rejected(COMPANION_S3_STORAGE_REASON_CAPACITY_REACHED);
        }
        service->records[service->record_count] = service->pending_record;
        ++service->record_count;
    }
    clear_record(&service->pending_record);
    return accepted();
}

companion_s3_storage_result_t companion_s3_storage_abort(companion_s3_storage_t *service) {
    if (service == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!service->pending_record.in_use) {
        return rejected(COMPANION_S3_STORAGE_REASON_NO_PENDING);
    }
    clear_record(&service->pending_record);
    return accepted();
}

companion_s3_storage_result_t companion_s3_storage_find(const companion_s3_storage_t *service,
                                                        const char *path, size_t path_capacity,
                                                        companion_s3_storage_record_t *record) {
    companion_s3_storage_kind_t kind;
    int32_t index;

    if ((service == NULL) || (path == NULL) || (record == NULL)) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!service->mounted) {
        return rejected(COMPANION_S3_STORAGE_REASON_NOT_MOUNTED);
    }
    if (service->degraded) {
        return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED);
    }
    if (!companion_s3_storage_classify_path(path, path_capacity, &kind)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PATH_REJECTED);
    }
    index = record_index(service, path);
    if (index < 0) {
        return rejected(COMPANION_S3_STORAGE_REASON_NOT_FOUND);
    }
    *record = service->records[index];
    return accepted();
}

companion_s3_storage_result_t
companion_s3_storage_delete(companion_s3_storage_t *service, const char *path, size_t path_capacity,
                            const companion_s3_storage_delete_request_t *request) {
    companion_s3_storage_kind_t kind;
    int32_t index;
    uint32_t move_index;

    if ((service == NULL) || (path == NULL) || (request == NULL)) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    if (!service->mounted) {
        return rejected(COMPANION_S3_STORAGE_REASON_NOT_MOUNTED);
    }
    if (service->degraded) {
        return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_REQUIRED);
    }
    if (!companion_s3_storage_classify_path(path, path_capacity, &kind)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PATH_REJECTED);
    }
    if (!request->authorized) {
        return rejected(COMPANION_S3_STORAGE_REASON_AUTH_REQUIRED);
    }
    if (request->profile_only && !profile_kind(kind)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PROFILE_ONLY_REJECTED);
    }
    if (profile_kind(kind)) {
        if (request->profile_id == 0U) {
            return rejected(COMPANION_S3_STORAGE_REASON_PROFILE_REQUIRED);
        }
        index = record_index(service, path);
        if (index >= 0 && (service->records[index].profile_id != request->profile_id)) {
            return rejected(COMPANION_S3_STORAGE_REASON_PROFILE_ID_MISMATCH);
        }
    }

    index = record_index(service, path);
    if (index < 0) {
        return rejected(COMPANION_S3_STORAGE_REASON_NOT_FOUND);
    }
    if (service->pending_record.in_use && (strcmp(service->pending_record.path, path) == 0)) {
        return rejected(COMPANION_S3_STORAGE_REASON_PENDING_EXISTS);
    }

    for (move_index = (uint32_t)index; move_index + 1U < service->record_count; ++move_index) {
        service->records[move_index] = service->records[move_index + 1U];
    }
    --service->record_count;
    clear_record(&service->records[service->record_count]);
    return accepted();
}

companion_s3_storage_result_t
companion_s3_storage_mark_recovery_required(companion_s3_storage_t *service) {
    if (service == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    service->degraded = true;
    clear_record(&service->pending_record);
    clear_records(service);
    return accepted();
}

companion_s3_storage_result_t companion_s3_storage_recover(companion_s3_storage_t *service,
                                                           bool recovery_succeeded) {
    if (service == NULL) {
        return rejected(COMPANION_S3_STORAGE_REASON_INVALID_ARGUMENT);
    }
    clear_record(&service->pending_record);
    clear_records(service);
    if (!recovery_succeeded) {
        service->degraded = true;
        return rejected(COMPANION_S3_STORAGE_REASON_RECOVERY_FAILED);
    }
    service->degraded = false;
    return accepted();
}
