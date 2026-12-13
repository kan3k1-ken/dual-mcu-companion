#include "online_ai_provider.h"

#include <stdio.h>
#include <string.h>

static companion_s3_online_ai_result_t reject(companion_s3_online_ai_reason_t reason) {
    return (companion_s3_online_ai_result_t){.accepted = false, .reason = reason};
}

static bool valid_utf8(const uint8_t *bytes, size_t length) {
    size_t index = 0U;

    if (bytes == NULL || length == 0U) {
        return false;
    }
    while (index < length) {
        const uint8_t lead = bytes[index++];
        size_t continuation_count;
        uint8_t minimum = 0x80U;
        uint8_t maximum = 0xBFU;

        if (lead <= 0x7FU) {
            continue;
        }
        if (lead >= 0xC2U && lead <= 0xDFU) {
            continuation_count = 1U;
        } else if (lead >= 0xE0U && lead <= 0xEFU) {
            continuation_count = 2U;
            if (lead == 0xE0U) {
                minimum = 0xA0U;
            } else if (lead == 0xEDU) {
                maximum = 0x9FU;
            }
        } else if (lead >= 0xF0U && lead <= 0xF4U) {
            continuation_count = 3U;
            if (lead == 0xF0U) {
                minimum = 0x90U;
            } else if (lead == 0xF4U) {
                maximum = 0x8FU;
            }
        } else {
            return false;
        }
        if (index + continuation_count > length || bytes[index] < minimum ||
            bytes[index] > maximum) {
            return false;
        }
        for (size_t count = 0U; count < continuation_count; ++count) {
            if ((bytes[index++] & 0xC0U) != 0x80U) {
                return false;
            }
        }
    }
    return true;
}

static bool append_byte(char *buffer, size_t capacity, size_t *length, char value) {
    if (buffer == NULL || length == NULL || *length + 1U >= capacity) {
        return false;
    }
    buffer[(*length)++] = value;
    buffer[*length] = '\0';
    return true;
}

static bool append_text(char *buffer, size_t capacity, size_t *length, const char *text) {
    size_t bytes;

    if (buffer == NULL || length == NULL || text == NULL) {
        return false;
    }
    bytes = strlen(text);
    if (*length + bytes >= capacity) {
        return false;
    }
    (void)memcpy(&buffer[*length], text, bytes);
    *length += bytes;
    buffer[*length] = '\0';
    return true;
}

static bool append_hex_escape(char *buffer, size_t capacity, size_t *length, uint8_t value) {
    static const char hex[] = "0123456789abcdef";

    return append_byte(buffer, capacity, length, '\\') &&
           append_byte(buffer, capacity, length, 'u') &&
           append_byte(buffer, capacity, length, '0') &&
           append_byte(buffer, capacity, length, '0') &&
           append_byte(buffer, capacity, length, hex[value >> 4U]) &&
           append_byte(buffer, capacity, length, hex[value & 0x0FU]);
}

static bool append_json_string(char *buffer, size_t capacity, size_t *length, const uint8_t *text,
                               size_t text_bytes) {
    if (!append_byte(buffer, capacity, length, '"')) {
        return false;
    }
    for (size_t index = 0U; index < text_bytes; ++index) {
        const uint8_t value = text[index];
        if (value == '"' || value == '\\') {
            if (!append_byte(buffer, capacity, length, '\\') ||
                !append_byte(buffer, capacity, length, (char)value)) {
                return false;
            }
        } else if (value < 0x20U) {
            if (!append_hex_escape(buffer, capacity, length, value)) {
                return false;
            }
        } else if (!append_byte(buffer, capacity, length, (char)value)) {
            return false;
        }
    }
    return append_byte(buffer, capacity, length, '"');
}

