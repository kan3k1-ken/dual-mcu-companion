#include "espclaw_wechat_http_request.h"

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
} string_t;

static void skip(cursor_t *c) {
    while (c->offset < c->length && (c->bytes[c->offset] == ' ' || c->bytes[c->offset] == '\t' ||
                                     c->bytes[c->offset] == '\r' || c->bytes[c->offset] == '\n'))
        ++c->offset;
}
static bool take(cursor_t *c, uint8_t ch) {
    if (c == NULL || c->offset >= c->length || c->bytes[c->offset] != ch)
        return false;
    ++c->offset;
    return true;
}
static bool string_value(cursor_t *c, string_t *s) {
    size_t start;
    if (c == NULL || s == NULL || !take(c, '"'))
        return false;
    start = c->offset;
    while (c->offset < c->length) {
        uint8_t ch = c->bytes[c->offset];
        if (ch == '"') {
            s->bytes = c->bytes + start;
            s->length = c->offset - start;
            ++c->offset;
            return s->length != 0U;
        }
        if (ch < 0x20U || ch == '\\')
            return false;
        ++c->offset;
    }
    return false;
}
static bool equal(string_t s, const char *literal) {
    size_t n = strlen(literal);
    return s.length == n && memcmp(s.bytes, literal, n) == 0;
}
static bool copy_value(char *dst, size_t cap, string_t s) {
    if (dst == NULL || s.length == 0U || s.length >= cap)
        return false;
    memcpy(dst, s.bytes, s.length);
    dst[s.length] = '\0';
    return true;
}
static bool u32_value(cursor_t *c, uint32_t *out) {
    uint32_t value = 0U;
    if (c == NULL || out == NULL || c->offset >= c->length || c->bytes[c->offset] < '1' ||
        c->bytes[c->offset] > '9')
        return false;
    while (c->offset < c->length && c->bytes[c->offset] >= '0' && c->bytes[c->offset] <= '9') {
        uint32_t d = c->bytes[c->offset++] - '0';
        if (value > (UINT32_MAX - d) / 10U)
            return false;
        value = value * 10U + d;
    }
    *out = value;
    return true;
}

bool companion_s3_espclaw_wechat_http_parse_config(const uint8_t *body, size_t length,
                                                   companion_s3_espclaw_wechat_http_config_t *out) {
    enum { BASE = 1U, TOKEN = 2U, CERT = 4U, TIMEOUT = 8U };
    cursor_t c;
    companion_s3_espclaw_wechat_http_config_t candidate = {0};
    uint32_t seen = 0U;
    if (body == NULL || out == NULL || length == 0U ||
        length > COMPANION_S3_ESPCLAW_WECHAT_HTTP_BODY_CAPACITY)
        return false;
    c = (cursor_t){body, length, 0U};
    skip(&c);
    if (!take(&c, '{'))
        return false;
    for (;;) {
        string_t key, value;
        uint32_t member;
        skip(&c);
        if (!string_value(&c, &key))
            return false;
        skip(&c);
        if (!take(&c, ':'))
            return false;
        skip(&c);
        if (equal(key, "base_url"))
            member = BASE;
        else if (equal(key, "bot_token"))
            member = TOKEN;
        else if (equal(key, "server_cert_pem"))
            member = CERT;
        else if (equal(key, "timeout_ms"))
            member = TIMEOUT;
        else
            return false;
        if ((seen & member) != 0U)
            return false;
        seen |= member;
        if (member == TIMEOUT) {
            if (!u32_value(&c, &candidate.timeout_ms))
                return false;
        } else {
            if (!string_value(&c, &value) ||
                (member == BASE ? !copy_value(candidate.base_url, sizeof(candidate.base_url), value)
                 : member == TOKEN
                     ? !copy_value(candidate.bot_token, sizeof(candidate.bot_token), value)
                     : !copy_value(candidate.server_cert_pem, sizeof(candidate.server_cert_pem),
                                   value)))
                return false;
        }
        skip(&c);
        if (take(&c, '}'))
            break;
        if (!take(&c, ','))
            return false;
    }
    skip(&c);
    if (c.offset != c.length || (seen & (BASE | TOKEN | CERT)) != (BASE | TOKEN | CERT) ||
        ((seen & TIMEOUT) != 0U && candidate.timeout_ms == 0U))
        return false;
    if ((seen & TIMEOUT) == 0U)
        candidate.timeout_ms = 30000U;
    *out = candidate;
    return true;
}
