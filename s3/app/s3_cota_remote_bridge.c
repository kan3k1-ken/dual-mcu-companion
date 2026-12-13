#include "s3_cota_remote_bridge.h"
#include "mbedtls/md.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha256.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static bool lower_hex(const char *value, size_t count) {
    if (value == NULL || strlen(value) != count)
        return false;
    for (size_t i = 0U; i < count; ++i)
        if (!((value[i] >= '0' && value[i] <= '9') || (value[i] >= 'a' && value[i] <= 'f')))
            return false;
    return true;
}

bool s3_cota_remote_id_valid(const char *id) { return lower_hex(id, 32U); }

bool s3_cota_remote_endpoint_valid(const char *url, const char *nonce_hex) {
    if (url == NULL || !lower_hex(nonce_hex, 32U) || strlen(url) > S3_COTA_REMOTE_URL_BYTES ||
        strncmp(url, "https://", 8U) != 0 || url[8] == '\0')
        return false;
    const char *host = url + 8U;
    const char *end = strchr(host, '/');
    if (end == NULL)
        end = host + strlen(host);
    bool dotted = false;
    size_t label = 0U;
    for (const char *p = host; p < end; ++p) {
        if (*p == '.') {
            if (label == 0U || p[-1] == '-')
                return false;
            dotted = true;
            label = 0U;
        } else if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-') ||
                   (label == 0U && *p == '-') || ++label > 63U)
            return false;
    }
    if (!dotted || host == end || *host == '.' || end[-1] == '.' || end[-1] == '-' ||
        url[strlen(url) - 1U] == '/')
        return false;
    for (const char *p = end; *p != '\0'; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
              *p == '/' || *p == '-' || *p == '_'))
            return false;
    return true;
}

bool s3_cota_remote_token(const s3_cota_pair_record_t *pair, const char *url, const char *nonce_hex,
                          char token_hex[65]) {
    static const char domain[] = "COTA-REMOTE-TRANSPORT-V1";
    static const char hex[] = "0123456789abcdef";
    uint8_t message[sizeof(domain) + 4U + 6U + 12U + 16U + S3_COTA_REMOTE_URL_BYTES];
    uint8_t digest[32];
    size_t used = sizeof(domain);
    if (token_hex == NULL)
        return false;
    memset(token_hex, 0, 65U);
    if (!s3_cota_auth_pair_record_valid(pair) || !s3_cota_remote_endpoint_valid(url, nonce_hex))
        return false;
    memcpy(message, domain, sizeof(domain));
    for (unsigned i = 0U; i < 4U; ++i)
        message[used++] = (uint8_t)(pair->generation >> (8U * i));
    memcpy(message + used, pair->s3_mac, sizeof(pair->s3_mac));
    used += sizeof(pair->s3_mac);
    memcpy(message + used, pair->u5_uid, sizeof(pair->u5_uid));
    used += sizeof(pair->u5_uid);
    for (size_t i = 0U; i < 32U; i += 2U) {
        const char *high = strchr(hex, nonce_hex[i]);
        const char *low = strchr(hex, nonce_hex[i + 1U]);
        message[used++] = (uint8_t)(((size_t)(high - hex) << 4U) | (size_t)(low - hex));
    }
    const size_t url_bytes = strlen(url);
    memcpy(message + used, url, url_bytes);
    used += url_bytes;
    const bool ok = mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), pair->key,
                                    sizeof(pair->key), message, used, digest) == 0;
    if (ok)
        for (size_t i = 0U; i < sizeof(digest); ++i) {
            token_hex[i * 2U] = hex[digest[i] >> 4U];
            token_hex[i * 2U + 1U] = hex[digest[i] & 15U];
        }
    memset(digest, 0, sizeof(digest));
    memset(message, 0, sizeof(message));
    return ok;
}