static bool build_request(const companion_s3_online_ai_provider_t *provider,
                          const companion_s3_online_ai_request_t *request, uint8_t *buffer,
                          size_t capacity, size_t *length) {
    if (provider == NULL || request == NULL || buffer == NULL || length == NULL) {
        return false;
    }
    *length = 0U;
    buffer[0] = '\0';
    if (!append_text((char *)buffer, capacity, length, "{\"model\":")) {
        return false;
    }
    if (!append_json_string((char *)buffer, capacity, length, (const uint8_t *)provider->model_id,
                            strlen(provider->model_id)) ||
        !append_text(
            (char *)buffer, capacity, length,
            ",\"messages\":[{\"role\":\"system\",\"content\":"
            "\"Return one JSON object with exactly reply and intent. Intent must be "
            "none, stop, dance, look_at, move_linear, turn, pose, speak, "
            "photo_request, status_request, or home_request. Use none unless the user "
            "explicitly requests that device action.\"},{\"role\":\"user\",\"content\":") ||
        !append_json_string((char *)buffer, capacity, length, (const uint8_t *)request->prompt,
                            request->prompt_bytes) ||
        !append_text((char *)buffer, capacity, length, "}],\"max_tokens\":")) {
        return false;
    }
    {
        char digits[6U];
        const int written = snprintf(digits, sizeof(digits), "%u", request->max_output_tokens);
        if (written <= 0 || (size_t)written >= sizeof(digits) ||
            !append_text((char *)buffer, capacity, length, digits)) {
            return false;
        }
    }
    return append_text((char *)buffer, capacity, length, ",\"temperature\":0.4}");
}

static int hex_value(uint8_t value) {
    if (value >= '0' && value <= '9') {
        return (int)(value - '0');
    }
    if (value >= 'a' && value <= 'f') {
        return (int)(value - 'a' + 10U);
    }
    if (value >= 'A' && value <= 'F') {
        return (int)(value - 'A' + 10U);
    }
    return -1;
}

static bool append_codepoint(char *output, size_t capacity, size_t *length, uint32_t codepoint) {
    if (codepoint <= 0x7FU) {
        return append_byte(output, capacity, length, (char)codepoint);
    }
    if (codepoint <= 0x7FFU) {
        return append_byte(output, capacity, length, (char)(0xC0U | (codepoint >> 6U))) &&
               append_byte(output, capacity, length, (char)(0x80U | (codepoint & 0x3FU)));
    }
    if (codepoint <= 0xFFFFU) {
        return append_byte(output, capacity, length, (char)(0xE0U | (codepoint >> 12U))) &&
               append_byte(output, capacity, length, (char)(0x80U | ((codepoint >> 6U) & 0x3FU))) &&
               append_byte(output, capacity, length, (char)(0x80U | (codepoint & 0x3FU)));
    }
    return append_byte(output, capacity, length, (char)(0xF0U | (codepoint >> 18U))) &&
           append_byte(output, capacity, length, (char)(0x80U | ((codepoint >> 12U) & 0x3FU))) &&
           append_byte(output, capacity, length, (char)(0x80U | ((codepoint >> 6U) & 0x3FU))) &&
           append_byte(output, capacity, length, (char)(0x80U | (codepoint & 0x3FU)));
}

