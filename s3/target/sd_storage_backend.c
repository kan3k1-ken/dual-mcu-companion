#include "sd_storage_backend.h"

#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_vfs_fat.h"
#include "esp_log.h"
#include "mbedtls/sha256.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define COMPANION_S3_SD_SPI_HOST SPI2_HOST
#define COMPANION_S3_SD_CS_GPIO GPIO_NUM_10
#define COMPANION_S3_SD_MOSI_GPIO GPIO_NUM_11
#define COMPANION_S3_SD_MISO_GPIO GPIO_NUM_12
#define COMPANION_S3_SD_SCK_GPIO GPIO_NUM_13

static bool valid_verified_facts(const companion_s3_sd_storage_backend_t *backend) {
    return backend != NULL && backend->config.fat32_verified &&
           backend->config.measured_supply_mv >= 3000U &&
           backend->config.measured_supply_mv <= 3600U;
}

static bool append_text(char *destination, size_t capacity, size_t *length, const char *text) {
    const size_t text_length = text != NULL ? strlen(text) : 0U;

    if (destination == NULL || length == NULL || text == NULL || *length >= capacity ||
        text_length >= capacity - *length) {
        return false;
    }
    (void)memcpy(&destination[*length], text, text_length);
    *length += text_length;
    destination[*length] = '\0';
    return true;
}

static bool make_target_path(const char *path, size_t path_capacity, char *destination,
                             size_t destination_capacity, companion_s3_storage_kind_t *kind) {
    size_t length = 0U;

    if (kind == NULL || !companion_s3_storage_classify_path(path, path_capacity, kind) ||
        destination == NULL || destination_capacity == 0U) {
        return false;
    }
    destination[0] = '\0';
    return append_text(destination, destination_capacity, &length, COMPANION_S3_SD_BASE_PATH) &&
           append_text(destination, destination_capacity, &length, path);
}

static bool directory_ok(const char *path) {
    if (mkdir(path, 0775) == 0 || errno == EEXIST) {
        return true;
    }
    ESP_LOGE("s3_sd", "mkdir failed path=%s errno=%d", path != NULL ? path : "<null>", errno);
    return false;
}

static bool ensure_parent_directories(const char *path) {
    char parent[COMPANION_S3_SD_PATH_BYTES];
    char *cursor;
    char *last_separator;

    if (path == NULL || strlen(path) >= sizeof(parent)) {
        return false;
    }
    (void)strcpy(parent, path);
    last_separator = strrchr(parent, '/');
    if (last_separator == NULL || last_separator == parent) {
        return false;
    }
    *last_separator = '\0';
    /* The FAT VFS mount point is already the root directory. Calling mkdir
     * on it is rejected by the VFS (EINVAL), so only create descendants. */
    if (strncmp(parent, COMPANION_S3_SD_BASE_PATH, strlen(COMPANION_S3_SD_BASE_PATH)) != 0 ||
        parent[strlen(COMPANION_S3_SD_BASE_PATH)] != '/') {
        ESP_LOGE("s3_sd", "parent rejected path=%s", parent);
        return false;
    }
    cursor = parent + strlen(COMPANION_S3_SD_BASE_PATH);
    while (*cursor == '/') {
        ++cursor;
    }
    for (; *cursor != '\0'; ++cursor) {
        if (*cursor == '/') {
            *cursor = '\0';
            if (!directory_ok(parent)) {
                return false;
            }
            *cursor = '/';
        }
    }
    ESP_LOGI("s3_sd", "creating parent=%s", parent);
    return directory_ok(parent);
}

static bool close_pending(companion_s3_sd_storage_backend_t *backend) {
    if (backend != NULL && backend->pending_file != NULL) {
        const int result = fclose(backend->pending_file);
        backend->pending_file = NULL;
        return result == 0;
    }
    return true;
}

static bool make_backup_path(const char *target_path, char *backup_path, size_t capacity) {
    size_t length = 0U;

    backup_path[0] = '\0';
    return append_text(backup_path, capacity, &length, COMPANION_S3_SD_BASE_PATH "/.bak") &&
           append_text(backup_path, capacity, &length,
                       target_path + strlen(COMPANION_S3_SD_BASE_PATH));
}

