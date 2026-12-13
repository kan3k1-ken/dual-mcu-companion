#include "wechat_webhook_transport.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static void reject(companion_s3_wechat_webhook_result_t *result,
                   companion_s3_wechat_webhook_reason_t reason) {
    if (result == NULL) {
        return;
    }
    result->accepted = false;
    result->is_challenge = false;
    result->reason = reason;
    result->challenge_length = 0U;
    result->message = (companion_s3_wechat_message_view_t){0};
}

static bool bounded_text(const char *value, size_t length, size_t capacity) {
    if (value == NULL || length == 0U || length > capacity) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        if (value[index] == '\0' || value[index] == '&' || value[index] == '<' ||
            value[index] == '>') {
            return false;
        }
    }
    return true;
}

static bool decimal_u32(const char *value, size_t length, uint32_t *output) {
    uint32_t parsed = 0U;

    if (value == NULL || output == NULL || length == 0U || length > 10U) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        const unsigned char digit = (unsigned char)value[index];
        if (digit < (unsigned char)'0' || digit > (unsigned char)'9' ||
            parsed > (UINT32_MAX - (uint32_t)(digit - (unsigned char)'0')) / 10U) {
            return false;
        }
        parsed = parsed * 10U + (uint32_t)(digit - (unsigned char)'0');
    }
    *output = parsed;
    return true;
}

static bool elapsed_seconds(uint32_t now_s, uint32_t message_s, uint32_t max_skew_s) {
    if (max_skew_s >= 0x7FFFFFFFU) {
        return false;
    }
    if (now_s >= message_s) {
        return (now_s - message_s) <= max_skew_s;
    }
    return (message_s - now_s) <= max_skew_s;
}

static bool canonical_signature_input(const companion_s3_wechat_webhook_config_t *config,
                                      const companion_s3_wechat_webhook_query_t *query,
                                      uint8_t *output, size_t output_capacity,
                                      size_t *output_length) {
    const char *values[3];
    size_t lengths[3];
    size_t order[3] = {0U, 1U, 2U};
    size_t total = 0U;

    if (config == NULL || query == NULL || output == NULL || output_length == NULL ||
        !bounded_text(config->token, config->token_length,
                      COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY) ||
        !bounded_text(query->timestamp, query->timestamp_length,
                      COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY) ||
        !bounded_text(query->nonce, query->nonce_length,
                      COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY)) {
        return false;
    }
    values[0] = config->token;
    lengths[0] = config->token_length;
    values[1] = query->timestamp;
    lengths[1] = query->timestamp_length;
    values[2] = query->nonce;
    lengths[2] = query->nonce_length;
    for (size_t left = 0U; left < 3U; ++left) {
        for (size_t right = left + 1U; right < 3U; ++right) {
            const int comparison =
                memcmp(values[order[left]], values[order[right]],
                       lengths[order[left]] < lengths[order[right]] ? lengths[order[left]]
                                                                    : lengths[order[right]]);
            if (comparison > 0 ||
                (comparison == 0 && lengths[order[left]] > lengths[order[right]])) {
                const size_t saved = order[left];
                order[left] = order[right];
                order[right] = saved;
            }
        }
    }
    for (size_t index = 0U; index < 3U; ++index) {
        if (lengths[order[index]] > output_capacity - total) {
            return false;
        }
        (void)memcpy(&output[total], values[order[index]], lengths[order[index]]);
        total += lengths[order[index]];
    }
    *output_length = total;
    return true;
}

static const char *find_bytes(const uint8_t *body, size_t body_length, const char *needle,
                              size_t needle_length) {
    if (body == NULL || needle == NULL || needle_length == 0U || needle_length > body_length) {
        return NULL;
    }
    for (size_t offset = 0U; offset + needle_length <= body_length; ++offset) {
        if (memcmp(&body[offset], needle, needle_length) == 0) {
            return (const char *)&body[offset];
        }
    }
    return NULL;
}

