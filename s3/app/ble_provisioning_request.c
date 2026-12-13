#include "ble_provisioning_request.h"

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
    if (cursor == NULL) {
        return;
    }
    while (cursor->offset < cursor->length) {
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
        /* Escapes are deliberately rejected.  This keeps the parser bounded
         * and prevents two spellings of a security-sensitive field. */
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
    if (destination == NULL || value.bytes == NULL || value.length == 0U ||
        value.length >= capacity) {
        return false;
    }
    (void)memcpy(destination, value.bytes, value.length);
    destination[value.length] = '\0';
    return true;
}

bool companion_s3_ble_provisioning_parse_request(const uint8_t *body, size_t body_length,
                                                 companion_s3_ble_provisioning_request_t *request) {
    enum { OPERATION = 1U, SSID = 2U, PASSWORD = 4U };
    companion_s3_ble_provisioning_request_t candidate = {0};
    cursor_t cursor;
    uint32_t seen = 0U;
    bool operation_is_configure = false;

    if (body == NULL || request == NULL || body_length == 0U ||
        body_length > COMPANION_S3_BLE_PROVISIONING_BODY_CAPACITY) {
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

        skip_whitespace(&cursor);
        if (!parse_string(&cursor, &key)) {
            return false;
        }
        skip_whitespace(&cursor);
        if (!take(&cursor, (uint8_t)':')) {
            return false;
        }
        skip_whitespace(&cursor);
        if (equals(key, "operation")) {
            member = OPERATION;
        } else if (equals(key, "ssid")) {
            member = SSID;
        } else if (equals(key, "password")) {
            member = PASSWORD;
        } else {
            return false;
        }
        if ((seen & member) != 0U || !parse_string(&cursor, &value)) {
            return false;
        }
        if (member == OPERATION) {
            if (equals(value, "wifi_config")) {
                operation_is_configure = true;
            } else if (equals(value, "wifi_revoke")) {
                operation_is_configure = false;
            } else {
                return false;
            }
        } else if (member == SSID) {
            if (!copy_string(candidate.ssid, sizeof(candidate.ssid), value)) {
                return false;
            }
        } else if (!copy_string(candidate.password, sizeof(candidate.password), value)) {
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
    if (cursor.offset != cursor.length || (seen & OPERATION) == 0U) {
        return false;
    }
    if (operation_is_configure) {
        companion_s3_wifi_credentials_t credentials;
        const companion_s3_wifi_credentials_input_t input = {
            .ssid = candidate.ssid,
            .password = candidate.password,
        };

        if ((seen & (SSID | PASSWORD)) != (SSID | PASSWORD)) {
            return false;
        }
        companion_s3_wifi_credentials_init(&credentials);
        if (!companion_s3_wifi_credentials_set(&credentials, &input)) {
            companion_s3_wifi_credentials_clear(&credentials);
            return false;
        }
        companion_s3_wifi_credentials_clear(&credentials);
        candidate.operation = COMPANION_S3_BLE_PROVISIONING_WIFI_CONFIG;
    } else {
        if ((seen & (SSID | PASSWORD)) != 0U) {
            return false;
        }
        candidate.operation = COMPANION_S3_BLE_PROVISIONING_WIFI_REVOKE;
    }
    *request = candidate;
    return true;
}
