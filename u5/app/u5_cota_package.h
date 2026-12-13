#ifndef COMPANION_U5_COTA_PACKAGE_H
#define COMPANION_U5_COTA_PACKAGE_H

#include "u5_cota_crypto.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tinycrypt/sha256.h>

#define COMPANION_U5_COTA_HEADER_BYTES 32U
#define COMPANION_U5_COTA_DATA_OFFSET 8192U
#define COMPANION_U5_COTA_MAX_ENVELOPE_BYTES 4096U
#define COMPANION_U5_COTA_MAX_U5_IMAGE_BYTES (832UL * 1024UL)
#define COMPANION_U5_COTA_MAX_S3_IMAGE_BYTES (5UL * 1024UL * 1024UL)

typedef struct {
    uint8_t id[32];
    uint8_t id_bytes;
    uint8_t public_key[COMPANION_U5_COTA_PUBLIC_KEY_BYTES];
    bool enabled;
} companion_u5_cota_key_t;

typedef struct {
    char environment[12];
    char channel[12];
    char hardware[2][65];
    char current_version[2][65];
    uint32_t rollback_floor[2];
    companion_u5_cota_key_t keys[2];
} companion_u5_cota_policy_t;

typedef struct {
    char hardware[65];
    char from_version[65];
    char to_version[65];
    uint32_t security_counter;
    uint32_t offset;
    uint32_t bytes;
    uint8_t sha256[COMPANION_U5_COTA_HASH_BYTES];
} companion_u5_cota_image_t;

typedef struct {
    char release_id[65];
    char environment[12];
    char channel[12];
    companion_u5_cota_image_t images[2];
    uint8_t manifest_sha256[COMPANION_U5_COTA_HASH_BYTES];
} companion_u5_cota_manifest_t;

/* Caller-owned scratch. Keep this object out of a small network task stack. */
typedef struct {
    uint8_t envelope[COMPANION_U5_COTA_MAX_ENVELOPE_BYTES];
    uint8_t payload[COMPANION_U5_COTA_MAX_ENVELOPE_BYTES];
    uint8_t sig_structure[4200];
    uint8_t hash_scratch[512];
} companion_u5_cota_workspace_t;

typedef enum {
    COMPANION_U5_COTA_OK = 0,
    COMPANION_U5_COTA_INVALID_INPUT,
    COMPANION_U5_COTA_READ_FAILED,
    COMPANION_U5_COTA_BAD_HEADER,
    COMPANION_U5_COTA_BAD_CBOR,
    COMPANION_U5_COTA_KEY_REJECTED,
    COMPANION_U5_COTA_SIGNATURE_REJECTED,
    COMPANION_U5_COTA_POLICY_REJECTED,
    COMPANION_U5_COTA_IMAGE_REJECTED,
    COMPANION_U5_COTA_SOURCE_VERSION_MISMATCH
} companion_u5_cota_result_t;

/*
 * Verify one immutable staged package without writing Flash or persistent
 * state. The output manifest is changed only after every check succeeds.
 * MCUboot/ESP image signatures and installation admission are separate gates.
 */
companion_u5_cota_result_t
companion_u5_cota_package_verify(companion_u5_cota_read_fn read, void *context,
                                 uint32_t package_bytes, const companion_u5_cota_policy_t *policy,
                                 companion_u5_cota_workspace_t *workspace,
                                 companion_u5_cota_manifest_t *manifest);

typedef struct {
    companion_u5_cota_workspace_t *workspace;
    const companion_u5_cota_policy_t *policy;
    companion_u5_cota_manifest_t candidate;
    struct tc_sha256_state_struct outer, images[2];
    uint8_t header[32], expected[32];
    uint32_t bytes, consumed, envelope_bytes;
    companion_u5_cota_result_t result;
    bool active, metadata_verified, complete;
} companion_u5_cota_stream_t;

/* Single owner; storage must initially be zero. Policy/workspace stay immutable
 * and exclusively owned until finish/abort. No alias/reentry. The caller feeds
 * exactly sequential chunks of 1..512 bytes from the bound reader. Each feed
 * hashes/inspects at most 512 bytes, with one additional bounded metadata/ES256
 * operation when the envelope becomes complete. ES256 WCET is NOT proven by
 * this byte budget and must be measured before binding to a realtime task.
 * No UART waits, heap, Flash, admission or boot-image signature approval.
 * On failure discard the entire stream; no partially trusted manifest escapes.
 * Initialization cannot replace active/complete state; abort explicitly first. */
bool companion_u5_cota_stream_init(companion_u5_cota_stream_t *, uint32_t bytes,
                                   const uint8_t expected[32], const companion_u5_cota_policy_t *,
                                   companion_u5_cota_workspace_t *);
bool companion_u5_cota_stream_feed(companion_u5_cota_stream_t *, uint32_t offset,
                                   const uint8_t *data, size_t length);
bool companion_u5_cota_stream_take(companion_u5_cota_stream_t *, companion_u5_cota_manifest_t *);
void companion_u5_cota_stream_abort(companion_u5_cota_stream_t *);

#endif
