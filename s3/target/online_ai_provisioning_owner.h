#ifndef COMPANION_S3_ONLINE_AI_PROVISIONING_OWNER_H
#define COMPANION_S3_ONLINE_AI_PROVISIONING_OWNER_H

#include "online_ai_target_backend.h"
#include "session_bootstrap.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_s3_online_ai_owner_authorize_fn)(void *context,
                                                          const companion_s3_session_grant_t *grant,
                                                          bool require_administrator);
typedef bool (*companion_s3_online_ai_owner_store_fn)(
    void *context, const companion_s3_online_ai_target_config_t *config);
typedef bool (*companion_s3_online_ai_owner_clear_fn)(void *context);

typedef struct {
    void *context;
    companion_s3_online_ai_owner_authorize_fn authorize;
    companion_s3_online_ai_owner_store_fn store;
    companion_s3_online_ai_owner_clear_fn clear;
} companion_s3_online_ai_provisioning_owner_config_t;

typedef enum {
    COMPANION_S3_ONLINE_AI_OWNER_IDLE = 0,
    COMPANION_S3_ONLINE_AI_OWNER_CONFIGURE_PENDING,
    COMPANION_S3_ONLINE_AI_OWNER_REVOKE_PENDING,
    COMPANION_S3_ONLINE_AI_OWNER_FAULT
} companion_s3_online_ai_provisioning_owner_state_t;

typedef struct companion_s3_online_ai_provisioning_owner {
    companion_s3_online_ai_provisioning_owner_config_t callbacks;
    companion_s3_session_grant_t pending_grant;
    char endpoint_url[COMPANION_S3_ONLINE_AI_ENDPOINT_URL_MAX + 1U];
    char bearer_token[COMPANION_S3_ONLINE_AI_BEARER_TOKEN_MAX + 1U];
    char server_cert_pem[COMPANION_S3_ONLINE_AI_SERVER_CERT_MAX + 1U];
    uint32_t timeout_ms;
    companion_s3_online_ai_provisioning_owner_state_t state;
    bool initialized;
} companion_s3_online_ai_provisioning_owner_t;

bool companion_s3_online_ai_provisioning_owner_init(
    companion_s3_online_ai_provisioning_owner_t *owner,
    const companion_s3_online_ai_provisioning_owner_config_t *config);

bool companion_s3_online_ai_provisioning_owner_queue_configure(
    companion_s3_online_ai_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_online_ai_target_config_t *config);

bool companion_s3_online_ai_provisioning_owner_queue_revoke(
    companion_s3_online_ai_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator);

/* Only the target main-loop owner calls step(). */
bool companion_s3_online_ai_provisioning_owner_step(
    companion_s3_online_ai_provisioning_owner_t *owner, uint32_t now_ms);

companion_s3_online_ai_provisioning_owner_state_t companion_s3_online_ai_provisioning_owner_state(
    const companion_s3_online_ai_provisioning_owner_t *owner);

#endif
