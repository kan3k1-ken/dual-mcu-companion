#include "cota_remote_bridge_target.h"
#include "s3_cota_remote_bridge.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cota_file.h"
#include "cJSON.h"
#include "sdkconfig.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef CONFIG_COMPANION_COTA_REMOTE_RELAY_URL
#define CONFIG_COMPANION_COTA_REMOTE_RELAY_URL ""
#endif
#ifndef CONFIG_COMPANION_COTA_REMOTE_RELAY_NONCE
#define CONFIG_COMPANION_COTA_REMOTE_RELAY_NONCE ""
#endif
typedef struct {
    char *bytes;
    size_t used, capacity;
    bool overflow;
} capture_t;
static const char *TAG = "cota_remote";
static atomic_bool enabled;
static bool created;
static char token[65], boot_id[33];
static char *command;
static s3_cota_remote_state_t *state;

static esp_err_t capture_event(esp_http_client_event_t *event) {
    capture_t *capture = event->user_data;
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len == 0)
        return ESP_OK;
    if (capture == NULL || event->data_len < 0 ||
        (size_t)event->data_len > capture->capacity - capture->used) {
        if (capture != NULL)
            capture->overflow = true;
        return ESP_FAIL;
    }
    memcpy(capture->bytes + capture->used, event->data, (size_t)event->data_len);
    capture->used += (size_t)event->data_len;
    capture->bytes[capture->used] = '\0';
    return ESP_OK;
}

/* Reuse one verified TLS connection during upload. Local effects never retry. */
static int remote_http(esp_http_client_handle_t *client, const char *suffix, const char *data,
                       size_t size, capture_t *capture) {
    char url[S3_COTA_REMOTE_URL_BYTES + 32U], authorization[80];
    const int n = snprintf(url, sizeof(url), "%s/v1/device/%s",
                           CONFIG_COMPANION_COTA_REMOTE_RELAY_URL, suffix);
    if (n <= 0 || (size_t)n >= sizeof(url))
        return 0;
    if (*client == NULL) {
        const esp_http_client_config_t config = {.url = url,
                                                 .timeout_ms = 15000,
                                                 .buffer_size = 1024,
                                                 .buffer_size_tx = 1024,
                                                 .keep_alive_enable = true,
                                                 .disable_auto_redirect = true,
                                                 .crt_bundle_attach = esp_crt_bundle_attach,
                                                 .event_handler = capture_event};
        *client = esp_http_client_init(&config);
    }
    if (*client == NULL)
        return 0;
    snprintf(authorization, sizeof(authorization), "Bearer %s", token);
    bool ok =
        esp_http_client_set_url(*client, url) == ESP_OK &&
        esp_http_client_set_user_data(*client, capture) == ESP_OK &&
        esp_http_client_set_method(*client, data == NULL ? HTTP_METHOD_GET : HTTP_METHOD_POST) ==
            ESP_OK &&
        esp_http_client_set_header(*client, "Authorization", authorization) == ESP_OK &&
        esp_http_client_set_header(*client, "X-Cota-Boot", boot_id) == ESP_OK &&
        esp_http_client_set_header(*client, "Content-Type", "application/json") == ESP_OK &&
        esp_http_client_set_post_field(*client, data == NULL ? "" : data, (int)size) == ESP_OK;
    ok = ok && esp_http_client_perform(*client) == ESP_OK && !capture->overflow;
    const int status = ok ? esp_http_client_get_status_code(*client) : 0;
    if (!ok) {
        esp_http_client_cleanup(*client);
        *client = NULL;
    }
    memset(authorization, 0, sizeof(authorization));
    return status;
}

static esp_http_client_method_t http_method(const char *method) {
    if (strcmp(method, "POST") == 0)
        return HTTP_METHOD_POST;
    if (strcmp(method, "PUT") == 0)
        return HTTP_METHOD_PUT;
    if (strcmp(method, "DELETE") == 0)
        return HTTP_METHOD_DELETE;
    return HTTP_METHOD_GET;
}

typedef struct {
    uint32_t received_bytes;
    uint32_t checked_bytes;
    uint32_t package_bytes;
    char state[16];
    bool received;
} package_status_t;

