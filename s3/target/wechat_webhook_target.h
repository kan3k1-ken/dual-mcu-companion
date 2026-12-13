#ifndef COMPANION_S3_TARGET_WECHAT_WEBHOOK_TARGET_H
#define COMPANION_S3_TARGET_WECHAT_WEBHOOK_TARGET_H

#include "esp_http_server.h"
#include "wechat_webhook_transport.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_WECHAT_WEBHOOK_URI "/wechat"
#define COMPANION_S3_WECHAT_WEBHOOK_QUERY_CAPACITY (256U)

typedef bool (*companion_s3_wechat_identity_resolver_fn)(
    void *context, const char *sender, size_t sender_length, uint32_t message_time_ms,
    uint32_t *session_id, companion_role_t *role, bool *capture_allowed);

/* Supplies a verified Unix-time clock. The transport cannot use the ESP timer
 * uptime for WeChat's absolute callback timestamp, and it must remain
 * disabled until a time source with known validity is provided. */
typedef bool (*companion_s3_wechat_epoch_seconds_fn)(void *context, uint32_t *epoch_s);

typedef bool (*companion_s3_wechat_submit_fn)(void *context,
                                              const companion_s3_wechat_message_view_t *message);

typedef struct {
    const char *token;
    size_t token_length;
    uint32_t max_clock_skew_s;
    companion_s3_wechat_epoch_seconds_fn read_epoch_s;
    companion_s3_wechat_identity_resolver_fn resolve_identity;
    companion_s3_wechat_submit_fn submit_message;
    void *context;
} companion_s3_wechat_webhook_target_config_t;

typedef struct {
    companion_s3_wechat_webhook_config_t parser_config;
    companion_s3_wechat_epoch_seconds_fn read_epoch_s;
    companion_s3_wechat_identity_resolver_fn resolve_identity;
    companion_s3_wechat_submit_fn submit_message;
    void *context;
    httpd_uri_t get_uri;
    httpd_uri_t post_uri;
    bool initialized;
    bool configured;
} companion_s3_wechat_webhook_target_t;

bool companion_s3_wechat_webhook_target_init(
    companion_s3_wechat_webhook_target_t *target,
    const companion_s3_wechat_webhook_target_config_t *config);

bool companion_s3_wechat_webhook_target_configure(
    companion_s3_wechat_webhook_target_t *target,
    const companion_s3_wechat_webhook_target_config_t *config);

/* URI descriptors remain owned by target and must outlive registration. */
const httpd_uri_t *
companion_s3_wechat_webhook_target_get_uri(const companion_s3_wechat_webhook_target_t *target);
const httpd_uri_t *
companion_s3_wechat_webhook_target_post_uri(const companion_s3_wechat_webhook_target_t *target);

#endif
