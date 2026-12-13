#include "online_ai_endpoint.h"

#include <string.h>

static bool safe_url_part(const char *value, size_t length) {
    if (value == NULL || length == 0U) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        const unsigned char character = (unsigned char)value[index];
        if (character < 0x20U || character == (unsigned char)'?' ||
            character == (unsigned char)'#') {
            return false;
        }
    }
    return true;
}

bool companion_s3_online_ai_endpoint_join(const char *base_url, const char *path, char *output,
                                          size_t output_capacity) {
    size_t base_bytes;
    size_t path_bytes;
    size_t base_end;
    size_t path_start = 0U;
    size_t total_bytes;

    if (base_url == NULL || path == NULL || output == NULL || output_capacity == 0U ||
        strncmp(base_url, "https://", 8U) != 0 || path[0] != '/') {
        return false;
    }
    base_bytes = strlen(base_url);
    path_bytes = strlen(path);
    if (base_bytes <= 8U || path_bytes == 0U || !safe_url_part(base_url, base_bytes) ||
        !safe_url_part(path, path_bytes)) {
        return false;
    }
    base_end = base_bytes;
    while (base_end > 8U && base_url[base_end - 1U] == '/') {
        --base_end;
    }
    while (path_start < path_bytes && path[path_start] == '/') {
        ++path_start;
    }
    if (base_end <= 8U || path_start == path_bytes) {
        return false;
    }
    total_bytes = base_end + 1U + (path_bytes - path_start);
    if (total_bytes >= output_capacity) {
        return false;
    }
    (void)memcpy(output, base_url, base_end);
    output[base_end] = '/';
    (void)memcpy(&output[base_end + 1U], &path[path_start], path_bytes - path_start);
    output[total_bytes] = '\0';
    return true;
}
