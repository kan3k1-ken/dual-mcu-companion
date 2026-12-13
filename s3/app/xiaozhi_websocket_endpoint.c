#include "xiaozhi_websocket_endpoint.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

#define COMPANION_S3_XIAOZHI_ENDPOINT_MAX 255U

static size_t bounded_length(const char *value, size_t limit) {
    size_t length = 0U;

    if (value == NULL) {
        return 0U;
    }
    while (length < limit && value[length] != '\0') {
        ++length;
    }
    return length;
}

static bool contains_non_http_visible_character(const char *value, size_t length) {
    for (size_t index = 0U; index < length; ++index) {
        const unsigned char character = (unsigned char)value[index];

        if (character <= 0x20U || character == 0x7FU || character >= 0x80U) {
            return true;
        }
    }
    return false;
}

static bool valid_hostname(const char *host, size_t length) {
    bool previous_was_dot = false;

    if (host == NULL || length == 0U || length > COMPANION_S3_XIAOZHI_HOST_MAX || host[0] == '.' ||
        host[length - 1U] == '.' || host[0] == '-' || host[length - 1U] == '-') {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        const unsigned char character = (unsigned char)host[index];
        if (isalnum(character) == 0 && character != '.' && character != '-') {
            return false;
        }
        if (character == '.') {
            if (previous_was_dot) {
                return false;
            }
            previous_was_dot = true;
        } else {
            previous_was_dot = false;
        }
    }
    return true;
}

static bool parse_port(const char *value, size_t length, uint16_t *port) {
    uint32_t parsed = 0U;

    if (value == NULL || port == NULL || length == 0U || length > 5U) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        const unsigned char character = (unsigned char)value[index];
        if (character < (unsigned char)'0' || character > (unsigned char)'9') {
            return false;
        }
        parsed = (parsed * 10U) + (uint32_t)(character - (unsigned char)'0');
        if (parsed > UINT16_MAX) {
            return false;
        }
    }
    if (parsed == 0U) {
        return false;
    }
    *port = (uint16_t)parsed;
    return true;
}

bool companion_s3_xiaozhi_endpoint_parse(const char *endpoint_url,
                                         companion_s3_xiaozhi_endpoint_t *endpoint) {
    const size_t length = bounded_length(endpoint_url, COMPANION_S3_XIAOZHI_ENDPOINT_MAX + 1U);
    const char *authority;
    const char *authority_end;
    const char *path;
    const char *port_delimiter;
    size_t authority_length;
    size_t host_length;
    size_t path_length;
    companion_s3_xiaozhi_endpoint_t parsed = {0};

    if (endpoint_url == NULL || endpoint == NULL || length <= 6U ||
        length > COMPANION_S3_XIAOZHI_ENDPOINT_MAX ||
        contains_non_http_visible_character(endpoint_url, length) ||
        strncmp(endpoint_url, "wss://", 6U) != 0) {
        return false;
    }
    authority = &endpoint_url[6U];
    authority_end = authority;
    while (*authority_end != '\0' && *authority_end != '/' && *authority_end != '?' &&
           *authority_end != '#') {
        ++authority_end;
    }
    authority_length = (size_t)(authority_end - authority);
    if (authority_length == 0U || *authority_end == '#') {
        return false;
    }
    port_delimiter = memchr(authority, ':', authority_length);
    if (port_delimiter != NULL) {
        host_length = (size_t)(port_delimiter - authority);
        if (!parse_port(port_delimiter + 1U, authority_length - host_length - 1U, &parsed.port)) {
            return false;
        }
    } else {
        host_length = authority_length;
        parsed.port = COMPANION_S3_XIAOZHI_DEFAULT_PORT;
    }
    if (!valid_hostname(authority, host_length)) {
        return false;
    }
    (void)memcpy(parsed.host, authority, host_length);
    parsed.host[host_length] = '\0';

    path = authority_end;
    if (*path == '\0') {
        (void)memcpy(parsed.path, "/", 2U);
    } else if (*path == '?') {
        path_length = bounded_length(path, COMPANION_S3_XIAOZHI_PATH_MAX);
        if (path_length >= COMPANION_S3_XIAOZHI_PATH_MAX) {
            return false;
        }
        parsed.path[0] = '/';
        (void)memcpy(&parsed.path[1U], path, path_length + 1U);
    } else {
        path_length = bounded_length(path, COMPANION_S3_XIAOZHI_PATH_MAX + 1U);
        if (path_length == 0U || path_length > COMPANION_S3_XIAOZHI_PATH_MAX ||
            memchr(path, '#', path_length) != NULL) {
            return false;
        }
        (void)memcpy(parsed.path, path, path_length);
        parsed.path[path_length] = '\0';
    }
    *endpoint = parsed;
    return true;
}