static bool restore_replaced_file(const char *target_path) {
    char backup_path[COMPANION_S3_SD_PATH_BYTES];
    struct stat status;

    if (stat(target_path, &status) == 0) {
        return true;
    }
    if (errno != ENOENT || !make_backup_path(target_path, backup_path, sizeof(backup_path))) {
        return false;
    }
    /* A reset between the two renames leaves the previous committed file here.
     * Unverified .pending data is never promoted during recovery. */
    return rename(backup_path, target_path) == 0 || errno == ENOENT;
}

static bool unmount_card(companion_s3_sd_storage_backend_t *backend) {
    bool success = true;

    if (backend == NULL) {
        return false;
    }
    if (backend->mounted) {
        if (backend->card == NULL ||
            esp_vfs_fat_sdcard_unmount(COMPANION_S3_SD_BASE_PATH, backend->card) != ESP_OK) {
            return false;
        } else {
            backend->mounted = false;
            backend->card = NULL;
        }
    }
    if (backend->spi_bus_initialized && spi_bus_free(COMPANION_S3_SD_SPI_HOST) != ESP_OK) {
        success = false;
    } else if (backend->spi_bus_initialized) {
        backend->spi_bus_initialized = false;
    }
    return success && !backend->mounted && !backend->spi_bus_initialized;
}

static bool mount_card(companion_s3_sd_storage_backend_t *backend) {
    const spi_bus_config_t bus_config = {
        .mosi_io_num = COMPANION_S3_SD_MOSI_GPIO,
        .miso_io_num = COMPANION_S3_SD_MISO_GPIO,
        .sclk_io_num = COMPANION_S3_SD_SCK_GPIO,
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
        /* FATFS/SDSPI issues media I/O in 512-byte sectors. Reserving a 4 KiB
         * DMA transaction buffer wastes scarce internal-capability RAM after
         * Wi-Fi, ESP-SR and the HTTP server start; a sector-sized bound keeps
         * the same protocol semantics while preserving the DMA budget. */
        .max_transfer_sz = 512,
    };
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    const sdspi_device_config_t device_config = {
        .host_id = COMPANION_S3_SD_SPI_HOST,
        .gpio_cs = COMPANION_S3_SD_CS_GPIO,
        .gpio_cd = SDSPI_SLOT_NO_CD,
        .gpio_wp = SDSPI_SLOT_NO_WP,
        .gpio_int = SDSPI_SLOT_NO_INT,
        .gpio_wp_polarity = SDSPI_IO_ACTIVE_LOW,
    };
    const esp_vfs_fat_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 16U * 1024U,
        .disk_status_check_enable = true,
    };

    if (backend == NULL || !valid_verified_facts(backend) || backend->mounted) {
        return backend != NULL && backend->mounted;
    }
    host.slot = COMPANION_S3_SD_SPI_HOST;
    if (spi_bus_initialize(COMPANION_S3_SD_SPI_HOST, &bus_config, SPI_DMA_CH_AUTO) != ESP_OK) {
        return false;
    }
    backend->spi_bus_initialized = true;
    if (esp_vfs_fat_sdspi_mount(COMPANION_S3_SD_BASE_PATH, &host, &device_config, &mount_config,
                                &backend->card) != ESP_OK) {
        (void)spi_bus_free(COMPANION_S3_SD_SPI_HOST);
        backend->spi_bus_initialized = false;
        backend->card = NULL;
        return false;
    }
    backend->mounted = true;
    return true;
}

void companion_s3_sd_storage_backend_init(companion_s3_sd_storage_backend_t *backend,
                                          const companion_s3_sd_storage_backend_config_t *config) {
    if (backend == NULL) {
        return;
    }
    (void)memset(backend, 0, sizeof(*backend));
    if (config != NULL) {
        backend->config = *config;
    }
}

bool companion_s3_sd_storage_backend_set_verified_facts(companion_s3_sd_storage_backend_t *backend,
                                                        bool fat32_verified,
                                                        uint32_t measured_supply_mv) {
    if (backend == NULL || backend->mounted || backend->pending_file != NULL || !fat32_verified ||
        measured_supply_mv < 3000U || measured_supply_mv > 3600U) {
        return false;
    }
    backend->config.fat32_verified = true;
    backend->config.measured_supply_mv = measured_supply_mv;
    return true;
}

