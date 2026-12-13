#ifndef COMPANION_S3_ONLINE_AI_TARGET_BACKEND_H
#define COMPANION_S3_ONLINE_AI_TARGET_BACKEND_H

#include "online_ai_credentials.h"
#include "online_ai_provider.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* These strings are supplied by the authenticated provisioning layer. */
    const char *endpoint_url;
    const char *bearer_token;
    const char *server_cert_pem;
    uint32_t timeout_ms;
} companion_s3_online_ai_target_config_t;

typedef struct {
    companion_s3_online_ai_target_config_t config;
    companion_s3_online_ai_credentials_t credentials;
    companion_s3_online_ai_provider_t provider;
    bool initialized;
    bool configured;
} companion_s3_online_ai_target_backend_t;

/* NULL config creates an intentionally unavailable fail-closed backend. */
bool companion_s3_online_ai_target_backend_init(
    companion_s3_online_ai_target_backend_t *backend,
    const companion_s3_online_ai_target_config_t *config);

/* Replaces the complete runtime configuration after an authenticated
 * provisioning update. Source strings are copied before the provider sees
 * them; a rejected update leaves a prior usable configuration intact. */
bool companion_s3_online_ai_target_backend_configure(
    companion_s3_online_ai_target_backend_t *backend,
    const companion_s3_online_ai_target_config_t *config);

/* Removes active credentials and makes later requests fail closed. The
 * provider remains initialized so an authorized configure() may re-enable it
 * without recreating the target task. */
void companion_s3_online_ai_target_backend_clear(companion_s3_online_ai_target_backend_t *backend);

bool companion_s3_online_ai_target_backend_available(
    const companion_s3_online_ai_target_backend_t *backend);

companion_s3_online_ai_result_t
companion_s3_online_ai_target_backend_request(companion_s3_online_ai_target_backend_t *backend,
                                              const companion_s3_online_ai_request_t *request,
                                              companion_s3_online_ai_reply_t *reply);

#endif
