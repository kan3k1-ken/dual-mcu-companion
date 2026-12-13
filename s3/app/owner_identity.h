#ifndef COMPANION_S3_OWNER_IDENTITY_H
#define COMPANION_S3_OWNER_IDENTITY_H

#include "administrator_pairing.h"
#include "uart_protocol.h"

#define COMPANION_S3_OWNER_RECORD_VERSION 1U
#define COMPANION_S3_OWNER_PIN_DIGITS 4U
#define COMPANION_S3_OWNER_SALT_BYTES 16U
#define COMPANION_S3_OWNER_VERIFIER_BYTES 32U
#define COMPANION_S3_OWNER_PIN_ITERATIONS 10000U
#define COMPANION_S3_OWNER_RETRY_MS 2000U
#define COMPANION_S3_OWNER_LOGIN_BACKOFF_MS 60000U

typedef enum {
    COMPANION_S3_OWNER_EMPTY = 0,
    COMPANION_S3_OWNER_PENDING = 1,
    COMPANION_S3_OWNER_ACTIVE = 2,
    COMPANION_S3_OWNER_STORAGE_FAULT = 3
} companion_s3_owner_state_t;

typedef struct {
    uint32_t version;
    uint32_t sequence;
    uint8_t state;
    uint8_t name_length;
    uint8_t reserved[2];
    uint8_t identity_key[32];
    uint8_t name[COMPANION_UART_OWNER_PROVISION_NAME_BYTES];
    uint8_t salt[COMPANION_S3_OWNER_SALT_BYTES];
    uint8_t verifier[COMPANION_S3_OWNER_VERIFIER_BYTES];
} companion_s3_owner_record_t;

typedef enum {
    COMPANION_S3_OWNER_LOAD_EMPTY = 0,
    COMPANION_S3_OWNER_LOAD_OK,
    COMPANION_S3_OWNER_LOAD_ERROR
} companion_s3_owner_load_result_t;

typedef struct {
    void *context;
    companion_s3_owner_load_result_t (*load)(void *context, companion_s3_owner_record_t *record);
    /* Atomic replacement, commit and readback are owned by the backend. */
    bool (*save)(void *context, const companion_s3_owner_record_t *record);
    bool (*random_bytes)(void *context, uint8_t *bytes, size_t length);
    bool (*derive_pin)(void *context, const char *pin, const uint8_t *salt, uint8_t *verifier);
    bool (*send_owner)(void *context, const companion_uart_owner_provision_frame_t *request);
    bool (*next_session_id)(void *context, uint32_t *session_id);
} companion_s3_owner_config_t;

/* One serialized owner. The target mutex covers calls from HTTP and the main
 * loop. No PIN or pairing proof is retained in this object. */
typedef struct {
    companion_s3_owner_config_t config;
    companion_s3_owner_record_t record;
    companion_s3_owner_state_t state;
    const char *reason;
    uint32_t last_attempt_ms;
    uint32_t last_failed_login_ms;
    uint8_t failed_logins;
    bool sent;
    bool initialized;
} companion_s3_owner_identity_t;

bool companion_s3_owner_identity_init(companion_s3_owner_identity_t *owner,
                                      const companion_s3_owner_config_t *config);
const char *companion_s3_owner_identity_begin(companion_s3_owner_identity_t *owner,
                                              companion_s3_administrator_pairing_t *pairing,
                                              const char *proof, size_t proof_length,
                                              const char *pin, size_t pin_length,
                                              const uint8_t *name, size_t name_length,
                                              uint32_t now_ms);
const char *companion_s3_owner_identity_login(companion_s3_owner_identity_t *owner, const char *pin,
                                              size_t pin_length, uint32_t now_ms,
                                              companion_s3_session_grant_t *grant);
bool companion_s3_owner_identity_matches_pin(const companion_s3_owner_identity_t *owner,
                                             const char *pin, size_t pin_length, bool *matched);
void companion_s3_owner_identity_clear_login_failure(companion_s3_owner_identity_t *owner);
void companion_s3_owner_identity_verify_local_pin(companion_s3_owner_identity_t *owner,
                                                  const companion_uart_pin_verify_frame_t *request,
                                                  uint32_t now_ms,
                                                  companion_uart_pin_result_frame_t *result);
void companion_s3_owner_identity_poll(companion_s3_owner_identity_t *owner, uint32_t now_ms);
void companion_s3_owner_identity_receive(companion_s3_owner_identity_t *owner,
                                         const companion_uart_owner_result_frame_t *result);

#endif
