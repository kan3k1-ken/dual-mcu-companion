#ifndef COMPANION_S3_ESPCLAW_WECHAT_PROTOCOL_H
#define COMPANION_S3_ESPCLAW_WECHAT_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ESPCLAW_WECHAT_QR_CAPACITY (96U)
#define COMPANION_S3_ESPCLAW_WECHAT_URL_CAPACITY (160U)
#define COMPANION_S3_ESPCLAW_WECHAT_TOKEN_CAPACITY (256U)
#define COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY (96U)
#define COMPANION_S3_ESPCLAW_WECHAT_CURSOR_CAPACITY (256U)
#define COMPANION_S3_ESPCLAW_WECHAT_TEXT_CAPACITY (4000U)
#define COMPANION_S3_ESPCLAW_WECHAT_DEDUP_CAPACITY (16U)

typedef enum {
    COMPANION_S3_ESPCLAW_WECHAT_QR_INVALID = 0,
    COMPANION_S3_ESPCLAW_WECHAT_QR_WAITING_SCAN,
    COMPANION_S3_ESPCLAW_WECHAT_QR_REDIRECTED,
    COMPANION_S3_ESPCLAW_WECHAT_QR_CONFIRMED,
    COMPANION_S3_ESPCLAW_WECHAT_QR_EXPIRED,
    COMPANION_S3_ESPCLAW_WECHAT_QR_ERROR
} companion_s3_espclaw_wechat_qr_status_t;

typedef struct {
    companion_s3_espclaw_wechat_qr_status_t status;
    char qrcode[COMPANION_S3_ESPCLAW_WECHAT_QR_CAPACITY];
    char qr_data_url[COMPANION_S3_ESPCLAW_WECHAT_URL_CAPACITY];
    char redirect_host[COMPANION_S3_ESPCLAW_WECHAT_URL_CAPACITY];
    char bot_token[COMPANION_S3_ESPCLAW_WECHAT_TOKEN_CAPACITY];
    char ilink_bot_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char ilink_user_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char base_url[COMPANION_S3_ESPCLAW_WECHAT_URL_CAPACITY];
} companion_s3_espclaw_wechat_qr_t;

typedef struct {
    char chat_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char sender_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char message_id[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY];
    char context_token[COMPANION_S3_ESPCLAW_WECHAT_CURSOR_CAPACITY];
    char text[COMPANION_S3_ESPCLAW_WECHAT_TEXT_CAPACITY];
} companion_s3_espclaw_wechat_message_t;

typedef struct {
    char next_cursor[COMPANION_S3_ESPCLAW_WECHAT_CURSOR_CAPACITY];
    bool has_message;
    companion_s3_espclaw_wechat_message_t message;
} companion_s3_espclaw_wechat_poll_t;

typedef struct {
    uint64_t hashes[COMPANION_S3_ESPCLAW_WECHAT_DEDUP_CAPACITY];
    size_t next;
} companion_s3_espclaw_wechat_dedup_t;

bool companion_s3_espclaw_wechat_parse_qr_start(const char *json, size_t length,
                                                companion_s3_espclaw_wechat_qr_t *out);
bool companion_s3_espclaw_wechat_parse_qr_status(const char *json, size_t length,
                                                 companion_s3_espclaw_wechat_qr_t *io);
bool companion_s3_espclaw_wechat_parse_poll(const char *json, size_t length,
                                            companion_s3_espclaw_wechat_poll_t *out);
bool companion_s3_espclaw_wechat_poll_accept_message(
    companion_s3_espclaw_wechat_dedup_t *dedup, const companion_s3_espclaw_wechat_poll_t *poll);
bool companion_s3_espclaw_wechat_build_updates_request(const char *cursor, char *out,
                                                       size_t capacity, size_t *length);
bool companion_s3_espclaw_wechat_build_text_message_request(const char *chat_id,
                                                            const char *context_token,
                                                            const char *text, char *out,
                                                            size_t capacity, size_t *length);
const char *companion_s3_espclaw_wechat_updates_endpoint(void);
const char *companion_s3_espclaw_wechat_send_endpoint(void);

#endif