typedef struct {
    char etag[80];
    char content_range[96];
} package_headers_t;

static esp_err_t package_header_event(esp_http_client_event_t *event) {
    package_headers_t *headers = event->user_data;
    if (event->event_id != HTTP_EVENT_ON_HEADER || headers == NULL || event->header_key == NULL ||
        event->header_value == NULL)
        return ESP_OK;
    char *destination = NULL;
    size_t capacity = 0U;
    if (strcasecmp(event->header_key, "ETag") == 0) {
        destination = headers->etag;
        capacity = sizeof(headers->etag);
    } else if (strcasecmp(event->header_key, "Content-Range") == 0) {
        destination = headers->content_range;
        capacity = sizeof(headers->content_range);
    }
    if (destination != NULL) {
        const int length = snprintf(destination, capacity, "%s", event->header_value);
        if (length <= 0 || (size_t)length >= capacity)
            return ESP_FAIL;
    }
    return ESP_OK;
}

static const char *request_header_value(const s3_cota_remote_request_t *request, const char *name) {
    for (size_t i = 0U; i < request->header_count; ++i)
        if (strcmp(request->headers[i].name, name) == 0)
            return request->headers[i].value;
    return NULL;
}

static bool decimal_u32(const char *text, uint32_t *value) {
    if (text == NULL || value == NULL || text[0] == '\0' || strlen(text) > 10U)
        return false;
    uint32_t parsed = 0U;
    for (const char *cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9')
            return false;
        const uint32_t digit = (uint32_t)(*cursor - '0');
        if (parsed > (UINT32_MAX - digit) / 10U)
            return false;
        parsed = parsed * 10U + digit;
    }
    *value = parsed;
    return true;
}

static bool package_status_parse(const char *body, size_t body_bytes, package_status_t *status) {
    cJSON *root = cJSON_ParseWithLength(body, body_bytes);
    const cJSON *state_item = root == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(root, "state");
    const cJSON *received =
        root == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(root, "receivedBytes");
    const cJSON *checked =
        root == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(root, "checkedBytes");
    const cJSON *size =
        root == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(root, "packageBytes");
    const cJSON *reason = root == NULL ? NULL : cJSON_GetObjectItemCaseSensitive(root, "reason");
    bool ok = status != NULL && cJSON_IsString(state_item) && cJSON_IsString(reason) &&
              strcmp(reason->valuestring, "OK") == 0 && cJSON_IsNumber(received) &&
              cJSON_IsNumber(checked) && cJSON_IsNumber(size) && received->valuedouble >= 0.0 &&
              checked->valuedouble >= 0.0 && size->valuedouble >= 0.0 &&
              received->valuedouble <= UINT32_MAX && checked->valuedouble <= UINT32_MAX &&
              size->valuedouble <= UINT32_MAX;
    if (ok) {
        status->received_bytes = (uint32_t)received->valuedouble;
        status->checked_bytes = (uint32_t)checked->valuedouble;
        status->package_bytes = (uint32_t)size->valuedouble;
        ok = status->checked_bytes <= status->received_bytes &&
             status->received_bytes <= status->package_bytes;
        const int length =
            snprintf(status->state, sizeof(status->state), "%s", state_item->valuestring);
        ok = ok && length > 0 && (size_t)length < sizeof(status->state);
        status->received = ok && strcmp(status->state, "RECEIVED") == 0;
    }
    cJSON_Delete(root);
    return ok;
}

