#ifndef COMPANION_S3_XIAOZHI_INTERACTION_OWNER_H
#define COMPANION_S3_XIAOZHI_INTERACTION_OWNER_H

#include "xiaozhi_interaction_service.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Owns all target-facing Xiaozhi lifecycle calls. HTTP callbacks and other
 * producers submit bounded copies; only the target main-loop context calls
 * step(), which may provision, connect, poll, or close the transport.
 */
typedef struct companion_s3_xiaozhi_interaction_owner {
    companion_s3_xiaozhi_interaction_service_t *service;
    companion_s3_session_grant_t pending_provision_administrator;
    companion_s3_session_grant_t pending_start_grant;
    companion_s3_session_grant_t pending_stop_grant;
    companion_s3_session_grant_t active_grant;
    char endpoint_url[COMPANION_S3_XIAOZHI_ENDPOINT_MAX + 1U];
    char bearer_token[COMPANION_S3_XIAOZHI_TOKEN_MAX + 1U];
    char device_id[COMPANION_S3_XIAOZHI_DEVICE_ID_MAX + 1U];
    char client_id[COMPANION_S3_XIAOZHI_CLIENT_ID_MAX + 1U];
    uint32_t connect_timeout_ms;
    bool provision_pending;
    bool autonomous_start_pending;
    bool autonomous_active;
    bool start_pending;
    bool stop_pending;
    bool revoke_pending;
    bool initialized;
} companion_s3_xiaozhi_interaction_owner_t;

/* Binds an initialized lifecycle service. The caller retains both objects. */
bool companion_s3_xiaozhi_interaction_owner_init(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    companion_s3_xiaozhi_interaction_service_t *service);

/* Queues an administrator-authorized configuration copy. No storage or
 * transport operation occurs in this caller's context. */
bool companion_s3_xiaozhi_interaction_owner_provision(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_xiaozhi_session_config_t *config);

/* Queues a member/administrator interaction start. A later owner step
 * revalidates this session before connecting. */
bool companion_s3_xiaozhi_interaction_owner_request_start(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    const companion_s3_session_grant_t *interaction);

/* Queues one device-owned restored-session start. It cannot create a LAN
 * grant and remains pending while the target network is offline. */
bool companion_s3_xiaozhi_interaction_owner_request_autonomous_start(
    companion_s3_xiaozhi_interaction_owner_t *owner);
void companion_s3_xiaozhi_interaction_owner_cancel_autonomous_start(
    companion_s3_xiaozhi_interaction_owner_t *owner);

/* Queues a requested owner/admin stop. The owner step validates authority
 * again; a revoked active session is closed fail-closed. */
bool companion_s3_xiaozhi_interaction_owner_request_stop(
    companion_s3_xiaozhi_interaction_owner_t *owner,
    const companion_s3_session_grant_t *interaction);

bool companion_s3_xiaozhi_interaction_owner_request_revoke(
    companion_s3_xiaozhi_interaction_owner_t *owner);

/* Sole target lifecycle entry point. It consumes at most one pending
 * configuration/start/stop sequence, then polls one active session. Network
 * state must originate from the target network adapter, never HTTP input. */
bool companion_s3_xiaozhi_interaction_owner_step(companion_s3_xiaozhi_interaction_owner_t *owner,
                                                 bool network_online, uint32_t now_ms);

bool companion_s3_xiaozhi_interaction_owner_is_active(
    const companion_s3_xiaozhi_interaction_owner_t *owner);

#endif
