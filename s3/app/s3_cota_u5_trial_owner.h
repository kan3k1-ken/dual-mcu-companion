#ifndef COMPANION_S3_COTA_U5_TRIAL_OWNER_H
#define COMPANION_S3_COTA_U5_TRIAL_OWNER_H

#include "s3_cota_session_owner.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_COTA_U5_TRIAL_IDENTITY_BYTES 112U
#define COMPANION_S3_COTA_U5_TRIAL_RESPONSE_BYTES 48U
#define COMPANION_S3_COTA_U5_TRIAL_MAX_IMAGE_BYTES 851968U

typedef struct {
    uint32_t image_bytes;
    uint32_t security_counter;
    uint8_t manifest_sha256[32];
    uint8_t admission_sha256[32];
    uint8_t image_sha256[32];
} companion_s3_cota_u5_trial_identity_t;

typedef enum {
    COMPANION_S3_COTA_U5_TRIAL_IDLE = 0,
    COMPANION_S3_COTA_U5_TRIAL_PENDING,
    COMPANION_S3_COTA_U5_TRIAL_ARMED,
    COMPANION_S3_COTA_U5_TRIAL_FAULT,
    COMPANION_S3_COTA_U5_TRIAL_RECOVERY,
    COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING,
    COMPANION_S3_COTA_U5_TRIAL_REQUERY_ACKED
} companion_s3_cota_u5_trial_state_t;

typedef struct {
    companion_s3_cota_session_owner_t *session;
    uint32_t timeout_ms;
} companion_s3_cota_u5_trial_config_t;

typedef struct {
    companion_s3_cota_u5_trial_config_t config;
    companion_s3_cota_u5_trial_identity_t identity;
    uint32_t transaction;
    uint8_t error;
    uint8_t payload[COMPANION_S3_COTA_U5_TRIAL_IDENTITY_BYTES];
    uint8_t request_session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    size_t response_length;
    companion_s3_cota_u5_trial_state_t state;
    bool initialized;
    bool bound;
} companion_s3_cota_u5_trial_owner_t;

bool companion_s3_cota_u5_trial_owner_init(companion_s3_cota_u5_trial_owner_t *owner,
                                           const companion_s3_cota_u5_trial_config_t *config);

bool companion_s3_cota_u5_trial_owner_bind(companion_s3_cota_u5_trial_owner_t *owner,
                                           uint32_t transaction,
                                           const companion_s3_cota_u5_trial_identity_t *identity);

/* Rebuilds only the volatile owner from a separately verified durable
 * U5_TRIAL transaction after an S3 restart. */
bool companion_s3_cota_u5_trial_owner_bind_recovery(
    companion_s3_cota_u5_trial_owner_t *owner, uint32_t transaction,
    const companion_s3_cota_u5_trial_identity_t *identity);

bool companion_s3_cota_u5_trial_owner_start(companion_s3_cota_u5_trial_owner_t *owner);
/* Caller must first revalidate durable admission and establish a different
 * COTA session. The response acknowledges TRIAL only, not candidate boot. */
bool companion_s3_cota_u5_trial_owner_requery(companion_s3_cota_u5_trial_owner_t *owner);
bool companion_s3_cota_u5_trial_owner_poll(companion_s3_cota_u5_trial_owner_t *owner);
void companion_s3_cota_u5_trial_owner_invalidate(companion_s3_cota_u5_trial_owner_t *owner);
void companion_s3_cota_u5_trial_owner_reset(companion_s3_cota_u5_trial_owner_t *owner);

companion_s3_cota_u5_trial_state_t
companion_s3_cota_u5_trial_owner_state(const companion_s3_cota_u5_trial_owner_t *owner);

#endif
