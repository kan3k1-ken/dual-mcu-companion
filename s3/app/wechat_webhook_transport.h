#ifndef COMPANION_S3_WECHAT_WEBHOOK_TRANSPORT_H
#define COMPANION_S3_WECHAT_WEBHOOK_TRANSPORT_H

#include "wechat_entry_adapter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_WECHAT_WEBHOOK_BODY_CAPACITY (1024U)
#define COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY (64U)
#define COMPANION_S3_WECHAT_WEBHOOK_SIGNATURE_CAPACITY (64U)
#define COMPANION_S3_WECHAT_WEBHOOK_CHALLENGE_CAPACITY (128U)

typedef enum {
    COMPANION_S3_WECHAT_WEBHOOK_OK = 0,
    COMPANION_S3_WECHAT_WEBHOOK_INVALID_INPUT,
    COMPANION_S3_WECHAT_WEBHOOK_CONFIG_INVALID,
    COMPANION_S3_WECHAT_WEBHOOK_SIGNATURE_INVALID,
    COMPANION_S3_WECHAT_WEBHOOK_TIMESTAMP_INVALID,
    COMPANION_S3_WECHAT_WEBHOOK_BODY_TOO_LARGE,
    COMPANION_S3_WECHAT_WEBHOOK_XML_INVALID,
    COMPANION_S3_WECHAT_WEBHOOK_COMMAND_REJECTED,
    COMPANION_S3_WECHAT_WEBHOOK_OUTPUT_TOO_LARGE
} companion_s3_wechat_webhook_reason_t;

/* The target supplies a constant-time signature verifier. The canonical input
 * is the sorted token/timestamp/nonce byte sequence; no credential is copied
 * into the portable parser. */
typedef bool (*companion_s3_wechat_webhook_verify_fn)(void *context, const uint8_t *canonical,
                                                      size_t canonical_length,
                                                      const char *provided_signature,
                                                      size_t provided_signature_length);

typedef struct {
    const char *token;
    size_t token_length;
    uint32_t max_clock_skew_s;
    companion_s3_wechat_webhook_verify_fn verify_signature;
    void *verify_context;
} companion_s3_wechat_webhook_config_t;

typedef struct {
    const char *signature;
    size_t signature_length;
    const char *timestamp;
    size_t timestamp_length;
    const char *nonce;
    size_t nonce_length;
    const char *echostr;
    size_t echostr_length;
} companion_s3_wechat_webhook_query_t;

typedef struct {
    bool accepted;
    bool is_challenge;
    companion_s3_wechat_webhook_reason_t reason;
    char challenge[COMPANION_S3_WECHAT_WEBHOOK_CHALLENGE_CAPACITY + 1U];
    size_t challenge_length;
    char sender_storage[COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY + 1U];
    companion_s3_wechat_message_view_t message;
} companion_s3_wechat_webhook_result_t;

/* Parse one bounded WeChat callback after the HTTP layer has copied its query
 * and body into caller-owned buffers. now_s is the trusted Unix-time clock
 * used only for callback freshness. now_ms is the local monotonic firmware
 * clock used by the downstream session, replay and rate-limit policy. */
bool companion_s3_wechat_webhook_process(const companion_s3_wechat_webhook_config_t *config,
                                         const companion_s3_wechat_webhook_query_t *query,
                                         const uint8_t *body, size_t body_length, uint32_t now_s,
                                         uint32_t now_ms,
                                         companion_s3_wechat_webhook_result_t *result);

#endif
