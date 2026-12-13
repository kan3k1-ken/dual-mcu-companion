#include "online_ai_target_backend.h"

#include <stdio.h>
#include <string.h>

#include "esp_http_client.h"
#include "online_ai_endpoint.h"

typedef struct {
    const companion_s3_online_ai_target_backend_t *backend;
    uint8_t *response;
    size_t capacity;
    size_t bytes;
} http_context_t;

static bool valid_config(const companion_s3_online_ai_target_config_t *config) {
    return config != NULL && config->endpoint_url != NULL && config->bearer_token != NULL &&
           config->server_cert_pem != NULL && config->timeout_ms > 0U &&
           strncmp(config->endpoint_url, "https://", 8U) == 0 && config->bearer_token[0] != '\0' &&
           config->server_cert_pem[0] != '\0';
}

static esp_err_t on_http_event(esp_http_client_event_t *event) {
    http_context_t *context;

    if (event == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    context = (http_context_t *)event->user_data;
    if (context == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data != NULL && event->data_len > 0) {
        const size_t bytes = (size_t)event->data_len;
        if (context->bytes + bytes > context->capacity) {
            return ESP_ERR_NO_MEM;
        }
        (void)memcpy(&context->response[context->bytes], event->data, bytes);
        context->bytes += bytes;
    }
    return ESP_OK;
}

static bool http_transport(void *opaque, const char *path, const uint8_t *request,
                           size_t request_bytes, uint8_t *response, size_t response_capacity,
                           size_t *response_bytes) {
    companion_s3_online_ai_target_backend_t *backend = opaque;
    http_context_t context;
    esp_http_client_config_t client_config;
    esp_http_client_handle_t client;
    char request_url[COMPANION_S3_ONLINE_AI_ENDPOINT_URL_MAX + 96U];
    char authorization[192U];
    int status;
    int written;

    if (backend == NULL || !backend->configured || path == NULL || request == NULL ||
        request_bytes == 0U || response == NULL || response_capacity == 0U ||
        response_bytes == NULL) {
        return false;
    }
    if (!companion_s3_online_ai_endpoint_join(backend->credentials.endpoint_url, path, request_url,
                                              sizeof(request_url))) {
        return false;
    }
    context = (http_context_t){
        .backend = backend,
        .response = response,
        .capacity = response_capacity,
    };
    client_config = (esp_http_client_config_t){
        .url = request_url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = backend->credentials.timeout_ms,
        .cert_pem = backend->credentials.server_cert_pem,
        .event_handler = on_http_event,
        .user_data = &context,
    };
    client = esp_http_client_init(&client_config);
    if (client == NULL) {
        return false;
    }
    written = snprintf(authorization, sizeof(authorization), "Bearer %s",
                       backend->credentials.bearer_token);
    if (written <= 0 || (size_t)written >= sizeof(authorization) ||
        esp_http_client_set_header(client, "Content-Type", "application/json") != ESP_OK ||
        esp_http_client_set_header(client, "Authorization", authorization) != ESP_OK ||
        esp_http_client_set_post_field(client, (const char *)request, (int)request_bytes) !=
            ESP_OK ||
        esp_http_client_perform(client) != ESP_OK) {
        (void)esp_http_client_cleanup(client);
        return false;
    }
    status = esp_http_client_get_status_code(client);
    if (status < 200 || status >= 300) {
        (void)esp_http_client_close(client);
        (void)esp_http_client_cleanup(client);
        return false;
    }
    (void)esp_http_client_close(client);
    (void)esp_http_client_cleanup(client);
    *response_bytes = context.bytes;
    return context.bytes > 0U;
}

bool companion_s3_online_ai_target_backend_init(
    companion_s3_online_ai_target_backend_t *backend,
    const companion_s3_online_ai_target_config_t *config) {
    const companion_s3_online_ai_config_t provider_config = {
        .context = backend,
        .transport = http_transport,
        .model_id = "qwen2.5-1.5b-instruct",
        .endpoint_path = "/v1/chat/completions",
    };

    if (backend == NULL) {
        return false;
    }
    (void)memset(backend, 0, sizeof(*backend));
    companion_s3_online_ai_credentials_init(&backend->credentials);
    backend->initialized = true;
    if (!companion_s3_online_ai_provider_init(&backend->provider, &provider_config)) {
        return false;
    }
    if (config == NULL) {
        return true;
    }
    return companion_s3_online_ai_target_backend_configure(backend, config);
}

bool companion_s3_online_ai_target_backend_configure(
    companion_s3_online_ai_target_backend_t *backend,
    const companion_s3_online_ai_target_config_t *config) {
    const companion_s3_online_ai_credentials_input_t credentials_input = {
        .endpoint_url = config == NULL ? NULL : config->endpoint_url,
        .bearer_token = config == NULL ? NULL : config->bearer_token,
        .server_cert_pem = config == NULL ? NULL : config->server_cert_pem,
        .timeout_ms = config == NULL ? 0U : config->timeout_ms,
    };

    if (backend == NULL || !backend->initialized || !backend->provider.initialized ||
        !valid_config(config) ||
        !companion_s3_online_ai_credentials_set(&backend->credentials, &credentials_input)) {
        return false;
    }
    backend->config = *config;
    backend->configured = true;
    return true;
}

void companion_s3_online_ai_target_backend_clear(companion_s3_online_ai_target_backend_t *backend) {
    if (backend == NULL) {
        return;
    }
    companion_s3_online_ai_credentials_clear(&backend->credentials);
    backend->config = (companion_s3_online_ai_target_config_t){0};
    backend->configured = false;
}

bool companion_s3_online_ai_target_backend_available(
    const companion_s3_online_ai_target_backend_t *backend) {
    return backend != NULL && backend->initialized && backend->configured &&
           companion_s3_online_ai_credentials_ready(&backend->credentials);
}

companion_s3_online_ai_result_t
companion_s3_online_ai_target_backend_request(companion_s3_online_ai_target_backend_t *backend,
                                              const companion_s3_online_ai_request_t *request,
                                              companion_s3_online_ai_reply_t *reply) {
    if (!companion_s3_online_ai_target_backend_available(backend)) {
        return (companion_s3_online_ai_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ONLINE_AI_REASON_OFFLINE_FALLBACK,
        };
    }
    return companion_s3_online_ai_provider_request(&backend->provider, request, reply);
}
