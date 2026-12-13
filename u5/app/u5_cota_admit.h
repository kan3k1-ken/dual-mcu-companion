#ifndef COMPANION_U5_COTA_ADMIT_H
#define COMPANION_U5_COTA_ADMIT_H

#include "u5_cota_session_owner.h"

#define U5_COTA_ADMIT_REQUEST_BYTES 80U
#define U5_COTA_ADMIT_RESPONSE_BYTES 152U
#define U5_COTA_ADMIT_BODY_BYTES 264U

/* Absolute UART verification budget; progress and polling never renew it. */
#define U5_COTA_ADMIT_UART_DEADLINE_MS 1500000U

typedef struct {
    uint8_t package[32], policy[32];
    uint32_t bytes, epoch, transaction;
} u5_cota_admit_selection_t;

typedef enum {
    U5_COTA_ADMIT_CHECKING = 1,
    U5_COTA_ADMIT_VERIFIED,
    U5_COTA_ADMIT_REJECTED
} u5_cota_admit_state_t;

/* CAR1 reason codes from COTA-LINK-V1. */
typedef enum {
    U5_COTA_ADMIT_PACKAGE_INVALID = 1,
    U5_COTA_ADMIT_TRUST_MISMATCH = 2,
    U5_COTA_ADMIT_SOURCE_STATE = 3,
    U5_COTA_ADMIT_IO = 5
} u5_cota_admit_reason_t;

typedef struct {
    u5_cota_admit_state_t state;
    uint32_t checked;
    uint16_t reason;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
} u5_cota_admit_progress_t;

/* Trusted local adapters, on the SAME UART task, no reentry/alias/retention of
 * argument pointers. eligible only checks actual reconciled facts and reserves
 * work; it must return promptly and perform no installation or persistent write.
 * step performs one bounded verification slice and services no second reader.
 * VERIFIED from step means all signatures, boot policies and actual source
 * facts independently verified; publish must durably store/read back the exact
 * body while rechecking current trust/safety. No client Boolean or permissive
 * fallback qualifies. abort stops volatile work only, preserving durable state.
 * abort must be idempotent, including after a terminal rejection. It must not
 * fabricate a response or reset the UART owner; uncertain transport is reported
 * through the existing owner fault path. All callbacks must return within the
 * owning task's verified timing budget.
 * Until production adapters exist, do not initialize/bind this handler. */
typedef struct {
    bool (*eligible)(void *, const u5_cota_admit_selection_t *);
    bool (*step)(void *, const u5_cota_admit_selection_t *, u5_cota_admit_progress_t *);
    bool (*publish)(void *, const u5_cota_admit_selection_t *, const uint8_t *, size_t);
    void (*abort)(void *);
    void *context;
    uint32_t deadline_ms;
} u5_cota_admit_config_t;

typedef struct {
    u5_cota_admit_config_t config;
    u5_cota_session_owner_t *owner;
    u5_cota_admit_selection_t selected;
    u5_cota_admit_progress_t progress;
    uint8_t session[16], manifest[32], binding[32];
    uint8_t request[U5_COTA_MAX_FRAME_BYTES], response[U5_COTA_ADMIT_RESPONSE_BYTES];
    uint32_t started_ms, observed_ms;
    bool initialized, selected_valid, clock_started;
} u5_cota_admit_t;

/* Fresh zero-initialized storage only; invalidation/reinitialization never
 * restores a durable admission. Use real reconciliation after session loss. */
bool u5_cota_admit_init(u5_cota_admit_t *, u5_cota_session_owner_t *,
                        const u5_cota_admit_config_t *);
void u5_cota_admit_invalidate(u5_cota_admit_t *);
/* Call after session_owner_poll, only while the session is ACTIVE. Takes at
 * most one business request and runs
 * at most one step. Unsupported business operations fail closed until routed
 * by a composed dispatcher. SELECT returns CHECKING before any worker step. */
bool u5_cota_admit_poll(u5_cota_admit_t *, uint32_t now_ms);

#endif
