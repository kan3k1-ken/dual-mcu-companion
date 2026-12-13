#include "xiaozhi_websocket_target.h"
#include "espclaw_official_adapter.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "xiaozhi";

_Static_assert(COMPANION_S3_XIAOZHI_RX_MAX <= COMPANION_S3_XIAOZHI_REASSEMBLED_MESSAGE_MAX_BYTES,
               "Xiaozhi receive contract exceeds the bounded WebSocket reassembler");

#define COMPANION_S3_XIAOZHI_MCP_DECISION_TIMEOUT_MS 5000U
#define COMPANION_S3_XIAOZHI_MCP_DECISION_GRACE_MS 100U
#define COMPANION_S3_XIAOZHI_MCP_OFFICIAL_TIMEOUT_MS 20000U
#define XIAOZHI_TX_WRITE_TIMEOUT_MS 1500U
#define XIAOZHI_TX_OWNER_DEADLINE_MS 2500U
#define XIAOZHI_TX_TASK_STACK_BYTES 5120U

typedef struct {
    char uri[COMPANION_S3_XIAOZHI_ENDPOINT_MAX + 1U];
    char headers[COMPANION_S3_XIAOZHI_HEADER_MAX + 1U];
    uint32_t timeout_ms;
} xiaozhi_transport_open_t;

typedef struct {
    xiaozhi_transport_mailbox_t mailbox;
    char mcp_immediate_response[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
} xiaozhi_transport_buffers_t;

_Static_assert(sizeof(xiaozhi_transport_open_t) <= COMPANION_S3_XIAOZHI_MCP_JSON_MAX,
               "WebSocket open parameters must fit the transport slot");

static uint32_t monotonic_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000LL); }

static void record_transport_fault(companion_s3_xiaozhi_target_t *target,
                                   companion_s3_xiaozhi_transport_fault_source_t source,
                                   const esp_websocket_event_data_t *event) {
    if (target == NULL || target->transport_fault) {
        return;
    }
    target->transport_fault = true;
    target->transport_fault_source = source;
    if (event != NULL && source >= COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_ERROR_EVENT &&
        source <= COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_CLOSED_EVENT) {
        target->transport_error_type = (int)event->error_handle.error_type;
        target->transport_tls_error = (int)event->error_handle.esp_tls_last_esp_err;
        target->transport_tls_stack_error = event->error_handle.esp_tls_stack_err;
        target->transport_socket_errno = event->error_handle.esp_transport_sock_errno;
        target->transport_handshake_status = event->error_handle.esp_ws_handshake_status_code;
        target->transport_close_status = event->close_status_code;
    } else if (event != NULL && source == COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_PEER_CLOSE_FRAME) {
        target->transport_close_status = event->close_status_code;
    }
}

static bool queue_transport_job(companion_s3_xiaozhi_target_t *target, xiaozhi_tx_kind_t kind,
                                const void *data, size_t bytes) {
    xiaozhi_transport_mailbox_t *mailbox = target->transport;
    const uint32_t epoch = xiaozhi_tx_desired_epoch(mailbox);

    if (epoch == 0U || !xiaozhi_tx_ready(mailbox) || data == NULL || bytes == 0U ||
        bytes > sizeof(mailbox->data)) {
        return false;
    }
    mailbox->epoch = epoch;
    mailbox->kind = kind;
    mailbox->bytes = bytes;
    mailbox->started_ms = monotonic_ms();
    (void)memcpy(mailbox->data, data, bytes);
    xiaozhi_tx_publish(mailbox);
    xTaskNotifyGive(target->transport_task);
    return true;
}

static bool mcp_call_target(void *context, const char *tool_name, const char *arguments_json,
                            uint32_t request_id, uint32_t now_ms, char *output,
                            size_t output_size) {
    companion_s3_xiaozhi_target_t *target = context;
    companion_s3_espclaw_target_bridge_t *bridge;
    companion_s3_espclaw_skill_request_t request = {0};
    companion_s3_espclaw_target_result_t result;
    cJSON *arguments = NULL;
    const cJSON *intent_item;
    int written;

    if (target == NULL || target->espclaw_bridge == NULL || tool_name == NULL ||
        arguments_json == NULL || output == NULL || output_size == 0U || request_id == 0U ||
        now_ms == 0U) {
        return false;
    }
    bridge = target->espclaw_bridge;
    if (!bridge->initialized ||
        !companion_s3_espclaw_target_bridge_xiaozhi_session_matches(
            bridge, target->session.server_session_id) ||
        target->mcp_response_pending || target->mcp_response_deferred ||
        target->mcp_official_response_deferred) {
        return false;
    }
    arguments = cJSON_Parse(arguments_json);
    if (arguments == NULL || !cJSON_IsObject(arguments)) {
        cJSON_Delete(arguments);
        return false;
    }
    if (strcmp(tool_name, "status.get") == 0) {
        char status[384];
        cJSON *result = cJSON_CreateObject();
        cJSON *content = cJSON_CreateArray();
        cJSON *text = cJSON_CreateObject();
        cJSON *meta = cJSON_CreateObject();
        cJSON *companion = cJSON_CreateObject();
        const bool available = arguments->child == NULL &&
                               companion_s3_espclaw_official_read_status(status, sizeof(status));
        bool encoded = false;

        if (arguments->child == NULL && result != NULL && content != NULL && text != NULL &&
            meta != NULL && companion != NULL &&
            cJSON_AddStringToObject(text, "type", "text") != NULL &&
            cJSON_AddStringToObject(
                text, "text", available ? status : "S3 read-only status is unavailable") != NULL &&
            cJSON_AddStringToObject(companion, "state", "read_only") != NULL) {
            cJSON_AddItemToArray(content, text);
            text = NULL;
            cJSON_AddItemToObject(result, "content", content);
            content = NULL;
            cJSON_AddItemToObject(meta, "companion", companion);
            companion = NULL;
            cJSON_AddItemToObject(result, "_meta", meta);
            meta = NULL;
            encoded = cJSON_AddBoolToObject(result, "isError", !available) != NULL &&
                      cJSON_PrintPreallocated(result, output, (int)output_size, false);
        }
        cJSON_Delete(text);
        cJSON_Delete(content);
        cJSON_Delete(companion);
        cJSON_Delete(meta);
        cJSON_Delete(result);
        cJSON_Delete(arguments);
        return encoded;
    } else if (strcmp(tool_name, "environment.get") == 0) {
        request.skill = COMPANION_S3_ESPCLAW_SKILL_ENVIRONMENT;
    } else if (strcmp(tool_name, "camera.take_photo") == 0) {
        request.skill = COMPANION_S3_ESPCLAW_SKILL_CURRENT_PHOTO;
    } else if (strcmp(tool_name, "audio.speak") == 0) {
        request.skill = COMPANION_S3_ESPCLAW_SKILL_SPEAK;
    } else if (strcmp(tool_name, "robot.intent") == 0) {
        request.skill = COMPANION_S3_ESPCLAW_SKILL_HIGH_LEVEL_INTENT;
        intent_item = cJSON_GetObjectItemCaseSensitive(arguments, "intent");
        if (!cJSON_IsNumber(intent_item) || intent_item->valueint < COMPANION_INTENT_STOP ||
            intent_item->valueint >= COMPANION_INTENT_COUNT) {
            cJSON_Delete(arguments);
            return false;
        }
        request.intent = (companion_intent_t)intent_item->valueint;
    } else {
        cJSON_Delete(arguments);
        return false;
    }
    cJSON_Delete(arguments);
    uint32_t transport_request_id = 0U;
    if (!companion_s3_espclaw_target_bridge_record_xiaozhi_pending_mapped(
            bridge, target->session.server_session_id, request_id, &transport_request_id)) {
        return false;
    }
    result = companion_s3_espclaw_target_bridge_submit_xiaozhi(
        bridge, target->session.server_session_id, request.skill, transport_request_id, now_ms,
        request.capture_allowed, request.intent);
    if (!result.accepted) {
        (void)companion_s3_espclaw_target_bridge_consume_xiaozhi_pending(
            bridge, target->session.server_session_id, transport_request_id);
        return false;
    }
    target->mcp_response_deferred = true;
    target->mcp_pending_started_ms = now_ms;
    target->mcp_timeout_grace_started_ms = 0U;
    written = snprintf(output, output_size, "{\"deferred\":true}");
    return written > 0 && (size_t)written < output_size;
}

