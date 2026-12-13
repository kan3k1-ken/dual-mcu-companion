#ifndef COMPANION_S3_ESPCLAW_WECHAT_TARGET_H
#define COMPANION_S3_ESPCLAW_WECHAT_TARGET_H

#include "espclaw_wechat_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY (192U)
#define COMPANION_S3_ESPCLAW_WECHAT_CERT_CAPACITY (4096U)
#define COMPANION_S3_ESPCLAW_WECHAT_RESPONSE_CAPACITY (16384U)
#define COMPANION_S3_ESPCLAW_WECHAT_REQUEST_CAPACITY (8192U)
#define COMPANION_S3_ESPCLAW_WECHAT_TIMEOUT_MS_MAX (120000U)

typedef bool (*companion_s3_espclaw_wechat_message_fn)(
    void *context, const companion_s3_espclaw_wechat_message_t *message);

typedef struct {
    const char *base_url;
    const char *bot_token;
    const char *server_cert_pem;
    uint32_t timeout_ms;
    companion_s3_espclaw_wechat_message_fn on_message;
    void *context;
} companion_s3_espclaw_wechat_target_config_t;

typedef struct {
    char base_url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY];
    char bot_token[COMPANION_S3_ESPCLAW_WECHAT_TOKEN_CAPACITY];
    char server_cert_pem[COMPANION_S3_ESPCLAW_WECHAT_CERT_CAPACITY];
    char qr_api_base_url[COMPANION_S3_ESPCLAW_WECHAT_BASE_URL_CAPACITY];
    char qrcode[COMPANION_S3_ESPCLAW_WECHAT_QR_CAPACITY];
    char cursor[COMPANION_S3_ESPCLAW_WECHAT_CURSOR_CAPACITY];
    char bot_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char user_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    uint32_t timeout_ms;
    companion_s3_espclaw_wechat_message_fn on_message;
    void *context;
    uint8_t response[COMPANION_S3_ESPCLAW_WECHAT_RESPONSE_CAPACITY];
    char request[COMPANION_S3_ESPCLAW_WECHAT_REQUEST_CAPACITY];
    companion_s3_espclaw_wechat_dedup_t dedup;
    size_t response_length;
    bool initialized;
    bool configured;
    bool qr_started;
    bool authenticated;
} companion_s3_espclaw_wechat_target_t;

bool companion_s3_espclaw_wechat_target_init(
    companion_s3_espclaw_wechat_target_t *target,
    const companion_s3_espclaw_wechat_target_config_t *config);
bool companion_s3_espclaw_wechat_target_configure(
    companion_s3_espclaw_wechat_target_t *target,
    const companion_s3_espclaw_wechat_target_config_t *config);
bool companion_s3_espclaw_wechat_target_bind_message_handler(
    companion_s3_espclaw_wechat_target_t *target, companion_s3_espclaw_wechat_message_fn on_message,
    void *context);
bool companion_s3_espclaw_wechat_target_qr_start(companion_s3_espclaw_wechat_target_t *target,
                                                 companion_s3_espclaw_wechat_qr_t *qr);
bool companion_s3_espclaw_wechat_target_qr_status(companion_s3_espclaw_wechat_target_t *target,
                                                  companion_s3_espclaw_wechat_qr_t *qr);
bool companion_s3_espclaw_wechat_target_poll(companion_s3_espclaw_wechat_target_t *target);
bool companion_s3_espclaw_wechat_target_send_text(companion_s3_espclaw_wechat_target_t *target,
                                                  const char *chat_id, const char *context_token,
                                                  const char *text);

/* Persist and restore only after the official QR confirmation has supplied a
 * complete session. These operations require ESP-IDF encrypted NVS; an
 * unencrypted build fails closed and never stores a bot token. */
bool companion_s3_espclaw_wechat_target_persist_session(
    const companion_s3_espclaw_wechat_target_t *target);
bool companion_s3_espclaw_wechat_target_restore_session(
    companion_s3_espclaw_wechat_target_t *target);
bool companion_s3_espclaw_wechat_target_clear_session(void);

#endif
