#include "online_ai_http_request.h"

#include <limits.h>
#include <string.h>

typedef struct {
    const uint8_t *bytes;
    size_t length;
    size_t offset;
} cursor_t;

typedef struct {
    const uint8_t *bytes;
    size_t length;
} string_view_t;

static void skip_whitespace(cursor_t *cursor) {
    while (cursor != NULL && cursor->offset < cursor->length) {
        const uint8_t value = cursor->bytes[cursor->offset];
        if (value != (uint8_t)' ' && value != (uint8_t)'\t' && value != (uint8_t)'\r' &&
            value != (uint8_t)'\n') {
            break;
        }
        ++cursor->offset;
    }
}

static bool take(cursor_t *cursor, uint8_t expected) {
    if (cursor == NULL || cursor->offset >= cursor->length ||
        cursor->bytes[cursor->offset] != expected) {
        return false;
    }
    ++cursor->offset;
    return true;
}

static bool parse_string(cursor_t *cursor, string_view_t *value) {
    size_t start;

    if (cursor == NULL || value == NULL || !take(cursor, (uint8_t)'"')) {
        return false;
    }
    start = cursor->offset;
    while (cursor->offset < cursor->length) {
        const uint8_t character = cursor->bytes[cursor->offset];
        if (character == (uint8_t)'"') {
            value->bytes = &cursor->bytes[start];
            value->length = cursor->offset - start;
            ++cursor->offset;
            return value->length != 0U;
        }
        if (character < 0x20U || character == (uint8_t)'\\') {
            return false;
        }
        ++cursor->offset;
    }
    return false;
}

static bool equals(string_view_t value, const char *literal) {
    size_t index = 0U;

    if (literal == NULL) {
        return false;
    }
    while (literal[index] != '\0') {
        if (index >= value.length || value.bytes[index] != (uint8_t)literal[index]) {
            return false;
        }
        ++index;
    }
    return index == value.length;
}

static bool copy_string(char *destination, size_t capacity, string_view_t value) {
    if (destination == NULL || value.length == 0U || value.length >= capacity) {
        return false;
    }
    (void)memcpy(destination, value.bytes, value.length);
    destination[value.length] = '\0';
    return true;
}

static bool parse_u32(cursor_t *cursor, uint32_t *value) {
    uint32_t parsed = 0U;

    if (cursor == NULL || value == NULL || cursor->offset >= cursor->length ||
        cursor->bytes[cursor->offset] < (uint8_t)'1' ||
        cursor->bytes[cursor->offset] > (uint8_t)'9') {
        return false;
    }
    while (cursor->offset < cursor->length && cursor->bytes[cursor->offset] >= (uint8_t)'0' &&
           cursor->bytes[cursor->offset] <= (uint8_t)'9') {
        const uint32_t digit = (uint32_t)(cursor->bytes[cursor->offset] - (uint8_t)'0');
        if (parsed > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        parsed = parsed * 10U + digit;
        ++cursor->offset;
    }
    *value = parsed;
    return true;
}

bool companion_s3_online_ai_http_parse_config(
    const uint8_t *body, size_t body_length,
    companion_s3_online_ai_http_config_request_t *request) {
    enum { ENDPOINT = 1U, TOKEN = 2U, CERT = 4U, TIMEOUT = 8U, COMPLETE = 15U };
    companion_s3_online_ai_http_config_request_t candidate = {0};
    cursor_t cursor;
    uint32_t seen = 0U;

    if (body == NULL || request == NULL || body_length == 0U ||
        body_length > COMPANION_S3_ONLINE_AI_HTTP_BODY_CAPACITY) {
        return false;
    }
    cursor = (cursor_t){.bytes = body, .length = body_length};
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'{')) {
        return false;
    }
    for (;;) {
        string_view_t key;
        uint32_t member;

        skip_whitespace(&cursor);
        if (!parse_string(&cursor, &key)) {
            return false;
        }
        skip_whitespace(&cursor);
        if (!take(&cursor, (uint8_t)':')) {
            return false;
        }
        skip_whitespace(&cursor);
        if (equals(key, "endpointUrl")) {
            member = ENDPOINT;
        } else if (equals(key, "bearerToken")) {
            member = TOKEN;
        } else if (equals(key, "serverCertPem")) {
            member = CERT;
        } else if (equals(key, "timeoutMs")) {
            member = TIMEOUT;
        } else {
            return false;
        }
        if ((seen & member) != 0U) {
            return false;
        }
        seen |= member;
        if (member == TIMEOUT) {
            if (!parse_u32(&cursor, &candidate.timeout_ms)) {
                return false;
            }
        } else {
            string_view_t value;
            char *destination = member == ENDPOINT ? candidate.endpoint_url
                                : member == TOKEN  ? candidate.bearer_token
                                                   : candidate.server_cert_pem;
            const size_t capacity = member == ENDPOINT ? sizeof(candidate.endpoint_url)
                                    : member == TOKEN  ? sizeof(candidate.bearer_token)
                                                       : sizeof(candidate.server_cert_pem);
            if (!parse_string(&cursor, &value) || !copy_string(destination, capacity, value)) {
                return false;
            }
        }
        skip_whitespace(&cursor);
        if (take(&cursor, (uint8_t)'}')) {
            break;
        }
        if (!take(&cursor, (uint8_t)',')) {
            return false;
        }
    }
    skip_whitespace(&cursor);
    if (cursor.offset != cursor.length || seen != COMPLETE) {
        return false;
    }
    *request = candidate;
    return true;
}

bool companion_s3_online_ai_http_parse_revoke(const uint8_t *body, size_t body_length) {
    static const char EXPECTED[] = "{\"action\":\"revoke\"}";
    size_t start = 0U;

    if (body == NULL || body_length == 0U) {
        return false;
    }
    while (start < body_length && (body[start] == (uint8_t)' ' || body[start] == (uint8_t)'\t' ||
                                   body[start] == (uint8_t)'\r' || body[start] == (uint8_t)'\n')) {
        ++start;
    }
    while (body_length > start &&
           (body[body_length - 1U] == (uint8_t)' ' || body[body_length - 1U] == (uint8_t)'\t' ||
            body[body_length - 1U] == (uint8_t)'\r' || body[body_length - 1U] == (uint8_t)'\n')) {
        --body_length;
    }
    return body_length - start == sizeof(EXPECTED) - 1U &&
           memcmp(&body[start], EXPECTED, sizeof(EXPECTED) - 1U) == 0;
}