bool s3_cota_remote_route_allowed(const char *method, const char *path, size_t body_bytes) {
    if (method == NULL || path == NULL || body_bytes > S3_COTA_REMOTE_BODY_BYTES)
        return false;
    const bool get = strcmp(method, "GET") == 0;
    const bool post = strcmp(method, "POST") == 0;
    if (strcmp(path, "/api/v1/session/pairing") == 0)
        return post && body_bytes == 0U;
    if (strcmp(path, "/api/v1/session") == 0)
        return post && body_bytes != 0U;
    if (strcmp(path, "/api/v1/status") == 0 || strcmp(path, "/api/v1/home") == 0)
        return get && body_bytes == 0U;
    if (strcmp(path, "/api/v1/ota/package") == 0)
        return (strcmp(method, "PUT") == 0 && body_bytes != 0U) ||
               ((get || post || strcmp(method, "DELETE") == 0) && body_bytes == 0U);
    if (strcmp(path, "/api/v1/ota/select") == 0 || strcmp(path, "/api/v1/ota/install") == 0)
        return post && body_bytes == 0U;
    return strcmp(path, "/api/v1/ota/trust/reaffirm") == 0 && post && body_bytes != 0U &&
           body_bytes <= 470U;
}

bool s3_cota_remote_header_allowed(const char *name, const char *value) {
    if (name == NULL || value == NULL)
        return false;
    if (strcmp(name, "Content-Type") == 0)
        return strcmp(value, "application/json") == 0 ||
               strcmp(value, "application/octet-stream") == 0;
    if (strcmp(name, "X-Cota-Sha256") == 0)
        return lower_hex(value, 64U);
    if (strcmp(name, "X-Companion-Administrator-Pairing-Code") == 0) {
        if (strlen(value) != 8U)
            return false;
        for (size_t i = 0U; i < 8U; ++i)
            if (value[i] < '0' || value[i] > '9')
                return false;
        return true;
    }
    if (strcmp(name, "X-Companion-Session-Id") != 0 && strcmp(name, "X-Cota-Size") != 0 &&
        strcmp(name, "X-Cota-Offset") != 0)
        return false;
    const size_t size = strlen(value);
    if (size == 0U || size > 10U)
        return false;
    uint32_t number = 0U;
    for (size_t i = 0U; i < size; ++i) {
        if (value[i] < '0' || value[i] > '9' ||
            number > (UINT32_MAX - (uint32_t)(value[i] - '0')) / 10U)
            return false;
        number = number * 10U + (uint32_t)(value[i] - '0');
    }
    return true;
}

static const char *request_header(const s3_cota_remote_request_t *request, const char *name) {
    for (size_t i = 0U; i < request->header_count; ++i)
        if (strcmp(request->headers[i].name, name) == 0)
            return request->headers[i].value;
    return NULL;
}

bool s3_cota_remote_package_pull_requested(const s3_cota_remote_request_t *request) {
    if (request == NULL || request->method == NULL || request->path == NULL ||
        strcmp(request->method, "POST") != 0 || strcmp(request->path, "/api/v1/ota/package") != 0 ||
        request->body_bytes != 0U || request->header_count != 4U) {
        return false;
    }
    const char *session = request_header(request, "X-Companion-Session-Id");
    const char *size = request_header(request, "X-Cota-Size");
    const char *digest = request_header(request, "X-Cota-Sha256");
    const char *pull_marker = request_header(request, "X-Cota-Offset");
    return session != NULL && size != NULL && digest != NULL && pull_marker != NULL &&
           strcmp(pull_marker, "0") == 0 &&
           s3_cota_remote_header_allowed("X-Companion-Session-Id", session) &&
           s3_cota_remote_header_allowed("X-Cota-Size", size) && lower_hex(digest, 64U);
}

static bool exact_command(const cJSON *object) {
    static const char *const names[] = {"id", "method", "path", "headers", "body"};
    unsigned seen = 0U;
    if (!cJSON_IsObject(object))
        return false;
    for (const cJSON *item = object->child; item != NULL; item = item->next) {
        unsigned bit = 0U;
        for (size_t i = 0U; i < sizeof(names) / sizeof(names[0]); ++i)
            if (strcmp(item->string, names[i]) == 0)
                bit = 1U << i;
        if (bit == 0U || (seen & bit) != 0U)
            return false;
        seen |= bit;
    }
    return seen == 31U;
}

