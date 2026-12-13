#ifndef COMPANION_S3_XIAOZHI_INTERACTION_SERVICE_H
#define COMPANION_S3_XIAOZHI_INTERACTION_SERVICE_H

#include "session_bootstrap.h"
#include "xiaozhi_websocket_session.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE = 0,
    COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED,
    COMPANION_S3_XIAOZHI_INTERACTION_ACTIVE
} companion_s3_xiaozhi_interaction_state_t;

/* All authority and I/O are injected by the target layer. The service only
 * serializes a verified session's right to configure and use the provider. */
typedef struct {
    void *context;
    bool (*authorize)(void *context, const companion_s3_session_grant_t *grant,
                      bool require_administrator);
    bool (*restore)(void *context);
    bool (*store)(void *context, const companion_s3_xiaozhi_session_config_t *config);
    bool (*clear)(void *context);
    bool (*configure)(void *context, const companion_s3_xiaozhi_session_config_t *config);
    bool (*connect)(void *context, uint32_t now_ms);
    bool (*poll)(void *context, uint32_t now_ms);
    void (*close)(void *context);
} companion_s3_xiaozhi_interaction_callbacks_t;

typedef struct {
    companion_s3_xiaozhi_interaction_callbacks_t callbacks;
    companion_s3_xiaozhi_interaction_state_t state;
    uint32_t active_session_id;
    bool initialized;
} companion_s3_xiaozhi_interaction_service_t;

bool companion_s3_xiaozhi_interaction_service_init(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_xiaozhi_interaction_callbacks_t *callbacks);

/* Restores an already committed provider configuration at boot. This never
 * connects: an explicit session start or the device-owned autonomous start
 * may open the cloud transport later. */
bool companion_s3_xiaozhi_interaction_service_restore(
    companion_s3_xiaozhi_interaction_service_t *service);

/* Provider credentials can be changed only by a currently verified
 * administrator session. A successful configuration still remains offline
 * until a separate interaction explicitly starts it. */
bool companion_s3_xiaozhi_interaction_service_provision(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *administrator,
    const companion_s3_xiaozhi_session_config_t *config);

/* An authorized member or administrator may own one online interaction at a
 * time. `network_online` must originate from the target network projection. */
bool companion_s3_xiaozhi_interaction_service_start(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *interaction, bool network_online, uint32_t now_ms);

/* Opens a transport only from a previously restored/provisioned device
 * configuration. This does not mint, consume, extend, or represent a LAN
 * session; provider configuration and destructive control remain separately
 * administrator-authorized. */
bool companion_s3_xiaozhi_interaction_service_start_autonomous(
    companion_s3_xiaozhi_interaction_service_t *service, bool network_online, uint32_t now_ms);

/* Calls the bounded transport poll only while the same verified session and
 * network fact remain current. Any revocation, offline fact, or poll fault
 * closes the transport before returning false. */
bool companion_s3_xiaozhi_interaction_service_step(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *interaction, bool network_online, uint32_t now_ms);

/* Polls only an autonomous connection, identified by a zero active session
 * ID. An offline fact or transport failure closes the connection fail-closed. */
bool companion_s3_xiaozhi_interaction_service_step_autonomous(
    companion_s3_xiaozhi_interaction_service_t *service, bool network_online, uint32_t now_ms);

/* A current owner or current administrator may explicitly end an interaction.
 * System revocation paths use force_close instead of inventing a grant. */
bool companion_s3_xiaozhi_interaction_service_stop(
    companion_s3_xiaozhi_interaction_service_t *service,
    const companion_s3_session_grant_t *interaction);

void companion_s3_xiaozhi_interaction_service_force_close(
    companion_s3_xiaozhi_interaction_service_t *service);

bool companion_s3_xiaozhi_interaction_service_revoke(
    companion_s3_xiaozhi_interaction_service_t *service);

bool companion_s3_xiaozhi_interaction_service_revoke(
    companion_s3_xiaozhi_interaction_service_t *service);

#endif
