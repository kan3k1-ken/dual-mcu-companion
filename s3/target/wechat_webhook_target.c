#include "wechat_webhook_target.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "mbedtls/sha1.h"

#include <limits.h>
#include <string.h>

static const char *const TAG = "wechat_webhook";

static bool constant_time_equal(const char *left, size_t left_length, const char *right,
                                size_t right_length) {
    unsigned char difference = (unsigned char)(left_length ^ right_length);
    const size_t compared = left_length < right_length ? left_length : right_length;

    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t index = 0U; index < compared; ++index) {
        difference |= (unsigned char)(left[index] ^ right[index]);
    }
    return difference == 0U;
}

static int hex_digit(unsigned char value) {
    if (value < 10U) {
        return (int)('0' + value);
    }
    return (int)('a' + value - 10U);
}

static bool verify_signature(void *context, const uint8_t *canonical, size_t canonical_length,
                             const char *provided_signature, size_t provided_signature_length) {
    const companion_s3_wechat_webhook_target_t *target = context;
    unsigned char digest[20U];
    char expected[40U];

    if (target == NULL || canonical == NULL || canonical_length == 0U ||
        provided_signature == NULL || provided_signature_length != sizeof(expected) ||
        target->parser_config.token == NULL || target->parser_config.token_length == 0U ||
        mbedtls_sha1(canonical, canonical_length, digest) != 0) {
        return false;
    }
    for (size_t index = 0U; index < sizeof(digest); ++index) {
        expected[index * 2U] = (char)hex_digit((unsigned char)(digest[index] >> 4U));
        expected[index * 2U + 1U] = (char)hex_digit((unsigned char)(digest[index] & 0x0FU));
    }
    return constant_time_equal(expected, sizeof(expected), provided_signature,
                               provided_signature_length);
}

static bool query_value(httpd_req_t *request, const char *name, char *output,
                        size_t output_capacity, bool required) {
    char query[COMPANION_S3_WECHAT_WEBHOOK_QUERY_CAPACITY];
    esp_err_t status;

    if (request == NULL || name == NULL || output == NULL || output_capacity == 0U) {
        return false;
    }
    status = httpd_req_get_url_query_str(request, query, sizeof(query));
    if (status != ESP_OK || httpd_query_key_value(query, name, output, output_capacity) != ESP_OK) {
        if (required) {
            return false;
        }
        output[0] = '\0';
        return true;
    }
    return output[0] != '\0';
}

typedef struct {
    char signature[COMPANION_S3_WECHAT_WEBHOOK_SIGNATURE_CAPACITY + 1U];
    char timestamp[COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY + 1U];
    char nonce[COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY + 1U];
    char echostr[COMPANION_S3_WECHAT_WEBHOOK_CHALLENGE_CAPACITY + 1U];
} wechat_query_storage_t;

static bool read_query(httpd_req_t *request, companion_s3_wechat_webhook_query_t *query,
                       wechat_query_storage_t *storage, bool challenge) {

    if (query == NULL || storage == NULL ||
        !query_value(request, "signature", storage->signature, sizeof(storage->signature), true) ||
        !query_value(request, "timestamp", storage->timestamp, sizeof(storage->timestamp), true) ||
        !query_value(request, "nonce", storage->nonce, sizeof(storage->nonce), true) ||
        (challenge &&
         !query_value(request, "echostr", storage->echostr, sizeof(storage->echostr), true))) {
        return false;
    }
    *query = (companion_s3_wechat_webhook_query_t){
        .signature = storage->signature,
        .signature_length = strlen(storage->signature),
        .timestamp = storage->timestamp,
        .timestamp_length = strlen(storage->timestamp),
        .nonce = storage->nonce,
        .nonce_length = strlen(storage->nonce),
        .echostr = challenge ? storage->echostr : NULL,
        .echostr_length = challenge ? strlen(storage->echostr) : 0U,
    };
    return true;
}

static bool read_body(httpd_req_t *request, uint8_t *body, size_t body_capacity,
                      size_t *body_length) {
    size_t received = 0U;

    if (request == NULL || body == NULL || body_length == NULL || request->content_len == 0U ||
        (size_t)request->content_len > body_capacity) {
        return false;
    }
    while (received < (size_t)request->content_len) {
        const int chunk = httpd_req_recv(request, (char *)&body[received],
                                         (size_t)request->content_len - received);
        if (chunk <= 0) {
            return false;
        }
        received += (size_t)chunk;
    }
    *body_length = received;
    return true;
}