static bool tag_value(const uint8_t *body, size_t body_length, const char *tag, const char **value,
                      size_t *value_length, bool require_cdata) {
    char open[48];
    char close[48];
    int open_length;
    int close_length;
    const char *start;
    const char *end;
    const char *payload_start;
    const char *payload_end;
    size_t remaining;

    if (body == NULL || tag == NULL || value == NULL || value_length == NULL ||
        strlen(tag) + 4U >= sizeof(open)) {
        return false;
    }
    open_length = snprintf(open, sizeof(open), "<%s>", tag);
    close_length = snprintf(close, sizeof(close), "</%s>", tag);
    if (open_length <= 0 || close_length <= 0) {
        return false;
    }
    start = find_bytes(body, body_length, open, (size_t)open_length);
    if (start == NULL) {
        return false;
    }
    start += open_length;
    remaining = body_length - (size_t)(start - (const char *)body);
    end = find_bytes((const uint8_t *)start, remaining, close, (size_t)close_length);
    if (end == NULL) {
        return false;
    }
    payload_start = start;
    payload_end = end;
    if (require_cdata) {
        if (payload_end - payload_start < 12 || memcmp(payload_start, "<![CDATA[", 9U) != 0 ||
            memcmp(payload_end - 3, "]]>", 3U) != 0) {
            return false;
        }
        payload_start += 9;
        payload_end -= 3;
    } else if (memchr(payload_start, '<', (size_t)(payload_end - payload_start)) != NULL ||
               memchr(payload_start, '&', (size_t)(payload_end - payload_start)) != NULL) {
        return false;
    }
    if (payload_end <= payload_start ||
        (size_t)(payload_end - payload_start) > COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY) {
        return false;
    }
    *value = payload_start;
    *value_length = (size_t)(payload_end - payload_start);
    return true;
}

static bool equals(const char *value, size_t value_length, const char *expected) {
    return value != NULL && expected != NULL && value_length == strlen(expected) &&
           memcmp(value, expected, value_length) == 0;
}

static companion_s3_remote_action_t command_action(const char *content, size_t length,
                                                   companion_intent_t *intent,
                                                   bool *capture_allowed) {
    if (intent == NULL || capture_allowed == NULL) {
        return COMPANION_S3_REMOTE_ACTION_COUNT;
    }
    *capture_allowed = false;
    if (equals(content, length, "status") || equals(content, length, "\xE7\x8A\xB6\xE6\x80\x81")) {
        *intent = COMPANION_INTENT_STATUS_REQUEST;
        return COMPANION_S3_REMOTE_ACTION_STATUS;
    }
    if (equals(content, length, "environment") ||
        equals(content, length, "\xE7\x8E\xAF\xE5\xA2\x83")) {
        *intent = COMPANION_INTENT_STATUS_REQUEST;
        return COMPANION_S3_REMOTE_ACTION_ENVIRONMENT;
    }
    if (equals(content, length, "photo") || equals(content, length, "\xE7\x85\xA7\xE7\x89\x87") ||
        equals(content, length, "\xE6\x8B\x8D\xE7\x85\xA7")) {
        *intent = COMPANION_INTENT_PHOTO_REQUEST;
        *capture_allowed = true;
        return COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO;
    }
    return COMPANION_S3_REMOTE_ACTION_COUNT;
}