static int local_package_call(const s3_cota_remote_request_t *request, const char *method,
                              uint32_t offset, const uint8_t *body, size_t body_bytes,
                              package_status_t *status, char *response, size_t response_capacity,
                              size_t *response_bytes) {
    const char *session = request_header_value(request, "X-Companion-Session-Id");
    const char *size = request_header_value(request, "X-Cota-Size");
    const char *digest = request_header_value(request, "X-Cota-Sha256");
    char offset_text[11];
    const int offset_length =
        snprintf(offset_text, sizeof(offset_text), "%lu", (unsigned long)offset);
    if (session == NULL || size == NULL || digest == NULL || offset_length <= 0 ||
        (size_t)offset_length >= sizeof(offset_text))
        return 599;
    const char *names[] = {"X-Companion-Session-Id", "X-Cota-Size", "X-Cota-Sha256", "Content-Type",
                           "X-Cota-Offset"};
    const char *values[] = {session, size, digest, "application/octet-stream", offset_text};
    const size_t header_count = strcmp(method, "PUT") == 0 ? 5U : 3U;
    char url[128];
    if (snprintf(url, sizeof(url), "http://127.0.0.1/api/v1/ota/package") >= (int)sizeof(url))
        return 599;
    capture_t capture = {.bytes = response, .capacity = response_capacity};
    const esp_http_client_config_t config = {.url = url,
                                             .method = http_method(method),
                                             .timeout_ms = 15000,
                                             .buffer_size = 1024,
                                             .buffer_size_tx = 1024,
                                             .disable_auto_redirect = true,
                                             .event_handler = capture_event,
                                             .user_data = &capture};
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
        return 599;
    bool ok = true;
    for (size_t i = 0U; i < header_count; ++i)
        ok = ok && esp_http_client_set_header(client, names[i], values[i]) == ESP_OK;
    if (body_bytes != 0U)
        ok = ok && body != NULL &&
             esp_http_client_set_post_field(client, (const char *)body, (int)body_bytes) == ESP_OK;
    ok = ok && atomic_load(&enabled) && esp_http_client_perform(client) == ESP_OK &&
         !capture.overflow;
    const int result = ok ? esp_http_client_get_status_code(client) : 599;
    *response_bytes = capture.used;
    esp_http_client_cleanup(client);
    if (result != 200 && result != 202)
        return result;
    return package_status_parse(response, capture.used, status) ? result : 599;
}

