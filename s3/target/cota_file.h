#ifndef COMPANION_COTA_FILE_H
#define COMPANION_COTA_FILE_H

#include "cota_crypto.h"
#include "mbedtls/sha256.h"
#include <stdio.h>

#define COMPANION_COTA_UPLOAD_CHUNK_BYTES 4096U
#define COMPANION_COTA_FILE_HASH_STEP_BYTES 65536U

typedef struct {
    uint8_t sha256[32];
    uint32_t bytes;
} companion_cota_file_id_t;

typedef enum {
    COMPANION_COTA_FILE_OK = 0,
    COMPANION_COTA_FILE_INVALID,
    COMPANION_COTA_FILE_IO,
    COMPANION_COTA_FILE_CONFLICT,
    COMPANION_COTA_FILE_HASH_MISMATCH,
    COMPANION_COTA_FILE_BUSY
} companion_cota_file_result_t;

typedef struct {
    uint32_t received_bytes, checked_bytes;
    bool received, checking;
} companion_cota_file_status_t;

typedef struct companion_cota_file_store {
    char root[80];
    companion_cota_file_id_t checking_id;
    mbedtls_sha256_context sha;
    uint32_t checked_bytes;
    bool checking;
} companion_cota_file_store_t;

typedef struct {
    FILE *file;
    uint32_t bytes;
} companion_cota_file_reader_t;

/* One serialized task owner, no ISR use. Root is a trusted, already-mounted
 * SD base path. This module never mounts or formats storage. It owns only
 * ota/staging/<digest>.part and .cota; other writers must not access them.
 * A completed package is immutable through this API, but is NOT authorized
 * for installation until the COTA verifier and joint coordinator admit it. */
bool companion_cota_file_init(companion_cota_file_store_t *store, const char *root);
void companion_cota_file_reset_check(companion_cota_file_store_t *store);
bool companion_cota_file_id_parse(const char *hex, uint32_t bytes, companion_cota_file_id_t *id);
companion_cota_file_result_t companion_cota_file_status(companion_cota_file_store_t *store,
                                                        const companion_cota_file_id_t *id,
                                                        companion_cota_file_status_t *status);
companion_cota_file_result_t companion_cota_file_write(companion_cota_file_store_t *store,
                                                       const companion_cota_file_id_t *id,
                                                       uint32_t offset, const uint8_t *data,
                                                       size_t bytes,
                                                       companion_cota_file_status_t *status);
/* Each call hashes at most HASH_STEP_BYTES. Repeat until status.received;
 * disconnect/reset leaves a resumable partial file and restarts hash checking. */
companion_cota_file_result_t companion_cota_file_finish(companion_cota_file_store_t *store,
                                                        const companion_cota_file_id_t *id,
                                                        companion_cota_file_status_t *status);
/* Explicitly abandon only an incomplete upload; never removes a .cota file. */
companion_cota_file_result_t companion_cota_file_discard(companion_cota_file_store_t *store,
                                                         const companion_cota_file_id_t *id);
bool companion_cota_file_reader_open(companion_cota_file_store_t *store,
                                     const companion_cota_file_id_t *id,
                                     companion_cota_file_reader_t *reader);
bool companion_cota_file_read(void *context, uint32_t offset, uint8_t *out, size_t bytes);
void companion_cota_file_reader_close(companion_cota_file_reader_t *reader);

#endif