bool companion_s3_sd_storage_backend_read_mount_facts(void *context,
                                                      companion_s3_storage_mount_facts_t *facts) {
    companion_s3_sd_storage_backend_t *const backend = context;

    if (backend == NULL || facts == NULL || !valid_verified_facts(backend) ||
        !mount_card(backend)) {
        return false;
    }
    *facts = (companion_s3_storage_mount_facts_t){
        .card_identified = backend->card != NULL,
        .filesystem = COMPANION_S3_STORAGE_FILESYSTEM_FAT32,
        .spi_level = COMPANION_S3_STORAGE_SPI_LEVEL_3V3,
        .measured_supply_mv = backend->config.measured_supply_mv,
    };
    return facts->card_identified;
}

bool companion_s3_sd_storage_backend_begin_write(
    void *context, const char *path, size_t path_capacity,
    const companion_s3_storage_write_manifest_t *manifest) {
    companion_s3_sd_storage_backend_t *const backend = context;
    companion_s3_storage_kind_t kind;
    size_t pending_length;

    if (backend == NULL || manifest == NULL || !backend->mounted || backend->pending_file != NULL ||
        backend->pending_path[0] != '\0' ||
        !make_target_path(path, path_capacity, backend->final_path, sizeof(backend->final_path),
                          &kind)) {
        return false;
    }
    if (manifest->byte_count > companion_s3_storage_max_bytes(kind) ||
        !ensure_parent_directories(backend->final_path) ||
        !restore_replaced_file(backend->final_path)) {
        return false;
    }
    (void)memset(backend->pending_path, 0, sizeof(backend->pending_path));
    pending_length = 0U;
    if (!append_text(backend->pending_path, sizeof(backend->pending_path), &pending_length,
                     backend->final_path) ||
        !append_text(backend->pending_path, sizeof(backend->pending_path), &pending_length,
                     ".pending")) {
        return false;
    }
    backend->pending_file = fopen(backend->pending_path, "wb");
    if (backend->pending_file == NULL) {
        ESP_LOGE("s3_sd", "fopen pending failed path=%s errno=%d", backend->pending_path, errno);
        return false;
    }
    backend->expected_bytes = manifest->byte_count;
    backend->written_bytes = 0U;
    (void)memcpy(backend->expected_sha256, manifest->sha256, sizeof(backend->expected_sha256));
    return true;
}

bool companion_s3_sd_storage_backend_write_chunk(void *context, const uint8_t *data,
                                                 size_t length) {
    companion_s3_sd_storage_backend_t *const backend = context;

    if (backend == NULL || backend->pending_file == NULL || data == NULL || length == 0U ||
        backend->written_bytes > backend->expected_bytes ||
        length > (size_t)(backend->expected_bytes - backend->written_bytes)) {
        return false;
    }
    if (fwrite(data, 1U, length, backend->pending_file) != length) {
        return false;
    }
    backend->written_bytes += (uint32_t)length;
    return true;
}