static void websocket_event_handler(void *handler_args, esp_event_base_t event_base,
                                    int32_t event_id, void *event_data) {
    companion_s3_xiaozhi_target_t *target = handler_args;
    const esp_websocket_event_data_t *event = event_data;
    companion_s3_xiaozhi_reassembly_result_t reassembly;

    (void)event_base;
    if (target == NULL || target->receive_lock == NULL || target->receive_queue == NULL ||
        xSemaphoreTake(target->receive_lock, portMAX_DELAY) != pdTRUE) {
        return;
    }
    if (!xiaozhi_tx_is_current(target->transport, target->callback_epoch)) {
        (void)xSemaphoreGive(target->receive_lock);
        return;
    }
    if (event_id == WEBSOCKET_EVENT_CONNECTED) {
        target->connect_event_pending = true;
    } else if (event_id == WEBSOCKET_EVENT_ERROR) {
        record_transport_fault(target, COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_ERROR_EVENT, event);
    } else if (event_id == WEBSOCKET_EVENT_DISCONNECTED) {
        record_transport_fault(target, COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_DISCONNECTED_EVENT,
                               event);
    } else if (event_id == WEBSOCKET_EVENT_CLOSED) {
        record_transport_fault(target, COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_CLOSED_EVENT, event);
    } else if (event_id == WEBSOCKET_EVENT_DATA && event != NULL) {
        if (event->op_code == WS_TRANSPORT_OPCODES_PING ||
            event->op_code == WS_TRANSPORT_OPCODES_PONG) {
            (void)xSemaphoreGive(target->receive_lock);
            return;
        }
        if (event->op_code == WS_TRANSPORT_OPCODES_CLOSE) {
            record_transport_fault(target, COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_PEER_CLOSE_FRAME,
                                   event);
        } else {
            reassembly = companion_s3_xiaozhi_websocket_reassembler_append(
                &target->receive_reassembler, event->op_code, event->fin, event->payload_len,
                event->payload_offset, (const uint8_t *)event->data_ptr, event->data_len);
            if (reassembly == COMPANION_S3_XIAOZHI_REASSEMBLY_REJECTED) {
                record_transport_fault(
                    target, COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_REASSEMBLY_REJECTED, event);
            } else if (reassembly == COMPANION_S3_XIAOZHI_REASSEMBLY_COMPLETE) {
                if (!companion_s3_xiaozhi_receive_queue_push(
                        target->receive_queue, target->receive_reassembler.message_opcode,
                        target->receive_reassembler.payload,
                        target->receive_reassembler.message_bytes)) {
                    record_transport_fault(
                        target, COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_RECEIVE_QUEUE_FULL, event);
                }
                companion_s3_xiaozhi_websocket_reassembler_init(&target->receive_reassembler);
            }
        }
    }
    (void)xSemaphoreGive(target->receive_lock);
}

static void destroy_transports(esp_websocket_client_handle_t client, bool started) {
    if (client != NULL) {
        if (started) {
            (void)esp_websocket_client_stop(client);
        }
        (void)esp_websocket_client_destroy(client);
    }
}

static esp_websocket_client_handle_t start_transport(companion_s3_xiaozhi_target_t *target,
                                                     const xiaozhi_transport_mailbox_t *mailbox) {
    xiaozhi_transport_open_t open;

    (void)xSemaphoreTake(target->receive_lock, portMAX_DELAY);
    companion_s3_xiaozhi_receive_queue_init(target->receive_queue);
    companion_s3_xiaozhi_websocket_reassembler_init(&target->receive_reassembler);
    target->callback_epoch = mailbox->epoch;
    target->connect_event_pending = false;
    target->transport_fault = false;
    target->transport_fault_source = COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_NONE;
    target->transport_error_type = 0;
    target->transport_tls_error = 0;
    target->transport_tls_stack_error = 0;
    target->transport_socket_errno = 0;
    target->transport_handshake_status = 0;
    target->transport_close_status = 0;
    (void)xSemaphoreGive(target->receive_lock);

    (void)memcpy(&open, mailbox->data, sizeof(open));
    const esp_websocket_client_config_t config = {
        .uri = open.uri,
        .headers = open.headers,
        .disable_auto_reconnect = true,
        .user_context = target,
        .task_core_id_set = true,
        .task_core_id = tskNO_AFFINITY,
        .task_prio = 5,
        .task_name = "xz_ws",
        .task_stack = 4096,
        .buffer_size = COMPANION_S3_XIAOZHI_RX_MAX,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .network_timeout_ms = (int)open.timeout_ms,
    };
    esp_websocket_client_handle_t client = esp_websocket_client_init(&config);
    if (client == NULL ||
        esp_websocket_register_events(client, WEBSOCKET_EVENT_ANY, websocket_event_handler,
                                      target) != ESP_OK ||
        !xiaozhi_tx_is_current(mailbox, mailbox->epoch) ||
        esp_websocket_client_start(client) != ESP_OK) {
        destroy_transports(client, false);
        return NULL;
    }
    return client;
}

static void transport_task(void *context) {
    companion_s3_xiaozhi_target_t *target = context;
    xiaozhi_transport_mailbox_t *mailbox = target->transport;
    esp_websocket_client_handle_t client = NULL;
    uint32_t client_epoch = 0U;

    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const bool pending = xiaozhi_tx_pending(mailbox);
        if (client != NULL && !xiaozhi_tx_is_current(mailbox, client_epoch)) {
            destroy_transports(client, true);
            ESP_LOGI(TAG, "WebSocket transport retired stack_free=%u",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
            client = NULL;
            client_epoch = 0U;
        }
        if (!pending) {
            continue;
        }
        bool ok = false;
        const uint32_t epoch = mailbox->epoch;
        if (xiaozhi_tx_is_current(mailbox, epoch)) {
            if (mailbox->kind == XIAOZHI_TX_OPEN && client == NULL) {
                client = start_transport(target, mailbox);
                client_epoch = client == NULL ? 0U : epoch;
                ok = client != NULL;
            } else if (client != NULL && client_epoch == epoch) {
                const ws_transport_opcodes_t opcode = mailbox->kind == XIAOZHI_TX_OPUS
                                                          ? WS_TRANSPORT_OPCODES_BINARY
                                                          : WS_TRANSPORT_OPCODES_TEXT;
                const int result = esp_websocket_client_send_with_opcode(
                    client, opcode, mailbox->data, (int)mailbox->bytes,
                    pdMS_TO_TICKS(XIAOZHI_TX_WRITE_TIMEOUT_MS));
                ok = result == (int)mailbox->bytes;
            }
        }
        if (mailbox->kind == XIAOZHI_TX_OPEN) {
            (void)memset(mailbox->data, 0, mailbox->bytes);
        }
        xiaozhi_tx_finish(mailbox, ok);
    }
}

