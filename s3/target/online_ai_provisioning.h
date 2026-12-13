#ifndef COMPANION_S3_ONLINE_AI_PROVISIONING_H
#define COMPANION_S3_ONLINE_AI_PROVISIONING_H

#include <stdbool.h>

#include "online_ai_target_backend.h"

/* This adapter owns only nonvolatile provider configuration. Its caller must
 * already have completed administrator authentication and physical/local
 * consent checks. It never provisions Wi-Fi and never authorizes an intent. */
bool companion_s3_online_ai_provisioning_init(void);

/* Loads a complete committed configuration and enables the backend. A missing
 * or malformed NVS record leaves the backend fail-closed. */
bool companion_s3_online_ai_provisioning_load(companion_s3_online_ai_target_backend_t *backend);

/* Persists a complete replacement after the caller's authorization gate. No
 * credential is compiled into firmware. */
bool companion_s3_online_ai_provisioning_store(
    companion_s3_online_ai_target_backend_t *backend,
    const companion_s3_online_ai_target_config_t *config);

/* Explicit administrator-only credential revocation. */
bool companion_s3_online_ai_provisioning_clear(companion_s3_online_ai_target_backend_t *backend);

#endif