bool companion_s3_sd_storage_backend_commit_write(
    void *context, companion_s3_storage_commit_evidence_t *evidence) {
    companion_s3_sd_storage_backend_t *const backend = context;
    FILE *file;
    uint8_t buffer[COMPANION_S3_SD_IO_BUFFER_BYTES];
    size_t read_count;
    uint32_t total = 0U;
    uint8_t digest[COMPANION_S3_STORAGE_SHA256_BYTES];
    char backup_path[COMPANION_S3_SD_PATH_BYTES];
    mbedtls_sha256_context sha;
    int read_error;
    int close_result;

    if (backend == NULL || evidence == NULL || backend->pending_file == NULL ||
        backend->written_bytes != backend->expected_bytes) {
        return false;
    }
    if (fflush(backend->pending_file) != 0) {
        ESP_LOGE("s3_sd", "fflush failed errno=%d", errno);
        close_pending(backend);
        return false;
    }
    if (fsync(fileno(backend->pending_file)) != 0) {
        ESP_LOGE("s3_sd", "fsync failed errno=%d", errno);
        close_pending(backend);
        return false;
    }
    if (!close_pending(backend)) {
        ESP_LOGE("s3_sd", "close pending failed errno=%d", errno);
        return false;
    }
    file = fopen(backend->pending_path, "rb");
    if (file == NULL) {
        ESP_LOGE("s3_sd", "reopen pending failed path=%s errno=%d", backend->pending_path, errno);
        return false;
    }
    mbedtls_sha256_init(&sha);
    if (mbedtls_sha256_starts(&sha, 0) != 0) {
        ESP_LOGE("s3_sd", "sha start failed");
        (void)fclose(file);
        mbedtls_sha256_free(&sha);
        return false;
    }
    while ((read_count = fread(buffer, 1U, sizeof(buffer), file)) > 0U) {
        if (mbedtls_sha256_update(&sha, buffer, read_count) != 0 ||
            total > UINT32_MAX - (uint32_t)read_count) {
            ESP_LOGE("s3_sd", "sha update/read failed total=%u errno=%d", (unsigned)total, errno);
            (void)fclose(file);
            mbedtls_sha256_free(&sha);
            return false;
        }
        total += (uint32_t)read_count;
    }
    read_error = ferror(file);
    close_result = fclose(file);
    if (read_error != 0 || close_result != 0 || mbedtls_sha256_finish(&sha, digest) != 0) {
        ESP_LOGE("s3_sd", "read/close/sha finish failed total=%u errno=%d", (unsigned)total, errno);
        mbedtls_sha256_free(&sha);
        return false;
    }
    mbedtls_sha256_free(&sha);
    *evidence = (companion_s3_storage_commit_evidence_t){
        .written_byte_count = total,
        .hash_valid = total == backend->expected_bytes &&
                      memcmp(digest, backend->expected_sha256, sizeof(digest)) == 0,
    };
    (void)memcpy(evidence->sha256, digest, sizeof(evidence->sha256));
    if (!evidence->hash_valid) {
        ESP_LOGE("s3_sd", "hash mismatch total=%u expected=%u", (unsigned)total,
                 (unsigned)backend->expected_bytes);
        return true;
    }
    if (!restore_replaced_file(backend->final_path) ||
        !make_backup_path(backend->final_path, backup_path, sizeof(backup_path)) ||
        !ensure_parent_directories(backup_path)) {
        return false;
    }
    if (remove(backup_path) != 0 && errno != ENOENT) {
        ESP_LOGE("s3_sd", "remove previous backup failed path=%s errno=%d", backup_path, errno);
        return false;
    }
    if (rename(backend->final_path, backup_path) != 0 && errno != ENOENT) {
        ESP_LOGE("s3_sd", "preserve existing target failed path=%s errno=%d", backend->final_path,
                 errno);
        return false;
    }
    if (rename(backend->pending_path, backend->final_path) != 0) {
        ESP_LOGE("s3_sd", "rename failed from=%s to=%s errno=%d", backend->pending_path,
                 backend->final_path, errno);
        (void)restore_replaced_file(backend->final_path);
        return false;
    }
    if (remove(backup_path) != 0 && errno != ENOENT) {
        ESP_LOGW("s3_sd", "committed target retained with previous backup path=%s errno=%d",
                 backup_path, errno);
    }
    (void)memset(backend->pending_path, 0, sizeof(backend->pending_path));
    (void)memset(backend->final_path, 0, sizeof(backend->final_path));
    backend->expected_bytes = 0U;
    backend->written_bytes = 0U;
    return true;
}

bool companion_s3_sd_storage_backend_abort_write(void *context) {
    companion_s3_sd_storage_backend_t *const backend = context;
    bool closed;
    int result;

    if (backend == NULL || backend->pending_path[0] == '\0') {
        return false;
    }
    closed = close_pending(backend);
    if (backend->final_path[0] != '\0' && !restore_replaced_file(backend->final_path)) {
        return false;
    }
    result = remove(backend->pending_path);
    if (result != 0 && errno != ENOENT) {
        return false;
    }
    (void)memset(backend->pending_path, 0, sizeof(backend->pending_path));
    return closed;
}

