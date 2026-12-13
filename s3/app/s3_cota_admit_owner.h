#ifndef COMPANION_S3_COTA_ADMIT_OWNER_H
#define COMPANION_S3_COTA_ADMIT_OWNER_H

#include "s3_cota_session_owner.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_ADMIT_REQUEST_BYTES 80U
#define COMPANION_S3_COTA_ADMIT_RESPONSE_BYTES 152U
#define COMPANION_S3_COTA_ADMIT_QUERY_MS 1000U
#define COMPANION_S3_COTA_ADMIT_RESPONSE_TIMEOUT_MS (10000U)
/* Matches the production U5 full-package UART verification deadline. */
#define COMPANION_S3_COTA_ADMIT_DEADLINE_MS 1500000U

typedef enum {
    COMPANION_S3_COTA_ADMIT_IDLE = 0,
    COMPANION_S3_COTA_ADMIT_WAIT_RESPONSE,
    COMPANION_S3_COTA_ADMIT_CHECKING,
    COMPANION_S3_COTA_ADMIT_VERIFIED,
    COMPANION_S3_COTA_ADMIT_RECOVERY
} companion_s3_cota_admit_state_t;

typedef struct {
    uint8_t package[32];
    uint8_t policy[32];
    uint32_t bytes;
    uint32_t epoch;
    uint32_t transaction;
} companion_s3_cota_admit_selection_t;

/* Selection and result callbacks run in the serialized OTA owner. They must
 * use trusted local facts only; HTTP/client fields never reach this boundary. */
typedef bool (*companion_s3_cota_admit_select_fn)(void *context,
                                                  companion_s3_cota_admit_selection_t *selection);
typedef bool (*companion_s3_cota_admit_result_fn)(
    void *context, const companion_s3_cota_admit_selection_t *selection, const uint8_t manifest[32],
    const uint8_t binding[32], uint32_t checked, uint8_t state);
typedef void (*companion_s3_cota_admit_abort_fn)(void *context);

typedef struct {
    companion_s3_cota_session_owner_t *session;
    companion_s3_cota_admit_select_fn select;
    companion_s3_cota_admit_result_fn result;
    companion_s3_cota_admit_abort_fn abort;
    void *context;
    uint32_t timeout_ms;
} companion_s3_cota_admit_owner_config_t;

typedef struct {
    companion_s3_cota_admit_owner_config_t config;
    companion_s3_cota_admit_selection_t selection;
    uint8_t request[COMPANION_S3_COTA_FRAME_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    size_t request_length;
    companion_s3_cota_admit_state_t state;
    bool initialized;
    bool attempted;
    uint8_t durable_retry_session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t rejected_session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t action, rejection_reason;
    uint32_t started_ms, queried_ms, checked;
} companion_s3_cota_admit_owner_t;

bool companion_s3_cota_admit_owner_init(companion_s3_cota_admit_owner_t *owner,
                                        const companion_s3_cota_admit_owner_config_t *config);

/* Selects trusted local package facts and sends one CAD1 request through the
 * existing session owner. No UART read or durable write occurs here. */
bool companion_s3_cota_admit_owner_start(companion_s3_cota_admit_owner_t *owner);

/* Reconnect may rearm an owner invalidated before its first ADMIT attempt.
 * Requires a current authenticated idle session; sends nothing and retains
 * all selection/administrator gates. An attempted request, including a failed
 * or uncertain send, requires separate peer reconciliation and cannot rearm. */
bool companion_s3_cota_admit_owner_rearm_unstarted(companion_s3_cota_admit_owner_t *owner);

/* The caller supplies the local SELECT identity and a fresh empty-journal
 * observation on both boards. Require a different authenticated session so
 * the rejected U5 worker has also relinquished the previous selection. */
bool companion_s3_cota_admit_owner_rearm_rejected(companion_s3_cota_admit_owner_t *owner,
                                                  const companion_s3_cota_admit_selection_t *bound,
                                                  bool journals_empty);

/* Revalidate an already durable admission once per authenticated session.
 * The caller must independently reconcile the exact pre-install transaction
 * and its package with both journals before calling. */
bool companion_s3_cota_admit_owner_restart_durable(companion_s3_cota_admit_owner_t *owner);

/* Takes and validates one CAR1 response already received by the shared UART
 * owner. A CHECKING response is sufficient to open the bounded PACKAGE_READ
 * service; VERIFIED requires exact manifest/binding hashes. */
bool companion_s3_cota_admit_owner_poll(companion_s3_cota_admit_owner_t *owner);
void companion_s3_cota_admit_owner_invalidate(companion_s3_cota_admit_owner_t *owner);
companion_s3_cota_admit_state_t
companion_s3_cota_admit_owner_state(const companion_s3_cota_admit_owner_t *owner);

/* Admission owns the workflow even between CHECKING queries. */
bool companion_s3_cota_admit_owner_active(const companion_s3_cota_admit_owner_t *owner);

#endif
