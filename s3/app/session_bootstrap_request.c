#include "session_bootstrap_request.h"

#include <string.h>

typedef struct {
    const uint8_t *current;
    const uint8_t *end;
} parser_t;

static void skip_whitespace(parser_t *parser) {
    while (parser->current < parser->end &&
           (*parser->current == ' ' || *parser->current == '\t' || *parser->current == '\r' ||
            *parser->current == '\n')) {
        ++parser->current;
    }
}

static bool take(parser_t *parser, uint8_t expected) {
    if (parser == NULL || parser->current >= parser->end || *parser->current != expected) {
        return false;
    }
    ++parser->current;
    return true;
}

static bool take_literal(parser_t *parser, const char *literal) {
    size_t length;

    if (parser == NULL || literal == NULL) {
        return false;
    }
    length = strlen(literal);
    if ((size_t)(parser->end - parser->current) < length ||
        memcmp(parser->current, literal, length) != 0) {
        return false;
    }
    parser->current += length;
    return true;
}

static bool parse_role(parser_t *parser, companion_role_t *role) {
    const uint8_t *value_start;
    size_t value_length;

    if (parser == NULL || role == NULL || !take(parser, '"')) {
        return false;
    }
    value_start = parser->current;
    while (parser->current < parser->end && *parser->current != '"') {
        /* Role names are fixed ASCII tokens. Escapes and control bytes are
         * rejected rather than normalized into an ambiguous identity. */
        if (*parser->current < 0x20U || *parser->current == '\\') {
            return false;
        }
        ++parser->current;
    }
    if (!take(parser, '"')) {
        return false;
    }
    value_length = (size_t)(parser->current - value_start - 1U);
    if (value_length == strlen("temporary_visitor") &&
        memcmp(value_start, "temporary_visitor", value_length) == 0) {
        *role = COMPANION_ROLE_TEMPORARY;
    } else if (value_length == strlen("authorized_member") &&
               memcmp(value_start, "authorized_member", value_length) == 0) {
        *role = COMPANION_ROLE_MEMBER;
    } else if (value_length == strlen("administrator") &&
               memcmp(value_start, "administrator", value_length) == 0) {
        *role = COMPANION_ROLE_ADMINISTRATOR;
    } else {
        return false;
    }
    return true;
}

bool companion_s3_session_bootstrap_parse_body(const uint8_t *body, size_t body_length,
                                               companion_s3_session_bootstrap_body_t *parsed) {
    parser_t parser;
    companion_role_t role = COMPANION_ROLE_UNKNOWN;

    if (body == NULL || parsed == NULL || body_length == 0U ||
        body_length > COMPANION_S3_SESSION_BOOTSTRAP_BODY_CAPACITY) {
        return false;
    }
    parser = (parser_t){.current = body, .end = body + body_length};
    skip_whitespace(&parser);
    if (!take(&parser, '{')) {
        return false;
    }
    skip_whitespace(&parser);
    if (!take(&parser, '"') || !take_literal(&parser, "role") || !take(&parser, '"')) {
        return false;
    }
    skip_whitespace(&parser);
    if (!take(&parser, ':')) {
        return false;
    }
    skip_whitespace(&parser);
    if (!parse_role(&parser, &role)) {
        return false;
    }
    skip_whitespace(&parser);
    if (!take(&parser, '}')) {
        return false;
    }
    skip_whitespace(&parser);
    if (parser.current != parser.end) {
        return false;
    }
    parsed->requested_role = role;
    return true;
}