bool companion_s3_sd_storage_backend_recover(void *context) {
    companion_s3_sd_storage_backend_t *const backend = context;
    bool closed;

    if (backend == NULL) {
        return false;
    }
    closed = close_pending(backend);
    if (backend->pending_path[0] != '\0' &&
        (!mount_card(backend) ||
         (backend->final_path[0] != '\0' && !restore_replaced_file(backend->final_path)) ||
         (remove(backend->pending_path) != 0 && errno != ENOENT))) {
        return false;
    }
    if (!unmount_card(backend)) {
        return false;
    }
    (void)memset(backend->pending_path, 0, sizeof(backend->pending_path));
    (void)memset(backend->final_path, 0, sizeof(backend->final_path));
    backend->expected_bytes = 0U;
    backend->written_bytes = 0U;
    return closed;
}

bool companion_s3_sd_storage_backend_read_committed(void *context, const char *path,
                                                    size_t path_capacity, uint8_t *buffer,
                                                    size_t buffer_capacity, size_t *bytes_read) {
    companion_s3_sd_storage_backend_t *const backend = context;
    companion_s3_storage_kind_t kind;
    char target_path[COMPANION_S3_SD_PATH_BYTES];
    FILE *file;
    size_t total = 0U;
    size_t count;
    int read_error;
    int read_errno;
    int close_result;

    if (backend == NULL || !backend->mounted || buffer == NULL || buffer_capacity == 0U ||
        bytes_read == NULL ||
        !make_target_path(path, path_capacity, target_path, sizeof(target_path), &kind) ||
        !restore_replaced_file(target_path)) {
        return false;
    }
    (void)kind;
    file = fopen(target_path, "rb");
    if (file == NULL) {
        ESP_LOGW("s3_sd", "open read failed path=%s errno=%d", target_path, errno);
        return false;
    }
    while ((count = fread(&buffer[total], 1U, buffer_capacity - total, file)) > 0U) {
        total += count;
        if (total == buffer_capacity) {
            int extra = fgetc(file);
            if (extra != EOF) {
                (void)fclose(file);
                ESP_LOGW("s3_sd", "read exceeds capacity path=%s capacity=%u", target_path,
                         (unsigned)buffer_capacity);
                return false;
            }
            break;
        }
    }
    read_error = ferror(file);
    read_errno = errno;
    close_result = fclose(file);
    if (read_error != 0 || close_result != 0) {
        ESP_LOGW("s3_sd", "read failed path=%s bytes=%u read_error=%d read_errno=%d close=%d",
                 target_path, (unsigned)total, read_error, read_errno, close_result);
        return false;
    }
    *bytes_read = total;
    return true;
}

bool companion_s3_sd_storage_backend_hash_committed(
    void *context, const char *path, size_t path_capacity, uint32_t max_bytes,
    uint8_t digest[COMPANION_S3_STORAGE_SHA256_BYTES], uint32_t *bytes_read) {
    companion_s3_sd_storage_backend_t *const backend = context;
    companion_s3_storage_kind_t kind;
    char target_path[COMPANION_S3_SD_PATH_BYTES];
    uint8_t buffer[COMPANION_S3_SD_IO_BUFFER_BYTES];
    FILE *file;
    size_t count;
    uint32_t total = 0U;
    mbedtls_sha256_context sha;
    int read_error;
    int close_result;

    if (backend == NULL || !backend->mounted || max_bytes == 0U || digest == NULL ||
        bytes_read == NULL ||
        !make_target_path(path, path_capacity, target_path, sizeof(target_path), &kind) ||
        !restore_replaced_file(target_path)) {
        return false;
    }
    (void)kind;
    file = fopen(target_path, "rb");
    if (file == NULL) {
        return false;
    }
    mbedtls_sha256_init(&sha);
    if (mbedtls_sha256_starts(&sha, 0) != 0) {
        (void)fclose(file);
        mbedtls_sha256_free(&sha);
        return false;
    }
    while ((count = fread(buffer, 1U, sizeof(buffer), file)) > 0U) {
        if (count > (size_t)(max_bytes - total) ||
            mbedtls_sha256_update(&sha, buffer, count) != 0) {
            (void)fclose(file);
            mbedtls_sha256_free(&sha);
            return false;
        }
        total += (uint32_t)count;
    }
    read_error = ferror(file);
    close_result = fclose(file);
    if (read_error != 0 || close_result != 0 || mbedtls_sha256_finish(&sha, digest) != 0) {
        mbedtls_sha256_free(&sha);
        return false;
    }
    mbedtls_sha256_free(&sha);
    *bytes_read = total;
    return true;
}
