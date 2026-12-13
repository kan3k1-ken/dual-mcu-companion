#include "xiaozhi_http_request.h"

#include <limits.h>
#include <string.h>

typedef struct {
    const uint8_t *bytes;
    size_t length;
    size_t offset;
} json_cursor_t;

typedef struct {
    const uint8_t *bytes;
    size_t length;
} json_string_t;

static void skip_whitespace(json_cursor_t *cursor) {
    while (cursor->offset < cursor->length) {
        const uint8_t value = cursor->bytes[cursor->offset];

        if (value != (uint8_t)' ' && value != (uint8_t)'\t' && value != (uint8_t)'\r' &&
            value != (uint8_t)'\n') {
            break;
        }
        ++cursor->offset;
    }
}

static bool take(json_cursor_t *cursor, uint8_t expected) {
    if (cursor == NULL || cursor->offset >= cursor->length ||
        cursor->bytes[cursor->offset] != expected) {
        return false;
    }
    ++cursor->offset;
    return true;
}

static bool parse_string(json_cursor_t *cursor, json_string_t *string) {
    size_t start;

    if (cursor == NULL || string == NULL || !take(cursor, (uint8_t)'"')) {
        return false;
    }
    start = cursor->offset;
    while (cursor->offset < cursor->length) {
        const uint8_t value = cursor->bytes[cursor->offset];

        if (value == (uint8_t)'"') {
            string->bytes = &cursor->bytes[start];
            string->length = cursor->offset - start;
            ++cursor->offset;
            return string->length != 0U;
        }
        if (value < 0x20U || value == (uint8_t)'\\') {
            return false;
        }
        ++cursor->offset;
    }
    return false;
}

static bool equals(json_string_t string, const char *literal) {
    size_t index = 0U;

    while (literal[index] != '\0') {
        if (index >= string.length || string.bytes[index] != (uint8_t)literal[index]) {
            return false;
        }
        ++index;
    }
    return index == string.length;
}

static bool copy_string(char *destination, size_t capacity, json_string_t value) {
    if (destination == NULL || value.length == 0U || value.length >= capacity) {
        return false;
    }
    (void)memcpy(destination, value.bytes, value.length);
    destination[value.length] = '\0';
    return true;
}

static bool parse_positive_u32(json_cursor_t *cursor, uint32_t *value) {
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

bool companion_s3_xiaozhi_http_parse_config(const uint8_t *body, size_t body_length,
                                            companion_s3_xiaozhi_http_config_request_t *request) {
    enum {
        ENDPOINT = 1U,
        TOKEN = 2U,
        DEVICE = 4U,
        CLIENT = 8U,
        TIMEOUT = 16U,
        COMPLETE = ENDPOINT | TOKEN | DEVICE | CLIENT | TIMEOUT,
    };
    json_cursor_t cursor;
    companion_s3_xiaozhi_http_config_request_t candidate = {0};
    uint32_t seen = 0U;

    if (body == NULL || request == NULL || body_length == 0U ||
        body_length > COMPANION_S3_XIAOZHI_HTTP_BODY_CAPACITY) {
        return false;
    }
    cursor = (json_cursor_t){.bytes = body, .length = body_length, .offset = 0U};
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'{')) {
        return false;
    }
    for (;;) {
        json_string_t key;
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
        } else if (equals(key, "deviceId")) {
            member = DEVICE;
        } else if (equals(key, "clientId")) {
            member = CLIENT;
        } else if (equals(key, "connectTimeoutMs")) {
            member = TIMEOUT;
        } else {
            return false;
        }
        if ((seen & member) != 0U) {
            return false;
        }
        seen |= member;
        if (member == TIMEOUT) {
            if (!parse_positive_u32(&cursor, &candidate.connect_timeout_ms)) {
                return false;
            }
        } else {
            json_string_t value;
            char *destination;
            size_t capacity;

            if (!parse_string(&cursor, &value)) {
                return false;
            }
            if (member == ENDPOINT) {
                destination = candidate.endpoint_url;
                capacity = sizeof(candidate.endpoint_url);
            } else if (member == TOKEN) {
                destination = candidate.bearer_token;
                capacity = sizeof(candidate.bearer_token);
            } else if (member == DEVICE) {
                destination = candidate.device_id;
                capacity = sizeof(candidate.device_id);
            } else {
                destination = candidate.client_id;
                capacity = sizeof(candidate.client_id);
            }
            if (!copy_string(destination, capacity, value)) {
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

bool companion_s3_xiaozhi_http_parse_action(const uint8_t *body, size_t body_length,
                                            companion_s3_xiaozhi_http_action_t *action) {
    json_cursor_t cursor;
    json_string_t key;
    json_string_t value;

    if (body == NULL || action == NULL || body_length == 0U ||
        body_length > COMPANION_S3_XIAOZHI_HTTP_BODY_CAPACITY) {
        return false;
    }
    cursor = (json_cursor_t){.bytes = body, .length = body_length, .offset = 0U};
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'{')) {
        return false;
    }
    skip_whitespace(&cursor);
    if (!parse_string(&cursor, &key) || !equals(key, "action")) {
        return false;
    }
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)':')) {
        return false;
    }
    skip_whitespace(&cursor);
    if (!parse_string(&cursor, &value)) {
        return false;
    }
    if (equals(value, "start")) {
        *action = COMPANION_S3_XIAOZHI_HTTP_ACTION_START;
    } else if (equals(value, "stop")) {
        *action = COMPANION_S3_XIAOZHI_HTTP_ACTION_STOP;
    } else {
        return false;
    }
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'}')) {
        return false;
    }
    skip_whitespace(&cursor);
    return cursor.offset == cursor.length;
}

bool companion_s3_xiaozhi_http_parse_revoke(const uint8_t *body, size_t body_length) {
    json_cursor_t cursor;
    json_string_t key;
    json_string_t value;

    if (body == NULL || body_length == 0U ||
        body_length > COMPANION_S3_XIAOZHI_HTTP_BODY_CAPACITY) {
        return false;
    }
    cursor = (json_cursor_t){.bytes = body, .length = body_length, .offset = 0U};
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'{'))
        return false;
    skip_whitespace(&cursor);
    if (!parse_string(&cursor, &key) || !equals(key, "action"))
        return false;
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)':'))
        return false;
    skip_whitespace(&cursor);
    if (!parse_string(&cursor, &value) || !equals(value, "revoke"))
        return false;
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'}'))
        return false;
    skip_whitespace(&cursor);
    return cursor.offset == cursor.length;
}
