#ifndef COMPANION_S3_ONLINE_AI_CREDENTIALS_H
#define COMPANION_S3_ONLINE_AI_CREDENTIALS_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_ONLINE_AI_ENDPOINT_URL_MAX (255U)
#define COMPANION_S3_ONLINE_AI_BEARER_TOKEN_MAX (255U)
#define COMPANION_S3_ONLINE_AI_SERVER_CERT_MAX (4095U)

/* Input strings belong to the caller and are copied during set(). */
typedef struct {
    const char *endpoint_url;
    const char *bearer_token;
    const char *server_cert_pem;
    uint32_t timeout_ms;
} companion_s3_online_ai_credentials_input_t;

/* The target service owns this fixed-capacity runtime configuration. It is
 * task-owned, must not be called from an ISR, and performs no I/O. */
typedef struct {
    char endpoint_url[COMPANION_S3_ONLINE_AI_ENDPOINT_URL_MAX + 1U];
    char bearer_token[COMPANION_S3_ONLINE_AI_BEARER_TOKEN_MAX + 1U];
    char server_cert_pem[COMPANION_S3_ONLINE_AI_SERVER_CERT_MAX + 1U];
    uint32_t timeout_ms;
    bool configured;
} companion_s3_online_ai_credentials_t;

void companion_s3_online_ai_credentials_init(companion_s3_online_ai_credentials_t *credentials);

/* Copies one complete HTTPS configuration. Invalid input leaves an existing
 * ready configuration unchanged, so a failed refresh cannot disable a live
 * provider by partial update. */
bool companion_s3_online_ai_credentials_set(
    companion_s3_online_ai_credentials_t *credentials,
    const companion_s3_online_ai_credentials_input_t *input);

void companion_s3_online_ai_credentials_clear(companion_s3_online_ai_credentials_t *credentials);
bool companion_s3_online_ai_credentials_ready(
    const companion_s3_online_ai_credentials_t *credentials);

#endif
