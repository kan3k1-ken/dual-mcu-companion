#include "cota_file.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define file_sync(file) _commit(_fileno(file))
#define make_directory(path) _mkdir(path)
#define file_open(path) _open(path, _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY, _S_IREAD | _S_IWRITE)
#define file_stream(fd) _fdopen(fd, "wb+")
#define file_close(fd) _close(fd)
#else
#include <unistd.h>
#define file_sync(file) fsync(fileno(file))
#define make_directory(path) mkdir(path, 0775)
#define file_open(path) open(path, O_CREAT | O_EXCL | O_RDWR, 0664)
#define file_stream(fd) fdopen(fd, "wb+")
#define file_close(fd) close(fd)
#endif

enum { PATH_BYTES = 176, HEADER_BYTES = 32 };

static bool valid_id(const companion_cota_file_id_t *id) {
    return id != NULL && id->bytes > 8192U && id->bytes <= COMPANION_COTA_MAX_PACKAGE_BYTES;
}

static bool same_id(const companion_cota_file_id_t *a, const companion_cota_file_id_t *b) {
    return a->bytes == b->bytes && memcmp(a->sha256, b->sha256, sizeof(a->sha256)) == 0;
}

bool companion_cota_file_id_parse(const char *hex, uint32_t bytes, companion_cota_file_id_t *id) {
    if (hex == NULL || id == NULL || strlen(hex) != 64U) {
        return false;
    }
    companion_cota_file_id_t parsed = {.bytes = bytes};
    for (size_t i = 0U; i < 64U; ++i) {
        const char ch = hex[i];
        unsigned value;
        if (ch >= '0' && ch <= '9') {
            value = (unsigned)(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            value = (unsigned)(ch - 'a') + 10U;
        } else if (ch >= 'A' && ch <= 'F') {
            value = (unsigned)(ch - 'A') + 10U;
        } else {
            return false;
        }
        parsed.sha256[i / 2U] = (uint8_t)((unsigned)parsed.sha256[i / 2U] * 16U + value);
    }
    if (!valid_id(&parsed)) {
        return false;
    }
    *id = parsed;
    return true;
}

bool companion_cota_file_init(companion_cota_file_store_t *store, const char *root) {
    if (store == NULL || root == NULL || root[0] == '\0' || strlen(root) >= sizeof(store->root)) {
        return false;
    }
    memset(store, 0, sizeof(*store));
    memcpy(store->root, root, strlen(root) + 1U);
    mbedtls_sha256_init(&store->sha);
    return true;
}

void companion_cota_file_reset_check(companion_cota_file_store_t *store) {
    if (store != NULL) {
        mbedtls_sha256_free(&store->sha);
        mbedtls_sha256_init(&store->sha);
        store->checking = false;
        store->checked_bytes = 0U;
    }
}

static bool paths(const companion_cota_file_store_t *store, const companion_cota_file_id_t *id,
                  char partial[PATH_BYTES], char complete[PATH_BYTES]) {
    static const char digits[] = "0123456789abcdef";
    if (store == NULL || store->root[0] == '\0' || !valid_id(id)) {
        return false;
    }
    char hex[65];
    for (size_t i = 0U; i < sizeof(id->sha256); ++i) {
        hex[i * 2U] = digits[id->sha256[i] >> 4U];
        hex[i * 2U + 1U] = digits[id->sha256[i] & 15U];
    }
    hex[64] = '\0';
    const int a = snprintf(partial, PATH_BYTES, "%s/ota/staging/%s.part", store->root, hex);
    const int b = snprintf(complete, PATH_BYTES, "%s/ota/staging/%s.cota", store->root, hex);
    return a > 0 && a < PATH_BYTES && b > 0 && b < PATH_BYTES;
}

static bool directory_exists(const char *path) {
    struct stat info;
    return stat(path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFDIR;
}

static bool prepare_directory(const companion_cota_file_store_t *store) {
    char path[PATH_BYTES];
    if (!directory_exists(store->root)) {
        return false;
    }
    const char *const suffixes[] = {"/ota", "/ota/staging"};
    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
        const int n = snprintf(path, sizeof(path), "%s%s", store->root, suffixes[i]);
        if (n <= 0 || (size_t)n >= sizeof(path) || (make_directory(path) != 0 && errno != EEXIST) ||
            !directory_exists(path)) {
            return false;
        }
    }
    return true;
}

static companion_cota_file_result_t file_size(const char *path, uint32_t *bytes, bool *exists) {
    struct stat info;
    *exists = false;
    *bytes = 0U;
    if (stat(path, &info) != 0) {
        return errno == ENOENT ? COMPANION_COTA_FILE_OK : COMPANION_COTA_FILE_IO;
    }
    if ((info.st_mode & S_IFMT) != S_IFREG || info.st_size < 0 ||
        (uint64_t)info.st_size > COMPANION_COTA_MAX_PACKAGE_BYTES) {
        return COMPANION_COTA_FILE_CONFLICT;
    }
    *exists = true;
    *bytes = (uint32_t)info.st_size;
    return COMPANION_COTA_FILE_OK;
}

static bool header_matches(const uint8_t header[HEADER_BYTES], uint32_t bytes) {
    const uint32_t total = (uint32_t)header[8] | ((uint32_t)header[9] << 8U) |
                           ((uint32_t)header[10] << 16U) | ((uint32_t)header[11] << 24U);
    return memcmp(header, "COTA\x01\x00\x20\x00", 8U) == 0 && total == bytes;
}

static bool file_header_matches(const char *path, uint32_t bytes) {
    uint8_t header[HEADER_BYTES];
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    const bool ok =
        fread(header, 1, sizeof(header), file) == sizeof(header) && header_matches(header, bytes);
    const int closed = fclose(file);
    return ok && closed == 0;
}

companion_cota_file_result_t companion_cota_file_status(companion_cota_file_store_t *store,
                                                        const companion_cota_file_id_t *id,
                                                        companion_cota_file_status_t *status) {
    char partial[PATH_BYTES], complete[PATH_BYTES];
    if (status == NULL || !paths(store, id, partial, complete)) {
        return COMPANION_COTA_FILE_INVALID;
    }
    *status = (companion_cota_file_status_t){0};
    if (!directory_exists(store->root)) {
        return COMPANION_COTA_FILE_IO;
    }
    bool exists;
    uint32_t bytes;
    companion_cota_file_result_t result = file_size(complete, &bytes, &exists);
    if (result != COMPANION_COTA_FILE_OK) {
        return result;
    }
    if (exists) {
        if (bytes != id->bytes || !file_header_matches(complete, id->bytes)) {
            return COMPANION_COTA_FILE_CONFLICT;
        }
        *status = (companion_cota_file_status_t){.received_bytes = bytes, .received = true};
        return COMPANION_COTA_FILE_OK;
    }
    result = file_size(partial, &bytes, &exists);
    if (result != COMPANION_COTA_FILE_OK) {
        return result;
    }
    status->received_bytes = bytes;
    if (exists &&
        (bytes > id->bytes ||
         (bytes > 0U && (bytes < HEADER_BYTES || !file_header_matches(partial, id->bytes))))) {
        return COMPANION_COTA_FILE_CONFLICT;
    }
    if (store->checking && same_id(id, &store->checking_id)) {
        status->checking = true;
        status->checked_bytes = store->checked_bytes;
    }
    return COMPANION_COTA_FILE_OK;
}

static bool range_matches(FILE *file, uint32_t offset, const uint8_t *data, size_t bytes) {
    uint8_t buffer[512];
    if (fseek(file, (long)offset, SEEK_SET) != 0) {
        return false;
    }
    size_t done = 0U;
    while (done < bytes) {
        const size_t count = bytes - done < sizeof(buffer) ? bytes - done : sizeof(buffer);
        if (fread(buffer, 1, count, file) != count || memcmp(buffer, data + done, count) != 0) {
            return false;
        }
        done += count;
    }
    return true;
}

companion_cota_file_result_t companion_cota_file_write(companion_cota_file_store_t *store,
                                                       const companion_cota_file_id_t *id,
                                                       uint32_t offset, const uint8_t *data,
                                                       size_t bytes,
                                                       companion_cota_file_status_t *status) {
    char partial[PATH_BYTES], complete[PATH_BYTES];
    if (!paths(store, id, partial, complete) || data == NULL || bytes == 0U ||
        bytes > COMPANION_COTA_UPLOAD_CHUNK_BYTES || offset > id->bytes ||
        bytes > id->bytes - offset) {
        return COMPANION_COTA_FILE_INVALID;
    }
    companion_cota_file_result_t result = companion_cota_file_status(store, id, status);
    if (result != COMPANION_COTA_FILE_OK) {
        return result;
    }
    if (offset > status->received_bytes ||
        (offset < status->received_bytes && bytes > status->received_bytes - offset)) {
        return COMPANION_COTA_FILE_CONFLICT;
    }
    if (offset < status->received_bytes) {
        FILE *file = fopen(status->received ? complete : partial, "rb");
        if (file == NULL) {
            return COMPANION_COTA_FILE_IO;
        }
        const bool equal = range_matches(file, offset, data, bytes);
        const int closed = fclose(file);
        return closed != 0 ? COMPANION_COTA_FILE_IO
                           : (equal ? COMPANION_COTA_FILE_OK : COMPANION_COTA_FILE_CONFLICT);
    }
    if (status->received || store->checking) {
        return COMPANION_COTA_FILE_BUSY;
    }
    if (offset == 0U && (bytes < HEADER_BYTES || !header_matches(data, id->bytes))) {
        return COMPANION_COTA_FILE_INVALID;
    }
    if (!prepare_directory(store)) {
        return COMPANION_COTA_FILE_IO;
    }
    FILE *file = fopen(partial, "rb+");
    if (file == NULL && errno == ENOENT && offset == 0U) {
        const int fd = file_open(partial);
        if (fd >= 0) {
            file = file_stream(fd);
            if (file == NULL) {
                (void)file_close(fd);
            }
        }
    }
    if (file == NULL) {
        return COMPANION_COTA_FILE_IO;
    }
    const bool ok = fseek(file, (long)offset, SEEK_SET) == 0 &&
                    fwrite(data, 1, bytes, file) == bytes && fflush(file) == 0 &&
                    file_sync(file) == 0;
    const int closed = fclose(file);
    if (!ok || closed != 0) {
        companion_cota_file_reset_check(store);
        return COMPANION_COTA_FILE_IO;
    }
    return companion_cota_file_status(store, id, status);
}

companion_cota_file_result_t companion_cota_file_finish(companion_cota_file_store_t *store,
                                                        const companion_cota_file_id_t *id,
                                                        companion_cota_file_status_t *status) {
    char partial[PATH_BYTES], complete[PATH_BYTES];
    if (!paths(store, id, partial, complete)) {
        return COMPANION_COTA_FILE_INVALID;
    }
    companion_cota_file_result_t result = companion_cota_file_status(store, id, status);
    if (result != COMPANION_COTA_FILE_OK || status->received) {
        return result;
    }
    if (status->received_bytes != id->bytes) {
        return COMPANION_COTA_FILE_CONFLICT;
    }
    if (store->checking && !same_id(&store->checking_id, id)) {
        return COMPANION_COTA_FILE_BUSY;
    }
    if (!store->checking) {
        if (mbedtls_sha256_starts(&store->sha, 0) != 0) {
            return COMPANION_COTA_FILE_IO;
        }
        store->checking = true;
        store->checking_id = *id;
        store->checked_bytes = 0U;
    }
    /* A previous request may have failed after fwrite/fflush but before sync.
     * Sync again before a fresh hash pass can publish a completed package. */
    FILE *file = fopen(partial, store->checked_bytes == 0U ? "rb+" : "rb");
    bool ok = file != NULL && (store->checked_bytes != 0U || file_sync(file) == 0) &&
              fseek(file, (long)store->checked_bytes, SEEK_SET) == 0;
    uint8_t buffer[512];
    uint32_t step = 0U;
    while (ok && store->checked_bytes < id->bytes && step < COMPANION_COTA_FILE_HASH_STEP_BYTES) {
        const uint32_t left = id->bytes - store->checked_bytes;
        const size_t count = left < sizeof(buffer) ? left : sizeof(buffer);
        ok = fread(buffer, 1, count, file) == count &&
             mbedtls_sha256_update(&store->sha, buffer, count) == 0;
        if (ok) {
            store->checked_bytes += (uint32_t)count;
            step += (uint32_t)count;
        }
    }
    if (file != NULL && fclose(file) != 0) {
        ok = false;
    }
    if (!ok) {
        companion_cota_file_reset_check(store);
        return COMPANION_COTA_FILE_IO;
    }
    if (store->checked_bytes < id->bytes) {
        return companion_cota_file_status(store, id, status);
    }
    uint8_t digest[32];
    ok = mbedtls_sha256_finish(&store->sha, digest) == 0;
    companion_cota_file_reset_check(store);
    if (!ok) {
        return COMPANION_COTA_FILE_IO;
    }
    if (memcmp(digest, id->sha256, sizeof(digest)) != 0) {
        return COMPANION_COTA_FILE_HASH_MISMATCH;
    }
    /* Single owner; no API can replace/delete completed files. Check again
     * before rename so a conflicting destination is never intentionally replaced. */
    bool exists;
    uint32_t final_bytes;
    result = file_size(complete, &final_bytes, &exists);
    if (result != COMPANION_COTA_FILE_OK || exists) {
        return result != COMPANION_COTA_FILE_OK ? result : COMPANION_COTA_FILE_CONFLICT;
    }
    if (rename(partial, complete) != 0) {
        return COMPANION_COTA_FILE_IO;
    }
    return companion_cota_file_status(store, id, status);
}

companion_cota_file_result_t companion_cota_file_discard(companion_cota_file_store_t *store,
                                                         const companion_cota_file_id_t *id) {
    char partial[PATH_BYTES], complete[PATH_BYTES];
    if (!paths(store, id, partial, complete)) {
        return COMPANION_COTA_FILE_INVALID;
    }
    if (store->checking && same_id(id, &store->checking_id)) {
        companion_cota_file_reset_check(store);
    }
    return remove(partial) == 0 || errno == ENOENT ? COMPANION_COTA_FILE_OK
                                                   : COMPANION_COTA_FILE_IO;
}

bool companion_cota_file_reader_open(companion_cota_file_store_t *store,
                                     const companion_cota_file_id_t *id,
                                     companion_cota_file_reader_t *reader) {
    char partial[PATH_BYTES], complete[PATH_BYTES];
    companion_cota_file_status_t status;
    if (reader == NULL || reader->file != NULL || !paths(store, id, partial, complete) ||
        companion_cota_file_status(store, id, &status) != COMPANION_COTA_FILE_OK ||
        !status.received) {
        return false;
    }
    reader->file = fopen(complete, "rb");
    reader->bytes = reader->file != NULL ? id->bytes : 0U;
    return reader->file != NULL;
}

bool companion_cota_file_read(void *context, uint32_t offset, uint8_t *out, size_t bytes) {
    companion_cota_file_reader_t *reader = context;
    return reader != NULL && reader->file != NULL && out != NULL && bytes > 0U &&
           offset <= reader->bytes && bytes <= reader->bytes - offset &&
           fseek(reader->file, (long)offset, SEEK_SET) == 0 &&
           fread(out, 1, bytes, reader->file) == bytes;
}

void companion_cota_file_reader_close(companion_cota_file_reader_t *reader) {
    if (reader != NULL) {
        if (reader->file != NULL) {
            (void)fclose(reader->file);
        }
        *reader = (companion_cota_file_reader_t){0};
    }
}