static int package_pull(void *context, const s3_cota_remote_request_t *request, char *response,
                        size_t capacity, size_t *used) {
    (void)context;
    uint32_t package_bytes = 0U;
    const char *digest = request_header_value(request, "X-Cota-Sha256");
    const char *size = request_header_value(request, "X-Cota-Size");
    if (!s3_cota_remote_package_pull_requested(request) || digest == NULL ||
        !decimal_u32(size, &package_bytes) || package_bytes > COMPANION_COTA_MAX_PACKAGE_BYTES)
        return 599;

    package_status_t status = {0};
    char local_response[512];
    size_t local_response_bytes = 0U;
    int local_status = local_package_call(request, "GET", 0U, NULL, 0U, &status, local_response,
                                          sizeof(local_response), &local_response_bytes);
    if ((local_status != 200 && local_status != 202) || status.package_bytes != package_bytes ||
        status.received_bytes > package_bytes)
        return 599;
    if (status.received && status.received_bytes == package_bytes) {
        if (local_response_bytes > capacity)
            return 599;
        memcpy(response, local_response, local_response_bytes);
        *used = local_response_bytes;
        return local_status;
    }
    if (status.received_bytes == package_bytes &&
        (strcmp(status.state, "CHECKING") == 0 || strcmp(status.state, "UPLOADING") == 0))
        goto verify_package;
    if (strcmp(status.state, "EMPTY") != 0 && strcmp(status.state, "UPLOADING") != 0)
        return 599;
    const uint32_t start_offset = status.received_bytes;
    const uint32_t remaining_bytes = package_bytes - start_offset;

    const char *base = CONFIG_COMPANION_COTA_REMOTE_RELAY_URL;
    if (strncmp(base, "https://", 8U) != 0)
        return 599;
    const char *host_path = base + 8U;
    if (strchr(host_path, '/') != NULL)
        return 599;
    char url[S3_COTA_REMOTE_URL_BYTES + 96U], range[48], match[68], expected_range[96];
    const int url_length = snprintf(url, sizeof(url), "%s/v1/package/%s", base, digest);
    if (url_length <= 0 || (size_t)url_length >= sizeof(url) ||
        snprintf(range, sizeof(range), "bytes=%lu-", (unsigned long)status.received_bytes) >=
            (int)sizeof(range) ||
        snprintf(match, sizeof(match), "\"%s\"", digest) >= (int)sizeof(match) ||
        snprintf(expected_range, sizeof(expected_range), "bytes %lu-%lu/%lu",
                 (unsigned long)status.received_bytes, (unsigned long)(package_bytes - 1U),
                 (unsigned long)package_bytes) >= (int)sizeof(expected_range))
        return 599;

    package_headers_t headers = {0};
    const esp_http_client_config_t config = {.url = url,
                                             .timeout_ms = 20000,
                                             .buffer_size = COMPANION_COTA_UPLOAD_CHUNK_BYTES,
                                             .buffer_size_tx = 1024,
                                             .keep_alive_enable = true,
                                             .disable_auto_redirect = true,
                                             .crt_bundle_attach = esp_crt_bundle_attach,
                                             .event_handler = package_header_event,
                                             .user_data = &headers};
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
        return 599;
    bool ok = esp_http_client_set_header(client, "Range", range) == ESP_OK &&
              esp_http_client_set_header(client, "If-Match", match) == ESP_OK &&
              esp_http_client_open(client, 0) == ESP_OK;
    const int64_t content_length = ok ? esp_http_client_fetch_headers(client) : -1;
    ok = ok && content_length == (int64_t)remaining_bytes &&
         esp_http_client_get_status_code(client) == 206 && strcmp(headers.etag, match) == 0 &&
         strcmp(headers.content_range, expected_range) == 0;

    uint8_t *chunk =
        heap_caps_malloc(COMPANION_COTA_UPLOAD_CHUNK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (chunk == NULL) {
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return 599;
    }
    size_t chunk_used = 0U;
    uint32_t downloaded = 0U;
    while (ok && downloaded < remaining_bytes) {
        const size_t remaining = (size_t)(remaining_bytes - downloaded);
        const size_t room = COMPANION_COTA_UPLOAD_CHUNK_BYTES - chunk_used;
        const size_t requested = remaining < room ? remaining : room;
        const int received =
            esp_http_client_read(client, (char *)chunk + chunk_used, (int)requested);
        if (received <= 0 || (size_t)received > requested) {
            ok = false;
            break;
        }
        chunk_used += (size_t)received;
        downloaded += (uint32_t)received;
        if (chunk_used == COMPANION_COTA_UPLOAD_CHUNK_BYTES || downloaded == remaining_bytes) {
            const uint32_t next_offset = start_offset + downloaded - (uint32_t)chunk_used;
            local_status =
                local_package_call(request, "PUT", next_offset, chunk, chunk_used, &status,
                                   local_response, sizeof(local_response), &local_response_bytes);
            ok = local_status == 200 && status.package_bytes == package_bytes &&
                 status.received_bytes == next_offset + chunk_used && status.checked_bytes == 0U;
            chunk_used = 0U;
        }
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    free(chunk);
    if (!ok || downloaded != remaining_bytes)
        return 599;

verify_package:
    for (uint32_t step = 0U; step <= package_bytes / COMPANION_COTA_FILE_HASH_STEP_BYTES; ++step) {
        const uint32_t checked_before = status.checked_bytes;
        local_status = local_package_call(request, "POST", 0U, NULL, 0U, &status, local_response,
                                          sizeof(local_response), &local_response_bytes);
        if (local_status != 200 && local_status != 202)
            return 599;
        if (status.package_bytes != package_bytes || status.received_bytes != package_bytes ||
            (strcmp(status.state, "CHECKING") != 0 && strcmp(status.state, "RECEIVED") != 0))
            return 599;
        if (strcmp(status.state, "RECEIVED") == 0)
            break;
        if (status.checked_bytes <= checked_before)
            return 599;
        if (step == package_bytes / COMPANION_COTA_FILE_HASH_STEP_BYTES)
            return 599;
    }
    if (local_response_bytes > capacity)
        return 599;
    memcpy(response, local_response, local_response_bytes);
    *used = local_response_bytes;
    return local_status;
}

/* Only existing handlers can authorize an effect, including pair/Trust/safety. */
static int local_http(void *context, const s3_cota_remote_request_t *request, char *response,
                      size_t capacity, size_t *used) {
    (void)context;
    if (s3_cota_remote_package_pull_requested(request))
        return package_pull(context, request, response, capacity, used);
    char url[128];
    *used = 0U;
    const int n = snprintf(url, sizeof(url), "http://127.0.0.1%s", request->path);
    if (n <= 0 || (size_t)n >= sizeof(url) || !atomic_load(&enabled))
        return 599;
    capture_t capture = {.bytes = response, .capacity = capacity};
    const esp_http_client_config_t config = {.url = url,
                                             .method = http_method(request->method),
                                             .timeout_ms = 15000,
                                             .buffer_size = 1024,
                                             .buffer_size_tx = 1024,
                                             .disable_auto_redirect = true,
                                             .event_handler = capture_event,
                                             .user_data = &capture};
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
        return 599;
    bool ok = true;
    for (size_t i = 0U; i < request->header_count; ++i)
        ok = ok && esp_http_client_set_header(client, request->headers[i].name,
                                              request->headers[i].value) == ESP_OK;
    if (request->body_bytes != 0U)
        ok = ok && esp_http_client_set_post_field(client, (const char *)request->body,
                                                  (int)request->body_bytes) == ESP_OK;
    ok = ok && atomic_load(&enabled) && esp_http_client_perform(client) == ESP_OK &&
         !capture.overflow;
    const int status = ok ? esp_http_client_get_status_code(client) : 599;
    *used = capture.used;
    esp_http_client_cleanup(client);
    ESP_LOGI(TAG, "request=%s method=%s path=%s status=%d stack_min=%u", request->id,
             request->method, request->path, status, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    return status;
}

static void remote_worker(void *unused) {
    (void)unused;
    bool pending = false;
    int previous_error = -1;
    esp_http_client_handle_t client = NULL;
    for (;;) {
        if (!atomic_load(&enabled)) {
            if (client != NULL) {
                esp_http_client_cleanup(client);
                client = NULL;
            }
            vTaskDelay(pdMS_TO_TICKS(1000U));
            continue;
        }
        capture_t capture = {.bytes = command, .capacity = S3_COTA_REMOTE_JSON_BYTES};
        const bool reporting = pending;
        const int status =
            remote_http(&client, pending ? "result" : "poll", pending ? state->reply : NULL,
                        pending ? state->reply_bytes : 0U, &capture);
        if (pending) {
            if (status == 204)
                pending = false;
        } else if (status == 200 && atomic_load(&enabled)) {
            pending = s3_cota_remote_execute(state, command, capture.used, local_http, NULL);
            if (!pending)
                ESP_LOGW(TAG,
                         "remote command rejected; host must reconcile; no automatic redispatch");
        }
        memset(command, 0, S3_COTA_REMOTE_JSON_BYTES + 1U);
        if (status != 200 && status != 204 && status != previous_error)
            ESP_LOGW(TAG, "HTTPS transport unavailable status=%d; existing OTA gates retained",
                     status);
        previous_error = status;
        const uint32_t delay_ms = status == 200 || (reporting && status == 204) ? 10U
                                  : status == 204                               ? 500U
                                                                                : 5000U;
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

bool companion_cota_remote_bridge_start(const s3_cota_pair_record_t *pair) {
    if (CONFIG_COMPANION_COTA_REMOTE_RELAY_URL[0] == '\0')
        return true;
    if (created) {
        atomic_store(&enabled, true);
        return true;
    }
    if (!s3_cota_remote_token(pair, CONFIG_COMPANION_COTA_REMOTE_RELAY_URL,
                              CONFIG_COMPANION_COTA_REMOTE_RELAY_NONCE, token))
        return false;
    command =
        heap_caps_calloc(1U, S3_COTA_REMOTE_JSON_BYTES + 1U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    state = heap_caps_calloc(1U, sizeof(*state), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t random[16];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0U; i < sizeof(random); ++i)
        snprintf(boot_id + i * 2U, 3U, "%02x", random[i]);
    atomic_store(&enabled, true);
    if (command != NULL && state != NULL &&
        xTaskCreate(remote_worker, "cota_remote", 8192U, NULL, 3U, NULL) == pdPASS) {
        created = true;
        ESP_LOGI(TAG, "outbound HTTPS OTA transport started; administrator authorization required");
        return true;
    }
    atomic_store(&enabled, false);
    free(command);
    free(state);
    command = NULL;
    state = NULL;
    memset(token, 0, sizeof(token));
    return false;
}
void companion_cota_remote_bridge_stop(void) { atomic_store(&enabled, false); }
