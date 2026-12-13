#include "s3_cota_remote_bridge.h"
#include "cJSON.h"
#include "mbedtls/base64.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned attempts;
static int outcome = 200;
static size_t response_bytes = 2U;
static int execute(void *context, const s3_cota_remote_request_t *request, char *response,
                   size_t capacity, size_t *used) {
    (void)context;
    ++attempts;
    assert(strcmp(request->path, "/api/v1/status") == 0 ||
           strcmp(request->path, "/api/v1/ota/package") == 0);
    if (request->body_bytes != 0U) {
        assert(request->body_bytes == 4096U);
        for (size_t i = 0U; i < request->body_bytes; ++i)
            assert(request->body[i] == 0x5aU);
    }
    memset(response, 'a', capacity);
    *used = response_bytes;
    return outcome;
}
static char *make_command(const char *id, const char *method, const char *path, const char *headers,
                          const char *encoded) {
    char *json = calloc(1U, S3_COTA_REMOTE_JSON_BYTES + 1U);
    assert(json != NULL);
    const int length =
        snprintf(json, S3_COTA_REMOTE_JSON_BYTES + 1U,
                 "{\"id\":\"%s\",\"method\":\"%s\",\"path\":\"%s\",\"headers\":%s,\"body\":\"%s\"}",
                 id, method, path, headers, encoded);
    assert(length > 0 && length <= (int)S3_COTA_REMOTE_JSON_BYTES);
    return json;
}
static bool run(s3_cota_remote_state_t *state, const char *json) {
    return s3_cota_remote_execute(state, json, strlen(json), execute, NULL);
}
int main(void) {
    const char *nonce = "33333333333333333333333333333333";
    const char *url = "https://relay.example.com";
    s3_cota_pair_record_t pair = {.generation = 7U};
    memset(pair.key, 0x11, sizeof(pair.key));
    memset(pair.s3_mac, 0x22, sizeof(pair.s3_mac));
    memset(pair.u5_uid, 0x44, sizeof(pair.u5_uid));
    assert(s3_cota_auth_pair_key_id(pair.key, pair.key_id));
    char token[65], other[65];
    assert(s3_cota_remote_token(&pair, url, nonce, token));
    /* Independent Python hashlib/HMAC known vector, no production material. */
    assert(strcmp(token, "c78dbb7df1c2a33c4237c609340ce2db1ebd62bd124a59c3b21c5627c7bc1b0d") == 0);
    ++pair.generation;
    assert(s3_cota_remote_token(&pair, url, nonce, other) && strcmp(token, other) != 0);
    assert(s3_cota_remote_token(&pair, "https://other.example.com", nonce, other) &&
           strcmp(token, other) != 0);
    const char *bad_urls[] = {"http://relay.example.com", "https://a..com",  "https://a-.com",
                              "https://-a.com",           "https://a.com/",  "https://a.com?a",
                              "https://a.com:443",        "https://a@b.com", "https://a.com/%2e",
                              "https://localhost",        "https://.a.com"};
    for (size_t i = 0U; i < sizeof(bad_urls) / sizeof(bad_urls[0]); ++i)
        assert(!s3_cota_remote_endpoint_valid(bad_urls[i], nonce));
    assert(!s3_cota_remote_endpoint_valid(url, "not-a-nonce"));
    assert(!s3_cota_remote_header_allowed("Authorization", "Bearer bad"));
    assert(s3_cota_remote_header_allowed("X-Companion-Administrator-Pairing-Code", "12345678"));
    assert(!s3_cota_remote_header_allowed("X-Companion-Administrator-Pairing-Code", "1234567x"));
    assert(!s3_cota_remote_header_allowed("X-Companion-Session-Id", "1\r\nInjected: 1"));
    assert(!s3_cota_remote_header_allowed("X-Companion-Session-Id", "4294967296"));
    assert(s3_cota_remote_header_allowed("X-Companion-Session-Id", "4294967295"));
    s3_cota_remote_header_t pull_headers[] = {
        {"X-Companion-Session-Id", "123"},
        {"X-Cota-Size", "9000"},
        {"X-Cota-Sha256", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
        {"X-Cota-Offset", "0"},
    };
    s3_cota_remote_request_t pull_request = {
        .method = "POST",
        .path = "/api/v1/ota/package",
        .headers = {pull_headers[0], pull_headers[1], pull_headers[2], pull_headers[3]},
        .header_count = sizeof(pull_headers) / sizeof(pull_headers[0]),
    };
    assert(s3_cota_remote_package_pull_requested(&pull_request));
    pull_request.headers[3] = (s3_cota_remote_header_t){"Content-Type", "application/json"};
    pull_request.header_count = 4U;
    assert(!s3_cota_remote_package_pull_requested(&pull_request));
    pull_request.headers[3] = pull_headers[3];
    pull_request.header_count = 5U;
    pull_request.headers[4] = (s3_cota_remote_header_t){"Content-Type", "application/json"};
    assert(!s3_cota_remote_package_pull_requested(&pull_request));
    pull_request.header_count = 4U;
    pull_request.headers[3].value = "1";
    assert(!s3_cota_remote_package_pull_requested(&pull_request));
    pull_request.headers[3].value = "0";
    pull_request.body_bytes = 1U;
    assert(!s3_cota_remote_package_pull_requested(&pull_request));
    const char *id1 = "11111111111111111111111111111111", *id2 = "22222222222222222222222222222222";
    s3_cota_remote_state_t *state = calloc(1U, sizeof(*state));
    assert(state != NULL);
    char *json = make_command(id1, "GET", "/api/v1/status", "{}", "");
    assert(run(state, json) && attempts == 1U);
    assert(run(state, json) && attempts == 1U); /* Lost result ACK: no repeat effect. */
    cJSON *reply = cJSON_Parse(state->reply);
    assert(reply != NULL && cJSON_GetObjectItemCaseSensitive(reply, "status")->valueint == 200);
    cJSON_Delete(reply);
    free(json);
    json = make_command(id1, "GET", "/api/v1/home", "{}", "");
    assert(!run(state, json) && attempts == 1U); /* Same ID, changed operation rejected. */
    free(json);
    const char *bad_json[] = {
        "{\"id\":\"11111111111111111111111111111111\",\"id\":\"22222222222222222222222222222222\","
        "\"method\":\"GET\",\"path\":\"/api/v1/status\",\"headers\":{},\"body\":\"\"}",
        "{\"id\":\"11111111111111111111111111111111\",\"method\":\"GET\\u0000POST\",\"path\":\"/"
        "api/v1/status\",\"headers\":{},\"body\":\"\"}"};
    for (size_t i = 0U; i < sizeof(bad_json) / sizeof(bad_json[0]); ++i)
        assert(!run(state, bad_json[i]));
    const char *bad_paths[] = {"/api/v1/status?x", "/api/v1/ota/install/", "http://evil.com",
                               "/api/v1/face/enroll-admin", "/api/v1/wifi/config"};
    for (size_t i = 0U; i < sizeof(bad_paths) / sizeof(bad_paths[0]); ++i) {
        json = make_command(id2, "GET", bad_paths[i], "{}", "");
        assert(!run(state, json));
        free(json);
    }
    json = make_command(id2, "GET", "/api/v1/status",
                        "{\"X-Cota-Size\":\"1\",\"X-Cota-Size\":\"2\"}", "");
    assert(!run(state, json));
    free(json);
    json = make_command(id2, "GET", "/api/v1/status", "{}", "$$$");
    assert(!run(state, json));
    free(json);
    assert(attempts == 1U);
    uint8_t payload[4097];
    memset(payload, 0x5a, sizeof(payload));
    uint8_t encoded[5500];
    size_t written;
    assert(mbedtls_base64_encode(encoded, sizeof(encoded), &written, payload, 4097U) == 0);
    json = make_command(id2, "PUT", "/api/v1/ota/package", "{}", (const char *)encoded);
    assert(!run(state, json));
    free(json);
    assert(mbedtls_base64_encode(encoded, sizeof(encoded), &written, payload, 4096U) == 0);
    json = make_command(id2, "PUT", "/api/v1/ota/package", "{\"X-Companion-Session-Id\":\"123\"}",
                        (const char *)encoded);
    response_bytes = 8192U;
    assert(run(state, json) && attempts == 2U);
    assert(state->reply_bytes < sizeof(state->reply));
    for (size_t i = 0U; i < sizeof(state->body); ++i)
        assert(state->body[i] == 0U);
    assert(run(state, json) && attempts == 2U);
    free(json);
    json = make_command("33333333333333333333333333333333", "GET", "/api/v1/status", "{}", "");
    outcome = 599;
    assert(run(state, json) && attempts == 3U && strstr(state->reply, "599") != NULL);
    assert(run(state, json) && attempts == 3U);
    free(json);
    json = make_command("44444444444444444444444444444444", "GET", "/api/v1/status", "{}", "");
    outcome = 200;
    response_bytes = 8193U;
    assert(run(state, json) && attempts == 4U && strstr(state->reply, "599") != NULL);
    assert(run(state, json) && attempts == 4U);
    free(json);
    free(state);
    puts("PASS: actual HMAC vector, endpoint/route/header boundaries, real cJSON duplicate/NUL "
         "rejection,4096-byte upload,8192-byte response, lost ACK replay,uncertain-effect "
         "retention");
    return 0;
}
