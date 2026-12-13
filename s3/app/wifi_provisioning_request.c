#include "wifi_provisioning_request.h"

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
            return;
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

bool companion_s3_wifi_http_parse_config(const uint8_t *body, size_t body_length,
                                         companion_s3_wifi_http_config_request_t *request) {
    enum { SSID = 1U, PASSWORD = 2U, COMPLETE = 3U };
    companion_s3_wifi_http_config_request_t candidate = {0};
    cursor_t cursor;
    uint32_t seen = 0U;

    if (body == NULL || request == NULL || body_length == 0U ||
        body_length > COMPANION_S3_WIFI_HTTP_BODY_CAPACITY) {
        return false;
    }
    cursor = (cursor_t){.bytes = body, .length = body_length};
    skip_whitespace(&cursor);
    if (!take(&cursor, (uint8_t)'{')) {
        return false;
    }
    for (;;) {
        string_view_t key;
        string_view_t value;
        uint32_t member;
        char *destination;
        size_t capacity;

        skip_whitespace(&cursor);
        if (!parse_string(&cursor, &key)) {
            return false;
        }
        skip_whitespace(&cursor);
        if (!take(&cursor, (uint8_t)':')) {
            return false;
        }
        skip_whitespace(&cursor);
        if (equals(key, "ssid")) {
            member = SSID;
            destination = candidate.ssid;
            capacity = sizeof(candidate.ssid);
        } else if (equals(key, "password")) {
            member = PASSWORD;
            destination = candidate.password;
            capacity = sizeof(candidate.password);
        } else {
            return false;
        }
        if ((seen & member) != 0U || !parse_string(&cursor, &value) ||
            !copy_string(destination, capacity, value)) {
            return false;
        }
        seen |= member;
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

bool companion_s3_wifi_http_parse_revoke(const uint8_t *body, size_t body_length) {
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
