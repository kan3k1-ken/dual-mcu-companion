#ifndef COMPANION_S3_ESPCLAW_PROVIDER_PROVISIONING_OWNER_H
#define COMPANION_S3_ESPCLAW_PROVIDER_PROVISIONING_OWNER_H

#include "espclaw_provider_provisioning_request.h"
#include "session_bootstrap.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_s3_espclaw_provider_owner_authorize_fn)(
    void *context, const companion_s3_session_grant_t *grant, bool require_administrator);
typedef bool (*companion_s3_espclaw_provider_owner_store_fn)(
    void *context, const companion_s3_espclaw_provider_request_t *request,
    companion_s3_espclaw_provider_status_t *status);
typedef bool (*companion_s3_espclaw_provider_owner_clear_fn)(
    void *context, companion_s3_espclaw_provider_status_t *status);

typedef struct {
    void *context;
    companion_s3_espclaw_provider_owner_authorize_fn authorize;
    companion_s3_espclaw_provider_owner_store_fn store;
    companion_s3_espclaw_provider_owner_clear_fn clear;
    companion_s3_espclaw_provider_status_t initial_status;
} companion_s3_espclaw_provider_provisioning_owner_config_t;

typedef enum {
    COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE = 0,
    COMPANION_S3_ESPCLAW_PROVIDER_OWNER_CONFIGURE_PENDING,
    COMPANION_S3_ESPCLAW_PROVIDER_OWNER_REVOKE_PENDING,
    COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT
} companion_s3_espclaw_provider_provisioning_owner_state_t;

typedef struct companion_s3_espclaw_provider_provisioning_owner {
    companion_s3_espclaw_provider_provisioning_owner_config_t callbacks;
    companion_s3_session_grant_t pending_grant;
    companion_s3_espclaw_provider_request_t pending_request;
    atomic_uint state;
    atomic_bool llm_configured;
    atomic_bool qq_configured;
    atomic_bool feishu_configured;
    atomic_bool telegram_configured;
    atomic_bool wechat_configured;
    atomic_bool brave_configured;
    atomic_bool tavily_configured;
    atomic_bool restart_required;
    atomic_flag gate;
    bool initialized;
} companion_s3_espclaw_provider_provisioning_owner_t;

bool companion_s3_espclaw_provider_provisioning_owner_init(
    companion_s3_espclaw_provider_provisioning_owner_t *owner,
    const companion_s3_espclaw_provider_provisioning_owner_config_t *config);

bool companion_s3_espclaw_provider_provisioning_owner_queue_configure(
    companion_s3_espclaw_provider_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_espclaw_provider_request_t *request);

bool companion_s3_espclaw_provider_provisioning_owner_queue_revoke(
    companion_s3_espclaw_provider_provisioning_owner_t *owner,
    const companion_s3_session_grant_t *administrator);

/* Only the target main-loop owner calls step(). */
bool companion_s3_espclaw_provider_provisioning_owner_step(
    companion_s3_espclaw_provider_provisioning_owner_t *owner, uint32_t now_ms);

companion_s3_espclaw_provider_provisioning_owner_state_t
companion_s3_espclaw_provider_provisioning_owner_state(
    const companion_s3_espclaw_provider_provisioning_owner_t *owner);

void companion_s3_espclaw_provider_provisioning_owner_status(
    const companion_s3_espclaw_provider_provisioning_owner_t *owner,
    companion_s3_espclaw_provider_status_t *status);

bool companion_s3_espclaw_provider_provisioning_owner_restart_required(
    const companion_s3_espclaw_provider_provisioning_owner_t *owner);

#endif
