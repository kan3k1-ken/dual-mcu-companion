#ifndef COMPANION_S3_ESPCLAW_WECHAT_OWNER_H
#define COMPANION_S3_ESPCLAW_WECHAT_OWNER_H

#include "espclaw_wechat_protocol.h"

#include <stdbool.h>
#include <stdint.h>

typedef bool (*companion_s3_espclaw_wechat_qr_start_fn)(void *context,
                                                        companion_s3_espclaw_wechat_qr_t *qr);
typedef bool (*companion_s3_espclaw_wechat_qr_status_fn)(void *context,
                                                         companion_s3_espclaw_wechat_qr_t *qr);
typedef bool (*companion_s3_espclaw_wechat_poll_fn)(void *context);
typedef bool (*companion_s3_espclaw_wechat_authenticated_fn)(void *context);
typedef bool (*companion_s3_espclaw_wechat_send_text_fn)(void *context, const char *chat_id,
                                                         const char *context_token,
                                                         const char *text);

typedef struct {
    void *context;
    companion_s3_espclaw_wechat_qr_start_fn qr_start;
    companion_s3_espclaw_wechat_qr_status_fn qr_status;
    companion_s3_espclaw_wechat_poll_fn poll;
    companion_s3_espclaw_wechat_authenticated_fn authenticated;
    companion_s3_espclaw_wechat_send_text_fn send_text;
} companion_s3_espclaw_wechat_owner_config_t;

typedef enum {
    COMPANION_S3_ESPCLAW_WECHAT_OWNER_IDLE = 0,
    COMPANION_S3_ESPCLAW_WECHAT_OWNER_QR_START_PENDING,
    COMPANION_S3_ESPCLAW_WECHAT_OWNER_QR_WAITING,
    COMPANION_S3_ESPCLAW_WECHAT_OWNER_AUTHENTICATED,
    COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT
} companion_s3_espclaw_wechat_owner_state_t;

typedef struct {
    companion_s3_espclaw_wechat_owner_config_t callbacks;
    companion_s3_espclaw_wechat_qr_t qr;
    companion_s3_espclaw_wechat_owner_state_t state;
    uint32_t last_step_ms;
    bool initialized;
} companion_s3_espclaw_wechat_owner_t;

bool companion_s3_espclaw_wechat_owner_init(
    companion_s3_espclaw_wechat_owner_t *owner,
    const companion_s3_espclaw_wechat_owner_config_t *config);

/* Explicit administrator action only. Boot never starts QR or polls. */
bool companion_s3_espclaw_wechat_owner_request_qr(companion_s3_espclaw_wechat_owner_t *owner);

/* Only the target main loop calls step; callbacks must not be invoked by an HTTP handler. */
bool companion_s3_espclaw_wechat_owner_step(companion_s3_espclaw_wechat_owner_t *owner,
                                            uint32_t now_ms, bool network_online);

bool companion_s3_espclaw_wechat_owner_send_text(companion_s3_espclaw_wechat_owner_t *owner,
                                                 const char *chat_id, const char *context_token,
                                                 const char *text);

companion_s3_espclaw_wechat_owner_state_t
companion_s3_espclaw_wechat_owner_state(const companion_s3_espclaw_wechat_owner_t *owner);

const companion_s3_espclaw_wechat_qr_t *
companion_s3_espclaw_wechat_owner_qr(const companion_s3_espclaw_wechat_owner_t *owner);

#endif