static bool decode_content(const uint8_t *response, size_t response_bytes, char *output,
                           size_t output_capacity, size_t *output_bytes) {
    static const char key[] = "\"content\"";
    const uint8_t *key_at;
    const uint8_t *cursor;
    const uint8_t *end;
    size_t length = 0U;

    if (response == NULL || output == NULL || output_bytes == NULL || response_bytes == 0U) {
        return false;
    }
    key_at = (const uint8_t *)strstr((const char *)response, key);
    if (key_at == NULL) {
        return false;
    }
    cursor = key_at + strlen(key);
    end = response + response_bytes;
    while (cursor < end &&
           (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n')) {
        ++cursor;
    }
    if (cursor >= end || *cursor++ != ':') {
        return false;
    }
    while (cursor < end &&
           (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n')) {
        ++cursor;
    }
    if (cursor >= end || *cursor++ != '"') {
        return false;
    }
    output[0] = '\0';
    while (cursor < end) {
        const uint8_t value = *cursor++;
        if (value == '"') {
            if (length == 0U || !valid_utf8((const uint8_t *)output, length)) {
                return false;
            }
            *output_bytes = length;
            return true;
        }
        if (value != '\\') {
            if (!append_byte(output, output_capacity, &length, (char)value)) {
                return false;
            }
            continue;
        }
        if (cursor >= end) {
            return false;
        }
        switch (*cursor++) {
        case '"':
        case '\\':
        case '/':
            if (!append_byte(output, output_capacity, &length, (char)cursor[-1])) {
                return false;
            }
            break;
        case 'b':
            if (!append_byte(output, output_capacity, &length, '\b')) {
                return false;
            }
            break;
        case 'f':
            if (!append_byte(output, output_capacity, &length, '\f')) {
                return false;
            }
            break;
        case 'n':
            if (!append_byte(output, output_capacity, &length, '\n')) {
                return false;
            }
            break;
        case 'r':
            if (!append_byte(output, output_capacity, &length, '\r')) {
                return false;
            }
            break;
        case 't':
            if (!append_byte(output, output_capacity, &length, '\t')) {
                return false;
            }
            break;
        case 'u': {
            uint32_t codepoint = 0U;
            for (size_t digit = 0U; digit < 4U; ++digit) {
                int value_hex;
                if (cursor >= end || (value_hex = hex_value(*cursor++)) < 0) {
                    return false;
                }
                codepoint = (codepoint << 4U) | (uint32_t)value_hex;
            }
            if ((codepoint >= 0xD800U && codepoint <= 0xDFFFU) ||
                !append_codepoint(output, output_capacity, &length, codepoint)) {
                return false;
            }
            break;
        }
        default:
            return false;
        }
    }
    return false;
}

typedef struct {
    const uint8_t *current;
    const uint8_t *end;
} structured_parser_t;

typedef enum {
    STRUCTURED_REPLY_NOT_PRESENT = 0,
    STRUCTURED_REPLY_VALID,
    STRUCTURED_REPLY_INVALID
} structured_reply_result_t;

static void structured_skip_whitespace(structured_parser_t *parser) {
    while (parser != NULL && parser->current < parser->end &&
           (*parser->current == ' ' || *parser->current == '\t' || *parser->current == '\r' ||
            *parser->current == '\n')) {
        ++parser->current;
    }
}

static bool structured_take(structured_parser_t *parser, uint8_t expected) {
    if (parser == NULL || parser->current >= parser->end || *parser->current != expected) {
        return false;
    }
    ++parser->current;
    return true;
}

static bool structured_string(structured_parser_t *parser, char *output, size_t capacity,
                              size_t *output_bytes) {
    size_t length = 0U;

    if (parser == NULL || output == NULL || output_bytes == NULL || capacity < 2U ||
        !structured_take(parser, '"')) {
        return false;
    }
    output[0] = '\0';
    while (parser->current < parser->end) {
        const uint8_t value = *parser->current++;

        if (value == '"') {
            if (!valid_utf8((const uint8_t *)output, length)) {
                return false;
            }
            *output_bytes = length;
            return true;
        }
        if (value < 0x20U) {
            return false;
        }
        if (value != '\\') {
            if (!append_byte(output, capacity, &length, (char)value)) {
                return false;
            }
            continue;
        }
        if (parser->current >= parser->end) {
            return false;
        }
        switch (*parser->current++) {
        case '"':
        case '\\':
        case '/':
            if (!append_byte(output, capacity, &length, (char)parser->current[-1])) {
                return false;
            }
            break;
        case 'b':
            if (!append_byte(output, capacity, &length, '\b')) {
                return false;
            }
            break;
        case 'f':
            if (!append_byte(output, capacity, &length, '\f')) {
                return false;
            }
            break;
        case 'n':
            if (!append_byte(output, capacity, &length, '\n')) {
                return false;
            }
            break;
        case 'r':
            if (!append_byte(output, capacity, &length, '\r')) {
                return false;
            }
            break;
        case 't':
            if (!append_byte(output, capacity, &length, '\t')) {
                return false;
            }
            break;
        case 'u': {
            uint32_t codepoint = 0U;
            for (size_t digit = 0U; digit < 4U; ++digit) {
                int decoded;
                if (parser->current >= parser->end ||
                    (decoded = hex_value(*parser->current++)) < 0) {
                    return false;
                }
                codepoint = (codepoint << 4U) | (uint32_t)decoded;
            }
            if ((codepoint >= 0xD800U && codepoint <= 0xDFFFU) ||
                !append_codepoint(output, capacity, &length, codepoint)) {
                return false;
            }
            break;
        }
        default:
            return false;
        }
    }
    return false;
}

static bool intent_from_token(const char *token, companion_intent_t *intent,
                              bool *requires_u5_arbitration) {
    static const struct {
        const char *token;
        companion_intent_t intent;
    } mappings[] = {
        {"stop", COMPANION_INTENT_STOP},
        {"dance", COMPANION_INTENT_DANCE},
        {"look_at", COMPANION_INTENT_LOOK_AT},
        {"move_linear", COMPANION_INTENT_MOVE_LINEAR},
        {"turn", COMPANION_INTENT_TURN},
        {"pose", COMPANION_INTENT_POSE},
        {"speak", COMPANION_INTENT_SPEAK},
        {"photo_request", COMPANION_INTENT_PHOTO_REQUEST},
        {"status_request", COMPANION_INTENT_STATUS_REQUEST},
        {"home_request", COMPANION_INTENT_HOME_REQUEST},
    };

    if (token == NULL || intent == NULL || requires_u5_arbitration == NULL) {
        return false;
    }
    if (strcmp(token, "none") == 0) {
        *intent = COMPANION_INTENT_STOP;
        *requires_u5_arbitration = false;
        return true;
    }
    for (size_t index = 0U; index < sizeof(mappings) / sizeof(mappings[0]); ++index) {
        if (strcmp(token, mappings[index].token) == 0) {
            *intent = mappings[index].intent;
            *requires_u5_arbitration = true;
            return true;
        }
    }
    return false;
}

static structured_reply_result_t parse_structured_reply(const char *content, size_t content_bytes,
                                                        companion_s3_online_ai_reply_t *reply) {
    structured_parser_t parser;
    char key[16U];
    char intent_token[24U];
    size_t key_bytes;
    size_t value_bytes;
    bool reply_seen = false;
    bool intent_seen = false;

    if (content == NULL || reply == NULL || content_bytes == 0U) {
        return STRUCTURED_REPLY_INVALID;
    }
    parser = (structured_parser_t){
        .current = (const uint8_t *)content,
        .end = (const uint8_t *)content + content_bytes,
    };
    structured_skip_whitespace(&parser);
    if (parser.current >= parser.end || *parser.current != '{') {
        return STRUCTURED_REPLY_NOT_PRESENT;
    }
    ++parser.current;
    for (;;) {
        structured_skip_whitespace(&parser);
        if (parser.current >= parser.end || *parser.current == '}') {
            return STRUCTURED_REPLY_INVALID;
        }
        if (!structured_string(&parser, key, sizeof(key), &key_bytes) || key_bytes == 0U) {
            return STRUCTURED_REPLY_INVALID;
        }
        structured_skip_whitespace(&parser);
        if (!structured_take(&parser, ':')) {
            return STRUCTURED_REPLY_INVALID;
        }
        structured_skip_whitespace(&parser);
        if (strcmp(key, "reply") == 0 && !reply_seen) {
            if (!structured_string(&parser, reply->text, sizeof(reply->text), &value_bytes) ||
                value_bytes == 0U || value_bytes > UINT16_MAX) {
                return STRUCTURED_REPLY_INVALID;
            }
            reply->text_bytes = (uint16_t)value_bytes;
            reply_seen = true;
        } else if (strcmp(key, "intent") == 0 && !intent_seen) {
            if (!structured_string(&parser, intent_token, sizeof(intent_token), &value_bytes) ||
                value_bytes == 0U) {
                return STRUCTURED_REPLY_INVALID;
            }
            intent_seen = true;
        } else {
            return STRUCTURED_REPLY_INVALID;
        }
        structured_skip_whitespace(&parser);
        if (structured_take(&parser, ',')) {
            continue;
        }
        if (!structured_take(&parser, '}')) {
            return STRUCTURED_REPLY_INVALID;
        }
        structured_skip_whitespace(&parser);
        if (parser.current != parser.end || !reply_seen || !intent_seen ||
            !intent_from_token(intent_token, &reply->intent, &reply->requires_u5_arbitration)) {
            return STRUCTURED_REPLY_INVALID;
        }
        return STRUCTURED_REPLY_VALID;
    }
}

bool companion_s3_online_ai_provider_init(companion_s3_online_ai_provider_t *provider,
                                          const companion_s3_online_ai_config_t *config) {
    size_t model_bytes;
    size_t path_bytes;

    if (provider == NULL || config == NULL || config->transport == NULL ||
        config->model_id == NULL || config->endpoint_path == NULL) {
        return false;
    }
    model_bytes = strlen(config->model_id);
    path_bytes = strlen(config->endpoint_path);
    if (model_bytes == 0U || model_bytes > COMPANION_S3_ONLINE_AI_MODEL_ID_MAX ||
        path_bytes == 0U || path_bytes >= sizeof(provider->endpoint_path)) {
        return false;
    }
    (void)memset(provider, 0, sizeof(*provider));
    provider->context = config->context;
    provider->transport = config->transport;
    (void)memcpy(provider->model_id, config->model_id, model_bytes + 1U);
    (void)memcpy(provider->endpoint_path, config->endpoint_path, path_bytes + 1U);
    provider->initialized = true;
    return true;
}

companion_s3_online_ai_result_t
companion_s3_online_ai_provider_request(companion_s3_online_ai_provider_t *provider,
                                        const companion_s3_online_ai_request_t *request,
                                        companion_s3_online_ai_reply_t *reply) {
    size_t request_bytes = 0U;
    size_t response_bytes = 0U;
    size_t decoded_bytes = 0U;
    structured_reply_result_t structured;

    if (reply != NULL) {
        *reply = (companion_s3_online_ai_reply_t){
            .intent = COMPANION_INTENT_STOP,
        };
    }
    if (provider == NULL || request == NULL || reply == NULL || !provider->initialized ||
        request->request_id == 0U || request->prompt == NULL || request->prompt_bytes == 0U ||
        request->prompt_bytes > COMPANION_S3_ONLINE_AI_PROMPT_BYTES_MAX ||
        request->max_output_tokens == 0U || request->max_output_tokens > 512U ||
        request->deadline_ms == 0U ||
        !valid_utf8((const uint8_t *)request->prompt, request->prompt_bytes)) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_INVALID_INPUT);
    }
    if (!request->authenticated) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_AUTH_REQUIRED);
    }
    if (!request->network_online) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_OFFLINE_FALLBACK);
    }
    if (!build_request(provider, request, provider->request_workspace,
                       sizeof(provider->request_workspace), &request_bytes)) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_INVALID_INPUT);
    }
    if (!provider->transport(provider->context, provider->endpoint_path,
                             provider->request_workspace, request_bytes,
                             provider->response_workspace,
                             COMPANION_S3_ONLINE_AI_RESPONSE_BYTES_MAX, &response_bytes)) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_TRANSPORT_FAILED);
    }
    if (response_bytes == 0U || response_bytes > COMPANION_S3_ONLINE_AI_RESPONSE_BYTES_MAX) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_RESPONSE_TOO_LARGE);
    }
    provider->response_workspace[response_bytes] = '\0';
    if (!decode_content(provider->response_workspace, response_bytes, provider->decoded_workspace,
                        sizeof(provider->decoded_workspace), &decoded_bytes)) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_RESPONSE_INVALID);
    }
    if (decoded_bytes == 0U || decoded_bytes > UINT16_MAX) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_OUTPUT_TOO_LARGE);
    }
    structured = parse_structured_reply(provider->decoded_workspace, decoded_bytes, reply);
    if (structured == STRUCTURED_REPLY_INVALID) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_RESPONSE_INVALID);
    }
    if (structured == STRUCTURED_REPLY_NOT_PRESENT) {
        if (decoded_bytes > COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX) {
            return reject(COMPANION_S3_ONLINE_AI_REASON_OUTPUT_TOO_LARGE);
        }
        (void)memcpy(reply->text, provider->decoded_workspace, decoded_bytes + 1U);
        reply->text_bytes = (uint16_t)decoded_bytes;
        reply->intent = COMPANION_INTENT_STOP;
        reply->requires_u5_arbitration = false;
    }
    if (reply->text_bytes == 0U || reply->text_bytes > COMPANION_S3_ONLINE_AI_REPLY_BYTES_MAX) {
        return reject(COMPANION_S3_ONLINE_AI_REASON_OUTPUT_TOO_LARGE);
    }
    reply->valid = true;
    return (companion_s3_online_ai_result_t){
        .accepted = true,
        .reason = COMPANION_S3_ONLINE_AI_REASON_OK,
    };
}