bool s3_cota_remote_execute(s3_cota_remote_state_t *state, const char *json, size_t length,
                            s3_cota_remote_execute_t execute, void *context) {
    uint8_t digest[32];
    s3_cota_remote_request_t request = {0};
    bool ok = false;
    if (state == NULL || json == NULL || execute == NULL || length == 0U ||
        length > S3_COTA_REMOTE_JSON_BYTES || strlen(json) != length ||
        strstr(json, "\\u0000") != NULL ||
        mbedtls_sha256((const uint8_t *)json, length, digest, 0) != 0)
        return false;
    cJSON *object = cJSON_ParseWithLengthOpts(json, length + 1U, NULL, true);
    if (!exact_command(object))
        goto done;
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(object, "id");
    const cJSON *method = cJSON_GetObjectItemCaseSensitive(object, "method");
    const cJSON *path = cJSON_GetObjectItemCaseSensitive(object, "path");
    const cJSON *headers = cJSON_GetObjectItemCaseSensitive(object, "headers");
    const cJSON *encoded = cJSON_GetObjectItemCaseSensitive(object, "body");
    if (!cJSON_IsString(id) || !s3_cota_remote_id_valid(id->valuestring) ||
        !cJSON_IsString(method) || !cJSON_IsString(path) || !cJSON_IsString(encoded) ||
        !cJSON_IsObject(headers))
        goto done;
    for (const cJSON *item = headers->child; item != NULL; item = item->next) {
        if (request.header_count == 5U || !cJSON_IsString(item) ||
            !s3_cota_remote_header_allowed(item->string, item->valuestring))
            goto done;
        for (size_t i = 0U; i < request.header_count; ++i)
            if (strcmp(request.headers[i].name, item->string) == 0)
                goto done;
        request.headers[request.header_count++] =
            (s3_cota_remote_header_t){.name = item->string, .value = item->valuestring};
    }
    if (mbedtls_base64_decode(state->body, sizeof(state->body), &request.body_bytes,
                              (const uint8_t *)encoded->valuestring,
                              strlen(encoded->valuestring)) != 0 ||
        !s3_cota_remote_route_allowed(method->valuestring, path->valuestring, request.body_bytes))
        goto done;
    if (strcmp(state->last_id, id->valuestring) == 0) {
        ok = memcmp(state->last_digest, digest, sizeof(digest)) == 0 && state->reply_bytes != 0U;
        goto done;
    }
    request.id = id->valuestring;
    request.method = method->valuestring;
    request.path = path->valuestring;
    request.body = state->body;
    /* Persist an uncertain result before the callback. Even response encoding
     * failure must never turn an already attempted effect into a retry. */
    memcpy(state->last_id, request.id, sizeof(state->last_id));
    memcpy(state->last_digest, digest, sizeof(digest));
    state->reply_bytes =
        (size_t)snprintf(state->reply, sizeof(state->reply),
                         "{\"id\":\"%s\",\"status\":599,\"body\":\"\"}", request.id);
    size_t used = 0U, encoded_bytes = 0U;
    int status = execute(context, &request, state->response, S3_COTA_REMOTE_RESPONSE_BYTES, &used);
    ok = true;
    if (status < 100 || status > 599 || used > S3_COTA_REMOTE_RESPONSE_BYTES || status == 599)
        goto done;
    const int prefix = snprintf(state->reply, sizeof(state->reply),
                                "{\"id\":\"%s\",\"status\":%d,\"body\":\"", request.id, status);
    if (prefix <= 0 || (size_t)prefix >= sizeof(state->reply) ||
        mbedtls_base64_encode((uint8_t *)state->reply + prefix,
                              sizeof(state->reply) - (size_t)prefix - 3U, &encoded_bytes,
                              (const uint8_t *)state->response, used) != 0) {
        state->reply_bytes =
            (size_t)snprintf(state->reply, sizeof(state->reply),
                             "{\"id\":\"%s\",\"status\":599,\"body\":\"\"}", request.id);
        goto done;
    }
    state->reply_bytes = (size_t)prefix + encoded_bytes;
    memcpy(state->reply + state->reply_bytes, "\"}", 3U);
    state->reply_bytes += 2U;
done:
    memset(state->body, 0, sizeof(state->body));
    memset(state->response, 0, sizeof(state->response));
    cJSON_Delete(object);
    return ok;
}