static bool parse_body(const uint8_t *body, size_t body_length, uint32_t now_ms,
                       companion_s3_wechat_webhook_result_t *result) {
    const char *sender;
    const char *message_type;
    const char *content;
    const char *created;
    const char *message_id;
    size_t sender_length;
    size_t message_type_length;
    size_t content_length;
    size_t created_length;
    size_t message_id_length;
    uint32_t created_s;
    uint32_t request_id;
    companion_intent_t intent;
    bool capture_allowed;
    companion_s3_remote_action_t action;

    if (!tag_value(body, body_length, "FromUserName", &sender, &sender_length, true) ||
        !tag_value(body, body_length, "MsgType", &message_type, &message_type_length, true) ||
        !tag_value(body, body_length, "Content", &content, &content_length, true) ||
        !tag_value(body, body_length, "CreateTime", &created, &created_length, false) ||
        !tag_value(body, body_length, "MsgId", &message_id, &message_id_length, false) ||
        !equals(message_type, message_type_length, "text") ||
        !decimal_u32(created, created_length, &created_s) ||
        !decimal_u32(message_id, message_id_length, &request_id) || request_id == 0U ||
        !bounded_text(sender, sender_length, COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY)) {
        return false;
    }
    action = command_action(content, content_length, &intent, &capture_allowed);
    if (action == COMPANION_S3_REMOTE_ACTION_COUNT) {
        result->reason = COMPANION_S3_WECHAT_WEBHOOK_COMMAND_REJECTED;
        return false;
    }
    (void)memcpy(result->sender_storage, sender, sender_length);
    result->sender_storage[sender_length] = '\0';
    result->message = (companion_s3_wechat_message_view_t){
        .sender = result->sender_storage,
        .sender_length = sender_length,
        .session_id = 0U,
        .request_id = request_id,
        .now_ms = now_ms,
        .role = COMPANION_ROLE_UNKNOWN,
        .action = action,
        .intent = intent,
        .capture_allowed = capture_allowed,
        .signature_verified = true,
    };
    return true;
}

bool companion_s3_wechat_webhook_process(const companion_s3_wechat_webhook_config_t *config,
                                         const companion_s3_wechat_webhook_query_t *query,
                                         const uint8_t *body, size_t body_length, uint32_t now_s,
                                         uint32_t now_ms,
                                         companion_s3_wechat_webhook_result_t *result) {
    uint8_t canonical[COMPANION_S3_WECHAT_WEBHOOK_FIELD_CAPACITY * 3U];
    size_t canonical_length = 0U;
    uint32_t timestamp_s;

    if (result == NULL) {
        return false;
    }
    (void)memset(result, 0, sizeof(*result));
    if (config == NULL || query == NULL || config->verify_signature == NULL ||
        !bounded_text(query->signature, query->signature_length,
                      COMPANION_S3_WECHAT_WEBHOOK_SIGNATURE_CAPACITY) ||
        !decimal_u32(query->timestamp, query->timestamp_length, &timestamp_s) ||
        !elapsed_seconds(now_s, timestamp_s, config->max_clock_skew_s)) {
        reject(result, COMPANION_S3_WECHAT_WEBHOOK_TIMESTAMP_INVALID);
        return false;
    }
    if (!canonical_signature_input(config, query, canonical, sizeof(canonical),
                                   &canonical_length) ||
        !config->verify_signature(config->verify_context, canonical, canonical_length,
                                  query->signature, query->signature_length)) {
        reject(result, COMPANION_S3_WECHAT_WEBHOOK_SIGNATURE_INVALID);
        return false;
    }
    if (query->echostr != NULL || query->echostr_length != 0U) {
        if (!bounded_text(query->echostr, query->echostr_length,
                          COMPANION_S3_WECHAT_WEBHOOK_CHALLENGE_CAPACITY)) {
            reject(result, COMPANION_S3_WECHAT_WEBHOOK_OUTPUT_TOO_LARGE);
            return false;
        }
        (void)memcpy(result->challenge, query->echostr, query->echostr_length);
        result->challenge[query->echostr_length] = '\0';
        result->challenge_length = query->echostr_length;
        result->is_challenge = true;
        result->accepted = true;
        result->reason = COMPANION_S3_WECHAT_WEBHOOK_OK;
        return true;
    }
    if (body == NULL || body_length == 0U ||
        body_length > COMPANION_S3_WECHAT_WEBHOOK_BODY_CAPACITY ||
        !parse_body(body, body_length, now_ms, result)) {
        if (result->reason != COMPANION_S3_WECHAT_WEBHOOK_COMMAND_REJECTED) {
            result->reason = body_length > COMPANION_S3_WECHAT_WEBHOOK_BODY_CAPACITY
                                 ? COMPANION_S3_WECHAT_WEBHOOK_BODY_TOO_LARGE
                                 : COMPANION_S3_WECHAT_WEBHOOK_XML_INVALID;
        }
        result->accepted = false;
        return false;
    }
    result->accepted = true;
    result->reason = COMPANION_S3_WECHAT_WEBHOOK_OK;
    return true;
}
