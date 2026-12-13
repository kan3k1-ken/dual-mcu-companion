#ifndef COMPANION_S3_ADMINISTRATOR_PAIRING_H
#define COMPANION_S3_ADMINISTRATOR_PAIRING_H

#include "session_bootstrap.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_DIGITS (8U)
#define COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY                                           \
    (COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_DIGITS + 1U)
#define COMPANION_S3_ADMINISTRATOR_PAIRING_TTL_MS (600000U)
#define COMPANION_S3_ADMINISTRATOR_PAIRING_MAX_FAILURES (5U)
#define COMPANION_S3_ADMINISTRATOR_PAIRING_ENTROPY_ATTEMPTS (4U)

typedef uint32_t (*companion_s3_administrator_pairing_entropy_fn)(void *context);
typedef bool (*companion_s3_administrator_pairing_next_session_id_fn)(void *context,
                                                                      uint32_t *session_id);

typedef struct {
    void *context;
    companion_s3_administrator_pairing_entropy_fn read_entropy;
    companion_s3_administrator_pairing_next_session_id_fn next_session_id;
} companion_s3_administrator_pairing_config_t;

typedef struct {
    companion_s3_administrator_pairing_config_t config;
    char code[COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY];
    uint32_t started_ms;
    uint8_t failed_attempts;
    bool active;
    bool initialized;
} companion_s3_administrator_pairing_t;

/* Initializes a physical-presence pairing boundary. Both callbacks must be
 * target-owned; LAN/PWA input must never supply entropy or a session ID. */
bool companion_s3_administrator_pairing_init(
    companion_s3_administrator_pairing_t *pairing,
    const companion_s3_administrator_pairing_config_t *config);

/* Starts or reads the current short-lived pairing window. The caller may show
 * the returned code only on a physical local channel and must clear its copy. */
bool companion_s3_administrator_pairing_begin(companion_s3_administrator_pairing_t *pairing,
                                              uint32_t now_ms, char *code, size_t code_capacity,
                                              bool *generated);

/* Issues an administrator-only grant after exact constant-work proof matching.
 * Wrong, expired or locked proofs clear the grant and fail closed. */
bool companion_s3_administrator_pairing_issue(companion_s3_administrator_pairing_t *pairing,
                                              const char *proof, size_t proof_length,
                                              uint32_t now_ms, companion_s3_session_grant_t *grant);

#endif