static esp_err_t send_text(httpd_req_t *request, const char *status, const char *text,
                           size_t text_length) {
    if (request == NULL || status == NULL || text == NULL || text_length > INT_MAX ||
        httpd_resp_set_status(request, status) != ESP_OK ||
        httpd_resp_set_type(request, "text/plain; charset=utf-8") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send(request, text, (ssize_t)text_length);
}

static esp_err_t webhook_handler(httpd_req_t *request) {
    companion_s3_wechat_webhook_target_t *target;
    companion_s3_wechat_webhook_query_t query;
    companion_s3_wechat_webhook_result_t result;
    wechat_query_storage_t query_storage;
    uint8_t body[COMPANION_S3_WECHAT_WEBHOOK_BODY_CAPACITY];
    size_t body_length = 0U;
    const bool challenge = request != NULL && request->method == HTTP_GET;
    uint32_t now_s = 0U;
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);

    if (request == NULL || request->user_ctx == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    target = request->user_ctx;
    if (!target->configured || target->read_epoch_s == NULL ||
        !target->read_epoch_s(target->context, &now_s) || now_s == 0U) {
        return send_text(request, "503 Service Unavailable", "TIME_UNAVAILABLE",
                         strlen("TIME_UNAVAILABLE"));
    }
    if (!read_query(request, &query, &query_storage, challenge)) {
        return send_text(request, "400 Bad Request", "INVALID_REQUEST", strlen("INVALID_REQUEST"));
    }
    if (!challenge && !read_body(request, body, sizeof(body), &body_length)) {
        return send_text(request, "413 Content Too Large", "BODY_TOO_LARGE",
                         strlen("BODY_TOO_LARGE"));
    }
    if (!companion_s3_wechat_webhook_process(&target->parser_config, &query,
                                             challenge ? NULL : body, body_length, now_s, now_ms,
                                             &result)) {
        const char *reason = result.reason == COMPANION_S3_WECHAT_WEBHOOK_SIGNATURE_INVALID
                                 ? "SIGNATURE_INVALID"
                                 : "INVALID_REQUEST";
        return send_text(request, "403 Forbidden", reason, strlen(reason));
    }
    if (result.is_challenge) {
        return send_text(request, "200 OK", result.challenge, result.challenge_length);
    }
    if (target->resolve_identity == NULL || target->submit_message == NULL ||
        result.message.sender == NULL || result.message.sender_length == 0U ||
        !target->resolve_identity(target->context, result.message.sender,
                                  result.message.sender_length, result.message.now_ms,
                                  &result.message.session_id, &result.message.role,
                                  &result.message.capture_allowed) ||
        result.message.session_id == 0U || result.message.role <= COMPANION_ROLE_UNKNOWN ||
        result.message.role > COMPANION_ROLE_ADMINISTRATOR ||
        !target->submit_message(target->context, &result.message)) {
        ESP_LOGW(TAG, "callback rejected by trusted identity or policy owner");
        return send_text(request, "403 Forbidden", "SAFETY_REJECTED", strlen("SAFETY_REJECTED"));
    }
    return send_text(request, "200 OK", "SUCCESS", 7U);
}

bool companion_s3_wechat_webhook_target_init(
    companion_s3_wechat_webhook_target_t *target,
    const companion_s3_wechat_webhook_target_config_t *config) {
    if (target == NULL) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    target->initialized = true;
    return config == NULL || companion_s3_wechat_webhook_target_configure(target, config);
}

bool companion_s3_wechat_webhook_target_configure(
    companion_s3_wechat_webhook_target_t *target,
    const companion_s3_wechat_webhook_target_config_t *config) {
    if (target == NULL || config == NULL || !target->initialized || config->token == NULL ||
        config->token_length == 0U ||
        config->token_length > COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY ||
        config->max_clock_skew_s >= 0x7FFFFFFFU || config->read_epoch_s == NULL ||
        config->resolve_identity == NULL || config->submit_message == NULL) {
        return false;
    }
    target->parser_config = (companion_s3_wechat_webhook_config_t){
        .token = config->token,
        .token_length = config->token_length,
        .max_clock_skew_s = config->max_clock_skew_s,
        .verify_signature = verify_signature,
        .verify_context = target,
    };
    target->read_epoch_s = config->read_epoch_s;
    target->resolve_identity = config->resolve_identity;
    target->submit_message = config->submit_message;
    target->context = config->context;
    target->get_uri = (httpd_uri_t){
        .uri = COMPANION_S3_WECHAT_WEBHOOK_URI,
        .method = HTTP_GET,
        .handler = webhook_handler,
        .user_ctx = target,
    };
    target->post_uri = (httpd_uri_t){
        .uri = COMPANION_S3_WECHAT_WEBHOOK_URI,
        .method = HTTP_POST,
        .handler = webhook_handler,
        .user_ctx = target,
    };
    target->configured = true;
    return true;
}

const httpd_uri_t *
companion_s3_wechat_webhook_target_get_uri(const companion_s3_wechat_webhook_target_t *target) {
    return target != NULL && target->configured ? &target->get_uri : NULL;
}

const httpd_uri_t *
companion_s3_wechat_webhook_target_post_uri(const companion_s3_wechat_webhook_target_t *target) {
    return target != NULL && target->configured ? &target->post_uri : NULL;
}
