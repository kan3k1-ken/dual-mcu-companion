#ifndef COMPANION_S3_XIAOZHI_WEBSOCKET_TARGET_H
#define COMPANION_S3_XIAOZHI_WEBSOCKET_TARGET_H

#include "xiaozhi_opus_audio_bridge.h"
#include "xiaozhi_mcp_catalog.h"
#include "xiaozhi_websocket_receive_queue.h"
#include "xiaozhi_websocket_reassembler.h"
#include "xiaozhi_websocket_endpoint.h"
#include "xiaozhi_websocket_session.h"
#include "espclaw_target_bridge.h"
#include "xiaozhi_transport_mailbox.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define COMPANION_S3_XIAOZHI_HEADER_MAX 512U
#define COMPANION_S3_XIAOZHI_RX_MAX COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES

typedef bool (*companion_s3_xiaozhi_audio_callback_t)(void *context, const uint8_t *opus,
                                                      size_t opus_bytes);
typedef void (*companion_s3_xiaozhi_audio_reset_callback_t)(void *context);
typedef bool (*companion_s3_xiaozhi_event_callback_t)(
    void *context, const companion_s3_xiaozhi_server_event_t *event, uint32_t received_at_ms);

typedef enum {
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_NONE = 0,
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_ERROR_EVENT,
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_DISCONNECTED_EVENT,
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_CLOSED_EVENT,
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_PEER_CLOSE_FRAME,
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_REASSEMBLY_REJECTED,
    COMPANION_S3_XIAOZHI_TRANSPORT_FAULT_RECEIVE_QUEUE_FULL,
} companion_s3_xiaozhi_transport_fault_source_t;

typedef struct {
    companion_s3_xiaozhi_session_config_t session;
    /* The target uses the ESP-IDF certificate bundle. Private roots and TLS
     * common-name bypasses are intentionally not admitted by this V1 adapter. */
    bool use_esp_idf_certificate_bundle;
} companion_s3_xiaozhi_target_config_t;

