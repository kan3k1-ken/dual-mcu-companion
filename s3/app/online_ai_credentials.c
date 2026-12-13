#include "online_ai_credentials.h"

#include <stddef.h>
#include <string.h>

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0U;

    if (text == NULL) {
        return capacity;
    }
    while (length < capacity && text[length] != '\0') {
        ++length;
    }
    return length;
}

static bool copy_text(char *destination, size_t destination_capacity, const char *source) {
    const size_t length = bounded_length(source, destination_capacity);

    if (destination == NULL || source == NULL || length == 0U || length >= destination_capacity) {
        return false;
    }
    (void)memcpy(destination, source, length);
    destination[length] = '\0';
    return true;
}

static bool valid_input(const companion_s3_online_ai_credentials_input_t *input) {
    return input != NULL && input->endpoint_url != NULL && input->bearer_token != NULL &&
           input->server_cert_pem != NULL && input->timeout_ms > 0U &&
           strncmp(input->endpoint_url, "https://", 8U) == 0;
}

void companion_s3_online_ai_credentials_clear(companion_s3_online_ai_credentials_t *credentials) {
    volatile char *bytes;
    size_t index;

    if (credentials == NULL) {
        return;
    }
    bytes = (volatile char *)credentials;
    for (index = 0U; index < sizeof(*credentials); ++index) {
        bytes[index] = 0;
    }
}

void companion_s3_online_ai_credentials_init(companion_s3_online_ai_credentials_t *credentials) {
    companion_s3_online_ai_credentials_clear(credentials);
}

bool companion_s3_online_ai_credentials_set(
    companion_s3_online_ai_credentials_t *credentials,
    const companion_s3_online_ai_credentials_input_t *input) {
    companion_s3_online_ai_credentials_t replacement;

    if (credentials == NULL || !valid_input(input)) {
        return false;
    }
    companion_s3_online_ai_credentials_init(&replacement);
    if (!copy_text(replacement.endpoint_url, sizeof(replacement.endpoint_url),
                   input->endpoint_url) ||
        !copy_text(replacement.bearer_token, sizeof(replacement.bearer_token),
                   input->bearer_token) ||
        !copy_text(replacement.server_cert_pem, sizeof(replacement.server_cert_pem),
                   input->server_cert_pem)) {
        return false;
    }
    replacement.timeout_ms = input->timeout_ms;
    replacement.configured = true;
    *credentials = replacement;
    return true;
}

bool companion_s3_online_ai_credentials_ready(
    const companion_s3_online_ai_credentials_t *credentials) {
    return credentials != NULL && credentials->configured && credentials->timeout_ms > 0U &&
           credentials->endpoint_url[0] != '\0' && credentials->bearer_token[0] != '\0' &&
           credentials->server_cert_pem[0] != '\0';
}