static bool build_headers(companion_s3_xiaozhi_target_t *target) {
    const int written = target == NULL
                            ? -1
                            : snprintf(target->headers, sizeof(target->headers),
                                       "Authorization: Bearer %s\r\n"
                                       "Protocol-Version: 1\r\n"
                                       "Device-Id: %s\r\n"
                                       "Client-Id: %s\r\n",
                                       target->session.bearer_token, target->session.device_id,
                                       target->session.client_id);

    return written > 0 && (size_t)written < sizeof(target->headers);
}

static bool json_string(const cJSON *object, const char *name, const char **value,
                        uint16_t *value_bytes) {
    const cJSON *item;
    size_t bytes;

    if (object == NULL || name == NULL || value == NULL || value_bytes == NULL) {
        return false;
    }
    item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (!cJSON_IsString(item) || item->valuestring == NULL) {
        return false;
    }
    bytes = strnlen(item->valuestring, COMPANION_S3_XIAOZHI_TEXT_MAX + 1U);
    if (bytes > COMPANION_S3_XIAOZHI_TEXT_MAX || bytes > UINT16_MAX) {
        return false;
    }
    *value = item->valuestring;
    *value_bytes = (uint16_t)bytes;
    return true;
}

static companion_s3_xiaozhi_emotion_t parse_xiaozhi_emotion(const cJSON *root) {
    const cJSON *emotion = cJSON_GetObjectItemCaseSensitive(root, "emotion");
    const char *name;

    if (!cJSON_IsString(emotion) || emotion->valuestring == NULL) {
        return COMPANION_S3_XIAOZHI_EMOTION_NONE;
    }
    name = emotion->valuestring;
    if (strcmp(name, "neutral") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_NEUTRAL;
    if (strcmp(name, "happy") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_HAPPY;
    if (strcmp(name, "laughing") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_LAUGHING;
    if (strcmp(name, "funny") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_FUNNY;
    if (strcmp(name, "sad") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_SAD;
    if (strcmp(name, "angry") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_ANGRY;
    if (strcmp(name, "crying") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_CRYING;
    if (strcmp(name, "loving") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_LOVING;
    if (strcmp(name, "embarrassed") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_EMBARRASSED;
    if (strcmp(name, "surprised") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_SURPRISED;
    if (strcmp(name, "shocked") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_SHOCKED;
    if (strcmp(name, "thinking") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_THINKING;
    if (strcmp(name, "winking") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_WINKING;
    if (strcmp(name, "cool") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_COOL;
    if (strcmp(name, "relaxed") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_RELAXED;
    if (strcmp(name, "delicious") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_DELICIOUS;
    if (strcmp(name, "kissy") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_KISSY;
    if (strcmp(name, "confident") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_CONFIDENT;
    if (strcmp(name, "sleepy") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_SLEEPY;
    if (strcmp(name, "silly") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_SILLY;
    if (strcmp(name, "confused") == 0)
        return COMPANION_S3_XIAOZHI_EMOTION_CONFUSED;
    return COMPANION_S3_XIAOZHI_EMOTION_NONE;
}

static void log_unknown_text_event(const char *type, uint16_t type_bytes) {
    /* Keep the field useful for protocol diagnosis without exposing the
     * complete server frame, which may contain text, URLs, or credentials. */
    const int bounded_bytes = type_bytes > 64U ? 64 : (int)type_bytes;

    if (strcmp(type, "mcp") == 0) {
        ESP_LOGW(TAG, "WebSocket unsupported official mcp event");
    } else if (strcmp(type, "system") == 0) {
        ESP_LOGW(TAG, "WebSocket unsupported official system event");
    } else if (strcmp(type, "alert") == 0) {
        ESP_LOGW(TAG, "WebSocket unsupported official alert event");
    } else if (strcmp(type, "notify") == 0) {
        ESP_LOGW(TAG, "WebSocket unsupported official notify event");
    } else if (strcmp(type, "custom") == 0) {
        ESP_LOGW(TAG, "WebSocket unsupported official custom event");
    } else {
        ESP_LOGW(TAG, "WebSocket unknown text event type=%.*s", bounded_bytes, type);
    }
}

static bool mcp_payload_is_request(const cJSON *payload, const char **method, int *id,
                                   bool *has_id) {
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(payload, "jsonrpc");
    const cJSON *method_item = cJSON_GetObjectItemCaseSensitive(payload, "method");
    const cJSON *id_item = cJSON_GetObjectItemCaseSensitive(payload, "id");

    if (!cJSON_IsString(version) || strcmp(version->valuestring, "2.0") != 0 ||
        !cJSON_IsString(method_item) || method_item->valuestring == NULL) {
        return false;
    }
    *method = method_item->valuestring;
    *has_id = id_item != NULL;
    if (!*has_id) {
        *id = 0;
    } else if (!cJSON_IsNumber(id_item) || id_item->valueint < 0) {
        return false;
    } else {
        *id = id_item->valueint;
    }
    return true;
}

static bool handle_mcp_event(companion_s3_xiaozhi_target_t *target, const cJSON *root) {
    const cJSON *payload = cJSON_GetObjectItemCaseSensitive(root, "payload");
    const char *method = NULL;
    int id = 0;
    bool has_id = false;
    char *response = target->mcp_immediate_response;
    const size_t response_capacity = COMPANION_S3_XIAOZHI_MCP_JSON_MAX;
    char tools_json[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
    char *arguments_json = NULL;
    cJSON *empty_arguments = NULL;
    const cJSON *arguments;
    companion_s3_xiaozhi_mcp_dispatch_result_t dispatch_result =
        COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED;
    int written;

    if (!cJSON_IsObject(payload) || !mcp_payload_is_request(payload, &method, &id, &has_id) ||
        !target->connected || target->mcp_immediate_response_bytes != 0U) {
        ESP_LOGW(TAG, "MCP envelope rejected before dispatch");
        return false;
    }
    /* JSON-RPC notifications have no id and must not receive a response. */
    if (!has_id) {
        ESP_LOGI(TAG, "MCP notification received");
        return true;
    }
    if (strcmp(method, "initialize") == 0) {
        ESP_LOGI(TAG, "MCP request received method=initialize");
        written = snprintf(response, response_capacity,
                           "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":{"
                           "\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{"
                           "\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},"
                           "\"serverInfo\":{\"name\":\"companion-core\",\"version\":\"v1\"}}}}",
                           target->session.server_session_id, id);
    } else if (strcmp(method, "tools/list") == 0) {
        ESP_LOGI(TAG, "MCP request received method=tools/list");
        if (!companion_s3_xiaozhi_mcp_catalog_build_tools(&target->mcp_catalog,
                                                          target->session.server_session_id,
                                                          tools_json, sizeof(tools_json))) {
            return false;
        }
        if (!companion_s3_xiaozhi_mcp_wrap_result(target->session.server_session_id, id, tools_json,
                                                  response, response_capacity)) {
            return false;
        }
        written = (int)strnlen(response, response_capacity);
    } else if (strcmp(method, "tools/call") == 0) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(payload, "params");
        const cJSON *tool_name =
            cJSON_IsObject(name) ? cJSON_GetObjectItemCaseSensitive(name, "name") : NULL;
        arguments =
            cJSON_IsObject(name) ? cJSON_GetObjectItemCaseSensitive(name, "arguments") : NULL;
        ESP_LOGI(TAG, "MCP request received method=tools/call");
        if (!cJSON_IsString(tool_name) || (arguments != NULL && !cJSON_IsObject(arguments))) {
            ESP_LOGW(TAG, "MCP tools/call rejected before dispatch");
            return false;
        }
        if (arguments == NULL) {
            empty_arguments = cJSON_CreateObject();
            arguments_json =
                empty_arguments == NULL ? NULL : cJSON_PrintUnformatted(empty_arguments);
            cJSON_Delete(empty_arguments);
            empty_arguments = NULL;
        } else {
            arguments_json = cJSON_PrintUnformatted(arguments);
        }
        if (arguments_json != NULL && !target->mcp_response_pending &&
            !target->mcp_response_deferred && !target->mcp_official_response_deferred) {
            dispatch_result = companion_s3_xiaozhi_mcp_catalog_call(
                &target->mcp_catalog, target->session.server_session_id, tool_name->valuestring,
                arguments_json, (uint32_t)id, monotonic_ms(), tools_json, sizeof(tools_json));
        }
        cJSON_free(arguments_json);
        if (dispatch_result == COMPANION_S3_XIAOZHI_MCP_DISPATCH_REJECTED) {
            written =
                snprintf(response, response_capacity,
                         "{\"session_id\":\"%s\",\"type\":\"mcp\",\"payload\":{"
                         "\"jsonrpc\":\"2.0\",\"id\":%d,\"error\":{\"code\":-32001,"
                         "\"message\":\"tool execution requires an authorized ESP-Claw route\"}}}",
                         target->session.server_session_id, id);
        } else if (dispatch_result == COMPANION_S3_XIAOZHI_MCP_DISPATCH_DEFERRED) {
            target->mcp_official_response_deferred = true;
            target->mcp_official_request_id = (uint32_t)id;
            target->mcp_official_started_ms = monotonic_ms();
            return true;
        } else {
            if (target->mcp_response_deferred) {
                /* U5 will enqueue the final JSON-RPC response when its
                 * decision arrives; do not send a fabricated completion. */
                return true;
            }
            if (!companion_s3_xiaozhi_mcp_wrap_result(target->session.server_session_id, id,
                                                      tools_json, response, response_capacity)) {
                return false;
            }
            written = (int)strnlen(response, response_capacity);
        }
    } else {
        ESP_LOGI(TAG, "MCP request ignored unsupported method");
        return true;
    }
    if (written <= 0 || (size_t)written >= response_capacity) {
        return false;
    }
    target->mcp_immediate_response_bytes = (size_t)written;
    return true;
}

static bool apply_text_event(companion_s3_xiaozhi_target_t *target, const uint8_t *payload,
                             size_t payload_bytes, uint32_t received_at_ms) {
    cJSON *root;
    const char *parse_end = NULL;
    const char *type = NULL;
    uint16_t type_bytes = 0U;
    bool valid = false;
    bool dispatch_session = false;

    companion_s3_xiaozhi_server_event_t event = {0};
    char previous_server_session_id[COMPANION_S3_XIAOZHI_SERVER_SESSION_ID_MAX + 1U] = {0};

    if (target == NULL || payload == NULL || payload_bytes == 0U ||
        payload_bytes > COMPANION_S3_XIAOZHI_TEXT_MAX) {
        return false;
    }
    (void)memcpy(previous_server_session_id, target->session.server_session_id,
                 sizeof(previous_server_session_id));
    root = cJSON_ParseWithLengthOpts((const char *)payload, payload_bytes, &parse_end, false);
    if (root == NULL || parse_end != (const char *)payload + payload_bytes ||
        !cJSON_IsObject(root) || !json_string(root, "type", &type, &type_bytes)) {
        ESP_LOGW(TAG, "WebSocket text frame malformed");
        cJSON_Delete(root);
        return false;
    }
    if (strcmp(type, "hello") == 0) {
        uint16_t ignored_transport_bytes = 0U;
        uint16_t ignored_session_bytes = 0U;
        const cJSON *audio_params = cJSON_GetObjectItemCaseSensitive(root, "audio_params");
        const cJSON *sample_rate =
            cJSON_IsObject(audio_params)
                ? cJSON_GetObjectItemCaseSensitive(audio_params, "sample_rate")
                : NULL;
        const cJSON *frame_duration =
            cJSON_IsObject(audio_params)
                ? cJSON_GetObjectItemCaseSensitive(audio_params, "frame_duration")
                : NULL;

        event.type = COMPANION_S3_XIAOZHI_EVENT_HELLO;
        dispatch_session = true;
        /* The official server hello requires transport but documents
         * session_id as optional. Preserve that distinction so a valid
         * deployment without a server-issued id can still become ready. */
        valid = json_string(root, "transport", &event.transport, &ignored_transport_bytes);
        if (valid && !json_string(root, "session_id", &event.session_id, &ignored_session_bytes)) {
            event.session_id = NULL;
        }
        if (cJSON_IsNumber(sample_rate) && sample_rate->valueint > 0) {
            event.sample_rate_hz = (uint32_t)sample_rate->valueint;
        }
        if (cJSON_IsNumber(frame_duration) && frame_duration->valueint > 0) {
            event.frame_duration_ms = (uint32_t)frame_duration->valueint;
        }
    } else if (strcmp(type, "mcp") == 0) {
        const cJSON *payload_object = cJSON_GetObjectItemCaseSensitive(root, "payload");

        event.type = COMPANION_S3_XIAOZHI_EVENT_MCP;
        dispatch_session = true;
        valid = cJSON_IsObject(payload_object);
        if (!valid) {
            ESP_LOGW(TAG, "MCP envelope rejected: payload is not an object");
        } else {
            ESP_LOGI(TAG, "MCP envelope received");
        }
        if (valid && !handle_mcp_event(target, root)) {
            valid = false;
        }
    } else if (strcmp(type, "stt") == 0 || strcmp(type, "llm") == 0) {
        const bool is_stt = strcmp(type, "stt") == 0;

        event.type = is_stt ? COMPANION_S3_XIAOZHI_EVENT_STT : COMPANION_S3_XIAOZHI_EVENT_LLM;
        event.emotion = is_stt ? COMPANION_S3_XIAOZHI_EMOTION_NONE : parse_xiaozhi_emotion(root);
        dispatch_session = true;
        /* Pinned official Application handles an LLM emotion update without
         * text. STT remains a transcript and therefore still requires text. */
        valid = json_string(root, "text", &event.text, &event.text_bytes);
        if (!valid && !is_stt) {
            event.text = NULL;
            event.text_bytes = 0U;
            valid = true;
        }
    } else if (strcmp(type, "error") == 0) {
        const cJSON *code = cJSON_GetObjectItemCaseSensitive(root, "code");
        const cJSON *message = cJSON_GetObjectItemCaseSensitive(root, "message");
        size_t message_bytes = 0U;

        event.type = COMPANION_S3_XIAOZHI_EVENT_ERROR;
        /* The official client reports server errors through its normal
         * protocol callback. Keep only a bounded numeric code and message
         * length in the device log; the message may contain deployment data. */
        if (cJSON_IsString(message) && message->valuestring != NULL) {
            message_bytes = strnlen(message->valuestring, COMPANION_S3_XIAOZHI_TEXT_MAX + 1U);
        }
        ESP_LOGW(TAG, "WebSocket server error code=%d message_bytes=%u",
                 cJSON_IsNumber(code) ? code->valueint : 0,
                 message_bytes > COMPANION_S3_XIAOZHI_TEXT_MAX
                     ? (unsigned)COMPANION_S3_XIAOZHI_TEXT_MAX
                     : (unsigned)message_bytes);
        valid = true;
    } else if (strcmp(type, "tts") == 0) {
        const char *state = NULL;
        uint16_t state_bytes = 0U;

        event.type = COMPANION_S3_XIAOZHI_EVENT_TTS;
        dispatch_session = true;
        valid = json_string(root, "state", &state, &state_bytes);
        if (valid && strcmp(state, "start") == 0) {
            event.tts_state = COMPANION_S3_XIAOZHI_TTS_START;
        } else if (valid && strcmp(state, "sentence_start") == 0) {
            event.tts_state = COMPANION_S3_XIAOZHI_TTS_SENTENCE_START;
        } else if (valid && strcmp(state, "stop") == 0) {
            event.tts_state = COMPANION_S3_XIAOZHI_TTS_STOP;
        } else if (valid && strcmp(state, "sentence_end") == 0) {
            event.tts_state = COMPANION_S3_XIAOZHI_TTS_SENTENCE_END;
        } else {
            valid = false;
        }
    } else if (strcmp(type, "listen") == 0 || strcmp(type, "abort") == 0 ||
               strcmp(type, "system") == 0 || strcmp(type, "alert") == 0 ||
               strcmp(type, "notify") == 0 || strcmp(type, "custom") == 0) {
        /* Official control/notification events are non-actuating here.  They
         * must not tear down an otherwise valid Xiaozhi transport. */
        valid = true;
    } else {
        log_unknown_text_event(type, type_bytes);
        /* Unknown extensions are ignored by the official client. */
        valid = true;
    }
    if (valid) {
        if (dispatch_session) {
            valid = companion_s3_xiaozhi_session_on_server_event(&target->session, &event);
        }
        if (!valid && event.type == COMPANION_S3_XIAOZHI_EVENT_HELLO) {
            ESP_LOGW(TAG, "WebSocket hello event rejected");
        }
        if (valid && event.type == COMPANION_S3_XIAOZHI_EVENT_HELLO) {
            if (target->espclaw_bridge != NULL && target->session.server_session_id[0] != '\0') {
                if (previous_server_session_id[0] != '\0' &&
                    strcmp(previous_server_session_id, target->session.server_session_id) != 0) {
                    companion_s3_xiaozhi_mcp_catalog_clear_session(&target->mcp_catalog,
                                                                   previous_server_session_id);
                    target->mcp_official_response_deferred = false;
                    target->mcp_official_request_id = 0U;
                    target->mcp_official_started_ms = 0U;
                }
                if (!companion_s3_espclaw_target_bridge_set_xiaozhi_session(
                        target->espclaw_bridge, target->session.server_session_id,
                        received_at_ms) ||
                    !companion_s3_xiaozhi_mcp_catalog_bind_session(
                        &target->mcp_catalog, target->session.server_session_id)) {
                    companion_s3_espclaw_target_bridge_clear_xiaozhi_session(
                        target->espclaw_bridge);
                    valid = false;
                }
            }
        }
        if (valid && event.type == COMPANION_S3_XIAOZHI_EVENT_HELLO) {
            ESP_LOGI(TAG, "WebSocket server hello accepted; session_id_present=%s",
                     target->session.server_session_id[0] != '\0' ? "true" : "false");
        }
        if (valid && event.type == COMPANION_S3_XIAOZHI_EVENT_TTS) {
            /* Official Xiaozhi stops microphone capture while the server is
             * speaking. In the default AutoStop mode, TTS stop immediately
             * returns to listening and sends a fresh listen/start for the
             * next utterance without requiring another wake word. */
            target->listening = false;
            target->listen_restart_pending =
                event.tts_state == COMPANION_S3_XIAOZHI_TTS_STOP && target->connected;
        }
        /* Observation delivery is intentionally best effort. A full local
         * metadata queue cannot revoke an authenticated cloud conversation or
         * turn a non-actuating context update into a transport fault. */
        if (valid && dispatch_session && event.type != COMPANION_S3_XIAOZHI_EVENT_HELLO &&
            (event.type == COMPANION_S3_XIAOZHI_EVENT_STT ||
             event.type == COMPANION_S3_XIAOZHI_EVENT_LLM) &&
            target->on_event != NULL &&
            !target->on_event(target->event_context, &event, received_at_ms)) {
            ESP_LOGW("xiaozhi", "non-actuating event metadata dropped");
        }
    }
    if (!valid) {
        const cJSON *state = cJSON_GetObjectItemCaseSensitive(root, "state");
        ESP_LOGW(TAG, "WebSocket text event rejected type=%s state=%s session_state=%d",
                 type == NULL ? "?" : type, cJSON_IsString(state) ? state->valuestring : "?",
                 target == NULL ? -1 : (int)target->session.state);
    }
    cJSON_Delete(root);
    return valid;
}

bool companion_s3_xiaozhi_target_init(companion_s3_xiaozhi_target_t *target,
                                      const companion_s3_xiaozhi_target_config_t *config,
                                      companion_s3_xiaozhi_audio_callback_t on_audio,
                                      void *audio_context,
                                      companion_s3_xiaozhi_event_callback_t on_event,
                                      void *event_context) {
    if (target == NULL) {
        return false;
    }
    (void)memset(target, 0, sizeof(*target));
    target->receive_queue =
        heap_caps_calloc(1U, sizeof(*target->receive_queue), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (target->receive_queue == NULL) {
        return false;
    }
    target->receive_lock = xSemaphoreCreateMutexStatic(&target->receive_lock_storage);
    if (target->receive_lock == NULL) {
        heap_caps_free(target->receive_queue);
        target->receive_queue = NULL;
        return false;
    }
    companion_s3_xiaozhi_receive_queue_init(target->receive_queue);
    companion_s3_xiaozhi_session_init(&target->session);
    target->on_audio = on_audio;
    target->audio_context = audio_context;
    target->on_event = on_event;
    target->event_context = event_context;
    target->initialized = true;
    if (!companion_s3_xiaozhi_mcp_catalog_init(&target->mcp_catalog, mcp_call_target, target)) {
        target->initialized = false;
        heap_caps_free(target->receive_queue);
        target->receive_queue = NULL;
        return false;
    }
    return config == NULL || companion_s3_xiaozhi_target_configure(target, config);
}

bool companion_s3_xiaozhi_target_configure(companion_s3_xiaozhi_target_t *target,
                                           const companion_s3_xiaozhi_target_config_t *config) {
    companion_s3_xiaozhi_endpoint_t endpoint;

    if (target == NULL || config == NULL || !target->initialized ||
        !config->use_esp_idf_certificate_bundle ||
        !companion_s3_xiaozhi_endpoint_parse(config->session.endpoint_url, &endpoint)) {
        return false;
    }
    /* Keep endpoint diagnostics credential-free while making DNS failures
     * attributable to the parsed official OTA URL. */
    ESP_LOGI(TAG, "WebSocket endpoint host=%s port=%u path=%s", endpoint.host,
             (unsigned)endpoint.port, endpoint.path);
    companion_s3_xiaozhi_target_close(target);
    target->configured = false;
    if (!companion_s3_xiaozhi_session_configure(&target->session, &config->session)) {
        return false;
    }
    target->endpoint = endpoint;
    if (!build_headers(target)) {
        companion_s3_xiaozhi_session_init(&target->session);
        (void)memset(&target->endpoint, 0, sizeof(target->endpoint));
        return false;
    }
    target->configured = true;
    return true;
}

bool companion_s3_xiaozhi_target_connect(companion_s3_xiaozhi_target_t *target, uint32_t now_ms) {
    if (target == NULL || !target->initialized || !target->configured || target->connected) {
        return false;
    }
    if (target->transport_task == NULL) {
        xiaozhi_transport_buffers_t *buffers =
            heap_caps_calloc(1U, sizeof(*buffers), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (buffers == NULL) {
            return false;
        }
        target->transport = &buffers->mailbox;
        target->mcp_immediate_response = buffers->mcp_immediate_response;
        atomic_init(&target->transport->state, XIAOZHI_TX_IDLE);
        atomic_init(&target->transport->desired_epoch, 0U);
        if (xTaskCreate(transport_task, "xz_tx", XIAOZHI_TX_TASK_STACK_BYTES, target, 4U,
                        &target->transport_task) != pdPASS) {
            heap_caps_free(buffers);
            target->transport = NULL;
            target->mcp_immediate_response = NULL;
            return false;
        }
    }
    /* ESP-IDF transports can log the full custom header value at Debug level.
     * This adapter must never let a bearer token reach a diagnostic trace. */
    esp_log_level_set("transport_ws", ESP_LOG_WARN);
    esp_log_level_set("websocket_client", ESP_LOG_WARN);
    if (!companion_s3_xiaozhi_session_begin_connect(&target->session, now_ms)) {
        return false;
    }
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
    if (++target->next_transport_epoch == 0U) {
        ++target->next_transport_epoch;
    }
    xiaozhi_tx_set_epoch(target->transport, target->next_transport_epoch);
    target->open_pending = true;
    return true;
}

static bool service_transport_completion(companion_s3_xiaozhi_target_t *target, uint32_t now_ms) {
    xiaozhi_transport_mailbox_t *mailbox = target->transport;
    const xiaozhi_tx_result_t result =
        xiaozhi_tx_result(mailbox, now_ms, XIAOZHI_TX_OWNER_DEADLINE_MS);

    if (result == XIAOZHI_TX_WAIT) {
        return true;
    }
    if (result == XIAOZHI_TX_EXPIRED) {
        ESP_LOGW(TAG, "WebSocket write deadline kind=%u", (unsigned)mailbox->kind);
        return false;
    }
    const xiaozhi_tx_kind_t kind = mailbox->kind;
    const size_t bytes = mailbox->bytes;
    (void)memset(mailbox->data, 0, bytes);
    xiaozhi_tx_release(mailbox);
    if (result == XIAOZHI_TX_STALE) {
        return true;
    }
    if (result == XIAOZHI_TX_FAILED) {
        ESP_LOGW(TAG, "WebSocket transport job failed kind=%u", (unsigned)kind);
        return false;
    }
    switch (kind) {
    case XIAOZHI_TX_OPEN:
        target->client_started = true;
        ESP_LOGI(TAG, "official WebSocket client task started");
        break;
    case XIAOZHI_TX_HELLO:
        if (!companion_s3_xiaozhi_session_mark_hello_sent(&target->session)) {
            return false;
        }
        target->connected = true;
        ESP_LOGI(TAG, "official WebSocket connected; hello sent");
        break;
    case XIAOZHI_TX_OPUS:
        target->opus_uplink_packets++;
        if (target->opus_uplink_packets == 1U || (target->opus_uplink_packets % 16U) == 0U) {
            ESP_LOGI(TAG, "WebSocket Opus uplink sent packets=%u bytes=%u",
                     (unsigned)target->opus_uplink_packets, (unsigned)bytes);
        }
        break;
    case XIAOZHI_TX_LISTEN:
        target->listen_starts++;
        target->wake_detect_to_listen = false;
        target->listening = target->session.state == COMPANION_S3_XIAOZHI_SESSION_READY;
        break;
    case XIAOZHI_TX_MCP:
        ESP_LOGI(TAG, "MCP tool result sent bytes=%u", (unsigned)bytes);
        target->mcp_response_bytes = 0U;
        target->mcp_response_pending = false;
        target->mcp_response_deferred = false;
        target->mcp_pending_started_ms = 0U;
        target->mcp_timeout_grace_started_ms = 0U;
        break;
    case XIAOZHI_TX_DETECT:
    case XIAOZHI_TX_MCP_IMMEDIATE:
        break;
    }
    return true;
}

static bool dispatch_receive_frame(companion_s3_xiaozhi_target_t *target,
                                   const companion_s3_xiaozhi_receive_frame_t *frame,
                                   uint32_t now_ms) {
    if (target == NULL || frame == NULL) {
        return false;
    }
    if (frame->opcode == WS_TRANSPORT_OPCODES_TEXT) {
        if (!apply_text_event(target, frame->payload, frame->bytes, now_ms)) {
            ESP_LOGW(TAG, "WebSocket text event rejected");
            return false;
        }
        companion_s3_xiaozhi_session_note_incoming(&target->session, now_ms);
        return true;
    }
    if (frame->opcode == WS_TRANSPORT_OPCODES_BINARY) {
        if (target->session.state != COMPANION_S3_XIAOZHI_SESSION_SPEAKING) {
            ESP_LOGW(TAG, "WebSocket binary frame rejected state=%d", (int)target->session.state);
            return false;
        }
        if (target->on_audio == NULL ||
            !target->on_audio(target->audio_context, frame->payload, frame->bytes)) {
            ESP_LOGW(TAG, "WebSocket binary TTS audio playback rejected");
            return false;
        }
        target->tts_binary_packets++;
        companion_s3_xiaozhi_session_note_incoming(&target->session, now_ms);
        if (target->tts_binary_packets == 1U || (target->tts_binary_packets % 16U) == 0U) {
            ESP_LOGI(TAG, "WebSocket binary TTS audio queued packets=%u bytes=%d",
                     (unsigned)target->tts_binary_packets, (int)frame->bytes);
        }
        return true;
    }
    ESP_LOGW(TAG, "WebSocket frame rejected opcode=%d", frame->opcode);
    return false;
}

bool companion_s3_xiaozhi_target_poll(companion_s3_xiaozhi_target_t *target, uint32_t now_ms) {
    companion_s3_xiaozhi_receive_frame_t frame;
    bool connect_event_pending;
    bool transport_fault;
    bool frame_available;
    companion_s3_xiaozhi_transport_fault_source_t transport_fault_source;
    int transport_error_type;
    int transport_tls_error;
    int transport_tls_stack_error;
    int transport_socket_errno;
    int transport_handshake_status;
    int transport_close_status;
    size_t queued_frames;
    size_t processed_frames = 0U;

    if (target == NULL || target->transport == NULL ||
        xiaozhi_tx_desired_epoch(target->transport) == 0U) {
        return false;
    }
    if (companion_s3_xiaozhi_session_timed_out(&target->session, now_ms) ||
        !service_transport_completion(target, now_ms)) {
        companion_s3_xiaozhi_target_close(target);
        return false;
    }
    if (target->open_pending && xiaozhi_tx_ready(target->transport)) {
        xiaozhi_transport_open_t open = {.timeout_ms = target->session.connect_timeout_ms};
        (void)memcpy(open.uri, target->session.endpoint_url, sizeof(open.uri));
        (void)memcpy(open.headers, target->headers, sizeof(open.headers));
        if (!queue_transport_job(target, XIAOZHI_TX_OPEN, &open, sizeof(open))) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
        target->open_pending = false;
    }
    if (target->mcp_immediate_response_bytes != 0U && xiaozhi_tx_ready(target->transport)) {
        if (!queue_transport_job(target, XIAOZHI_TX_MCP_IMMEDIATE, target->mcp_immediate_response,
                                 target->mcp_immediate_response_bytes)) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
        target->mcp_immediate_response_bytes = 0U;
    }
    if (!target->client_started || xSemaphoreTake(target->receive_lock, 0U) != pdTRUE) {
        return true;
    }
    connect_event_pending = target->connect_event_pending;
    target->connect_event_pending = false;
    transport_fault = target->transport_fault;
    transport_fault_source = target->transport_fault_source;
    transport_error_type = target->transport_error_type;
    transport_tls_error = target->transport_tls_error;
    transport_tls_stack_error = target->transport_tls_stack_error;
    transport_socket_errno = target->transport_socket_errno;
    transport_handshake_status = target->transport_handshake_status;
    transport_close_status = target->transport_close_status;
    queued_frames = target->receive_queue->count;
    /* Hold early server replies until the corresponding control messages
     * finish. A detect-triggered TTS event must not interrupt listen/start. */
    frame_available = target->connected && !target->wake_detect_to_listen &&
                      target->mcp_immediate_response_bytes == 0U &&
                      companion_s3_xiaozhi_receive_queue_pop(target->receive_queue, &frame);
    (void)xSemaphoreGive(target->receive_lock);
    if (transport_fault) {
        ESP_LOGW(TAG,
                 "WebSocket transport fault source=%d error_type=%d tls=%d tls_stack=%d "
                 "socket_errno=%d handshake=%d close_status=%d queued=%u tts_packets=%u",
                 (int)transport_fault_source, transport_error_type, transport_tls_error,
                 transport_tls_stack_error, transport_socket_errno, transport_handshake_status,
                 transport_close_status, (unsigned)queued_frames,
                 (unsigned)target->tts_binary_packets);
        companion_s3_xiaozhi_target_close(target);
        return false;
    }
    if (connect_event_pending && !target->connected) {
        char hello[COMPANION_S3_XIAOZHI_HELLO_MAX_BYTES + 1U];
        if (!companion_s3_xiaozhi_session_build_hello(&target->session, hello, sizeof(hello)) ||
            !queue_transport_job(target, XIAOZHI_TX_HELLO, hello, strlen(hello))) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
    }
    if (!target->connected) {
        return true;
    }
    if (target->mcp_official_response_deferred && !target->mcp_response_pending) {
        char official_result[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
        uint32_t request_id = 0U;

        if (companion_s3_xiaozhi_mcp_catalog_take_official_result(
                &target->mcp_catalog, target->session.server_session_id, &request_id,
                official_result, sizeof(official_result))) {
            if (request_id != target->mcp_official_request_id ||
                !companion_s3_xiaozhi_mcp_wrap_result(
                    target->session.server_session_id, (int)request_id, official_result,
                    target->mcp_response, sizeof(target->mcp_response))) {
                companion_s3_xiaozhi_target_close(target);
                return false;
            }
            target->mcp_response_bytes =
                strnlen(target->mcp_response, sizeof(target->mcp_response));
            target->mcp_response_pending =
                target->mcp_response_bytes != 0U &&
                target->mcp_response_bytes < sizeof(target->mcp_response);
            target->mcp_official_response_deferred = false;
            target->mcp_official_request_id = 0U;
            target->mcp_official_started_ms = 0U;
        }
    }
    if (target->mcp_response_pending && xiaozhi_tx_ready(target->transport)) {
        if (target->mcp_response_bytes == 0U ||
            target->mcp_response_bytes >= sizeof(target->mcp_response) ||
            !queue_transport_job(target, XIAOZHI_TX_MCP, target->mcp_response,
                                 target->mcp_response_bytes)) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
    }
    if (target->mcp_official_response_deferred && !target->mcp_response_pending &&
        target->mcp_official_started_ms != 0U &&
        (uint32_t)(now_ms - target->mcp_official_started_ms) >=
            COMPANION_S3_XIAOZHI_MCP_OFFICIAL_TIMEOUT_MS) {
        static const char timeout_result[] =
            "{\"content\":[{\"type\":\"text\",\"text\":\"official capability timed out\"}],"
            "\"isError\":true}";

        if (!companion_s3_xiaozhi_mcp_catalog_cancel_official_call(
                &target->mcp_catalog, target->session.server_session_id,
                target->mcp_official_request_id) ||
            !companion_s3_xiaozhi_mcp_wrap_result(
                target->session.server_session_id, (int)target->mcp_official_request_id,
                timeout_result, target->mcp_response, sizeof(target->mcp_response))) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
        target->mcp_response_bytes = strnlen(target->mcp_response, sizeof(target->mcp_response));
        target->mcp_response_pending = target->mcp_response_bytes != 0U &&
                                       target->mcp_response_bytes < sizeof(target->mcp_response);
        target->mcp_official_response_deferred = false;
        target->mcp_official_request_id = 0U;
        target->mcp_official_started_ms = 0U;
        ESP_LOGW(TAG, "official MCP capability timed out");
    }
    if (target->mcp_response_deferred && !target->mcp_response_pending &&
        target->mcp_pending_started_ms != 0U &&
        (uint32_t)(now_ms - target->mcp_pending_started_ms) >=
            COMPANION_S3_XIAOZHI_MCP_DECISION_TIMEOUT_MS) {
        uint32_t transport_request_id = 0U;
        uint32_t mcp_request_id = 0U;

        /* target_runtime_step() owns the UART decision read and runs after
         * this network poll in the S3 service loop. Preserve the exact
         * session/request mapping for one bounded grace window so a decision
         * that crossed the U5 wire at the deadline is still publishable. */
        if (target->mcp_timeout_grace_started_ms == 0U) {
            target->mcp_timeout_grace_started_ms = now_ms;
            ESP_LOGW(TAG, "MCP tool decision deadline reached; grace started");
        } else if ((uint32_t)(now_ms - target->mcp_timeout_grace_started_ms) <
                   COMPANION_S3_XIAOZHI_MCP_DECISION_GRACE_MS) {
            /* Leave the pending bridge record untouched while the owner gets
             * its next scheduling turn to read and publish the decision. */
        } else if (target->espclaw_bridge != NULL &&
                   companion_s3_espclaw_target_bridge_peek_xiaozhi_pending_mapped(
                       target->espclaw_bridge, target->session.server_session_id,
                       &transport_request_id, &mcp_request_id) &&
                   companion_s3_xiaozhi_mcp_wrap_tool_result(
                       target->session.server_session_id, mcp_request_id, false,
                       COMPANION_S3_XIAOZHI_MCP_U5_DECISION_TIMEOUT_REASON, target->mcp_response,
                       sizeof(target->mcp_response)) &&
                   companion_s3_espclaw_target_bridge_consume_xiaozhi_pending(
                       target->espclaw_bridge, target->session.server_session_id,
                       transport_request_id)) {
            target->mcp_response_bytes =
                strnlen(target->mcp_response, sizeof(target->mcp_response));
            target->mcp_response_pending =
                target->mcp_response_bytes != 0U &&
                target->mcp_response_bytes < sizeof(target->mcp_response);
            target->mcp_timeout_grace_started_ms = 0U;
            ESP_LOGW(TAG, "MCP tool decision timed out request=%u", (unsigned)mcp_request_id);
        }
    }
    while (frame_available && processed_frames < COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY) {
        if (!dispatch_receive_frame(target, &frame, now_ms)) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
        processed_frames++;
        if (target->mcp_immediate_response_bytes != 0U ||
            processed_frames >= COMPANION_S3_XIAOZHI_RECEIVE_QUEUE_CAPACITY ||
            xSemaphoreTake(target->receive_lock, 0U) != pdTRUE) {
            break;
        }
        frame_available = companion_s3_xiaozhi_receive_queue_pop(target->receive_queue, &frame);
        (void)xSemaphoreGive(target->receive_lock);
    }
    if (target->listen_restart_pending && xiaozhi_tx_ready(target->transport)) {
        if (!companion_s3_xiaozhi_target_send_listen_start(target, now_ms)) {
            companion_s3_xiaozhi_target_close(target);
            return false;
        }
        target->listen_restart_pending = false;
    }
    return true;
}

bool companion_s3_xiaozhi_target_can_queue(const companion_s3_xiaozhi_target_t *target) {
    return target != NULL && target->connected && xiaozhi_tx_ready(target->transport);
}

bool companion_s3_xiaozhi_target_send_opus(companion_s3_xiaozhi_target_t *target,
                                           const uint8_t *opus, size_t opus_bytes) {
    return companion_s3_xiaozhi_target_can_queue(target) &&
           target->session.state == COMPANION_S3_XIAOZHI_SESSION_READY &&
           opus_bytes <= COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES &&
           queue_transport_job(target, XIAOZHI_TX_OPUS, opus, opus_bytes);
}

bool companion_s3_xiaozhi_target_accepts_opus_uplink(const companion_s3_xiaozhi_target_t *target) {
    return target != NULL && target->connected && target->listening &&
           target->session.state == COMPANION_S3_XIAOZHI_SESSION_READY;
}

bool companion_s3_xiaozhi_target_send_listen_start(companion_s3_xiaozhi_target_t *target,
                                                   uint32_t now_ms) {
    char message[256];
    if (!companion_s3_xiaozhi_target_can_queue(target) ||
        target->session.state != COMPANION_S3_XIAOZHI_SESSION_READY || now_ms == 0U) {
        return false;
    }
    if (!companion_s3_xiaozhi_session_build_listen_start(&target->session, "auto", message,
                                                         sizeof(message))) {
        return false;
    }
    return queue_transport_job(target, XIAOZHI_TX_LISTEN, message, strlen(message));
}

bool companion_s3_xiaozhi_target_send_wake_detected(companion_s3_xiaozhi_target_t *target,
                                                    const char *wake_word, bool wake_audio_sent,
                                                    uint32_t now_ms) {
    char message[256];
    if (!companion_s3_xiaozhi_target_can_queue(target) || now_ms == 0U ||
        !companion_s3_xiaozhi_session_build_wake_detect(
            &target->session, wake_word, wake_audio_sent, message, sizeof(message)) ||
        !queue_transport_job(target, XIAOZHI_TX_DETECT, message, strlen(message))) {
        return false;
    }
    target->wake_detect_to_listen = true;
    return true;
}

bool companion_s3_xiaozhi_target_bind_espclaw(companion_s3_xiaozhi_target_t *target,
                                              companion_s3_espclaw_target_bridge_t *bridge) {
    if (target == NULL || !target->initialized || bridge == NULL || !bridge->initialized) {
        return false;
    }
    target->espclaw_bridge = bridge;
    if (target->session.server_session_id[0] != '\0' &&
        (!companion_s3_espclaw_target_bridge_set_xiaozhi_session(
             bridge, target->session.server_session_id, monotonic_ms()) ||
         !companion_s3_xiaozhi_mcp_catalog_bind_session(&target->mcp_catalog,
                                                        target->session.server_session_id))) {
        companion_s3_espclaw_target_bridge_clear_xiaozhi_session(bridge);
        target->espclaw_bridge = NULL;
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_target_publish_espclaw_decision(companion_s3_xiaozhi_target_t *target,
                                                          uint32_t request_id, bool accepted,
                                                          uint32_t reason) {
    size_t response_bytes;
    uint32_t mcp_request_id = 0U;

    if (target == NULL || target->espclaw_bridge == NULL || !target->connected ||
        target->mcp_response_pending || request_id == 0U ||
        !companion_s3_espclaw_target_bridge_peek_xiaozhi_pending_mapped(
            target->espclaw_bridge, target->session.server_session_id, &request_id,
            &mcp_request_id) ||
        !companion_s3_xiaozhi_mcp_wrap_tool_result(
            target->session.server_session_id, mcp_request_id, accepted, reason,
            target->mcp_response, sizeof(target->mcp_response))) {
        return false;
    }
    response_bytes = strnlen(target->mcp_response, sizeof(target->mcp_response));
    if (response_bytes == 0U || response_bytes >= sizeof(target->mcp_response) ||
        !companion_s3_espclaw_target_bridge_consume_xiaozhi_pending(
            target->espclaw_bridge, target->session.server_session_id, request_id)) {
        target->mcp_response[0] = '\0';
        return false;
    }
    target->mcp_response_bytes = response_bytes;
    target->mcp_response_pending = true;
    target->mcp_timeout_grace_started_ms = 0U;
    ESP_LOGI(TAG, "MCP tool result queued request=%u accepted=%s reason=%u", (unsigned)request_id,
             accepted ? "true" : "false", (unsigned)reason);
    return true;
}

bool companion_s3_xiaozhi_target_bind_audio_reset(
    companion_s3_xiaozhi_target_t *target, companion_s3_xiaozhi_audio_reset_callback_t callback,
    void *context) {
    if (target == NULL || !target->initialized || callback == NULL || context == NULL) {
        return false;
    }
    target->on_audio_reset = callback;
    target->audio_reset_context = context;
    return true;
}

void companion_s3_xiaozhi_target_close(companion_s3_xiaozhi_target_t *target) {
    if (target == NULL) {
        return;
    }
    if (target->transport != NULL) {
        xiaozhi_tx_set_epoch(target->transport, 0U);
        xTaskNotifyGive(target->transport_task);
    }
    target->open_pending = false;
    target->client_started = false;
    target->connected = false;
    target->listening = false;
    target->listen_restart_pending = false;
    target->wake_detect_to_listen = false;
    target->mcp_immediate_response_bytes = 0U;
    target->mcp_response[0] = '\0';
    target->mcp_response_bytes = 0U;
    target->mcp_response_pending = false;
    target->mcp_response_deferred = false;
    target->mcp_pending_started_ms = 0U;
    target->mcp_timeout_grace_started_ms = 0U;
    if (target->on_audio_reset != NULL) {
        target->on_audio_reset(target->audio_reset_context);
    }
    if (target->initialized) {
        companion_s3_xiaozhi_mcp_catalog_clear_session(&target->mcp_catalog,
                                                       target->session.server_session_id);
        if (target->espclaw_bridge != NULL) {
            companion_s3_espclaw_target_bridge_clear_xiaozhi_session(target->espclaw_bridge);
        }
        companion_s3_xiaozhi_session_on_disconnect(&target->session);
    }
    target->mcp_official_response_deferred = false;
    target->mcp_official_request_id = 0U;
    target->mcp_official_started_ms = 0U;
}