typedef struct {
    companion_s3_xiaozhi_session_t session;
    companion_s3_xiaozhi_endpoint_t endpoint;
    xiaozhi_transport_mailbox_t *transport;
    TaskHandle_t transport_task;
    uint32_t next_transport_epoch;
    uint32_t callback_epoch;
    StaticSemaphore_t receive_lock_storage;
    SemaphoreHandle_t receive_lock;
    companion_s3_xiaozhi_receive_queue_t *receive_queue;
    companion_s3_xiaozhi_audio_callback_t on_audio;
    void *audio_context;
    companion_s3_xiaozhi_audio_reset_callback_t on_audio_reset;
    void *audio_reset_context;
    companion_s3_xiaozhi_event_callback_t on_event;
    void *event_context;
    char headers[COMPANION_S3_XIAOZHI_HEADER_MAX + 1U];
    companion_s3_xiaozhi_websocket_reassembler_t receive_reassembler;
    bool initialized;
    bool configured;
    bool open_pending;
    bool client_started;
    bool connect_event_pending;
    bool transport_fault;
    companion_s3_xiaozhi_transport_fault_source_t transport_fault_source;
    int transport_error_type;
    int transport_tls_error;
    int transport_tls_stack_error;
    int transport_socket_errno;
    int transport_handshake_status;
    int transport_close_status;
    bool connected;
    bool listening;
    bool listen_restart_pending;
    bool wake_detect_to_listen;
    uint32_t listen_starts;
    uint32_t opus_uplink_packets;
    uint32_t tts_binary_packets;
    char *mcp_immediate_response;
    size_t mcp_immediate_response_bytes;
    char mcp_response[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
    size_t mcp_response_bytes;
    bool mcp_response_pending;
    bool mcp_response_deferred;
    uint32_t mcp_pending_started_ms;
    /* Bounded window for a decision already in the U5 transport path to
     * arrive after the MCP deadline but before the timeout is finalized. */
    uint32_t mcp_timeout_grace_started_ms;
    bool mcp_official_response_deferred;
    uint32_t mcp_official_request_id;
    uint32_t mcp_official_started_ms;
    companion_s3_xiaozhi_mcp_catalog_t mcp_catalog;
    companion_s3_espclaw_target_bridge_t *espclaw_bridge;
} companion_s3_xiaozhi_target_t;

/* NULL config initializes an inert, fail-closed target. Configuration and
 * connection are separate: a saved device-owned official session may reconnect
 * after network-online state, while LAN configuration and control stay
 * authenticated. */
bool companion_s3_xiaozhi_target_init(companion_s3_xiaozhi_target_t *target,
                                      const companion_s3_xiaozhi_target_config_t *config,
                                      companion_s3_xiaozhi_audio_callback_t on_audio,
                                      void *audio_context,
                                      companion_s3_xiaozhi_event_callback_t on_event,
                                      void *event_context);

bool companion_s3_xiaozhi_target_configure(companion_s3_xiaozhi_target_t *target,
                                           const companion_s3_xiaozhi_target_config_t *config);

/* Called only by the S3 network task after authenticated provisioning or a
 * saved device-owned session reaches network-online state. */
bool companion_s3_xiaozhi_target_connect(companion_s3_xiaozhi_target_t *target, uint32_t now_ms);

/* Called only by the owning S3 network task. It consumes at most one bounded
 * receive-queue capacity of frames already copied by the official client's
 * event task; it performs no socket poll/read and returns false on
 * malformed/faulted input. */
bool companion_s3_xiaozhi_target_poll(companion_s3_xiaozhi_target_t *target, uint32_t now_ms);

/* The caller may submit one packet when the transport slot is available.
 * The worker sends from its own mutable copy; poll handles completion. */
bool companion_s3_xiaozhi_target_can_queue(const companion_s3_xiaozhi_target_t *target);
bool companion_s3_xiaozhi_target_send_opus(companion_s3_xiaozhi_target_t *target,
                                           const uint8_t *opus, size_t opus_bytes);

/* True only while the authenticated WebSocket session accepts microphone Opus
 * uplink frames. It gives no connection, audio, UART, or action authority. */
bool companion_s3_xiaozhi_target_accepts_opus_uplink(const companion_s3_xiaozhi_target_t *target);

/* Queues one official listen/start. Audio uplink is admitted only after poll
 * observes successful completion for the current transport epoch. */
bool companion_s3_xiaozhi_target_send_listen_start(companion_s3_xiaozhi_target_t *target,
                                                   uint32_t now_ms);
bool companion_s3_xiaozhi_target_send_wake_detected(companion_s3_xiaozhi_target_t *target,
                                                    const char *wake_word, bool wake_audio_sent,
                                                    uint32_t now_ms);

/* Binds the target-owned, already-authenticated ESP-Claw bridge. MCP calls
 * remain fail-closed until the bridge has a current session. */
bool companion_s3_xiaozhi_target_bind_espclaw(companion_s3_xiaozhi_target_t *target,
                                              companion_s3_espclaw_target_bridge_t *bridge);

/* Queues one final standard MCP result for the exact pending Xiaozhi server
 * session. It never waits for network I/O; target_poll owns the later write. */
bool companion_s3_xiaozhi_target_publish_espclaw_decision(companion_s3_xiaozhi_target_t *target,
                                                          uint32_t request_id, bool accepted,
                                                          uint32_t reason);

/* Binds the target-owned TTS queue reset hook. It is invoked whenever the
 * authenticated WebSocket session closes, before the next turn can begin. */
bool companion_s3_xiaozhi_target_bind_audio_reset(
    companion_s3_xiaozhi_target_t *target, companion_s3_xiaozhi_audio_reset_callback_t callback,
    void *context);

void companion_s3_xiaozhi_target_close(companion_s3_xiaozhi_target_t *target);

#endif
