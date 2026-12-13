#ifndef COMPANION_S3_TARGET_LAN_HTTP_SERVER_H
#define COMPANION_S3_TARGET_LAN_HTTP_SERVER_H

#include "esp_err.h"
#include "esp_http_server.h"
#include "administrator_pairing.h"
#include "member_directory_target.h"
#include "owner_identity_target.h"
#include "radio_control.h"
#include "lan_http_runtime.h"
#include "espclaw_target_bridge.h"
#include "espclaw_official_wechat_login_target.h"
#include "espclaw_wechat_target.h"
#include "espclaw_wechat_owner.h"
#include "session_bootstrap_target_adapter.h"
#include "target_runtime.h"
#include "pwa_media_api.h"
#include "video_tuning.h"
#include "face_capture_gate.h"
#include "face_recognition_target.h"
#include "sd_storage_backend.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct companion_s3_online_ai_target_service companion_s3_online_ai_target_service_t;
typedef struct companion_s3_online_ai_provisioning_owner
    companion_s3_online_ai_provisioning_owner_t;
typedef struct companion_s3_espclaw_provider_provisioning_owner
    companion_s3_espclaw_provider_provisioning_owner_t;
typedef struct companion_s3_wifi_provisioning_owner companion_s3_wifi_provisioning_owner_t;
typedef struct companion_s3_xiaozhi_interaction_owner companion_s3_xiaozhi_interaction_owner_t;
typedef struct companion_s3_face_model_deployment companion_s3_face_model_deployment_t;
struct companion_cota_file_store;
/* Bind the already-mounted SD staging owner before starting the listener. */
bool companion_s3_lan_http_server_bind_cota_store(struct companion_cota_file_store *store);
/* Explicit administrator POST /api/v1/ota/select only queues an exact package
 * identity. The
 * callback must not verify, persist, grant reads or touch UART
 * in the HTTP task; the target main
 * loop reauthorizes the captured grant. */
typedef bool (*companion_s3_lan_cota_select_fn)(void *context,
                                                const companion_s3_session_grant_t *administrator,
                                                const uint8_t package_sha256[32],
                                                uint32_t package_bytes);
bool companion_s3_lan_http_server_bind_cota_selection(companion_s3_lan_cota_select_fn submit,
                                                      void *context);
/* Installation is a separate explicit request, not upload/selection authority.
 * The callback
 * queues only; the main owner rechecks admission and the grant. */
bool companion_s3_lan_http_server_bind_cota_installation(companion_s3_lan_cota_select_fn submit,
                                                         void *context);
/* POST /api/v1/ota/trust/reaffirm queues a bounded signed capsule under the
 * current administrator. The HTTP task performs no crypto, NVS or UART effect;
 * the serialized OTA owner reauthorizes the grant and exact capsule. */
#define COMPANION_S3_LAN_COTA_TRUST_CAPSULE_BYTES 434U
typedef bool (*companion_s3_lan_cota_trust_fn)(void *context,
                                               const companion_s3_session_grant_t *administrator,
                                               const uint8_t *capsule, size_t capsule_bytes);
bool companion_s3_lan_http_server_bind_cota_trust(companion_s3_lan_cota_trust_fn submit,
                                                  void *context);
typedef bool (*companion_s3_lan_bootstrap_authorize_fn)(void *context, const char *passphrase,
                                                        size_t passphrase_length, uint32_t now_ms,
                                                        uint32_t *session_id);

bool companion_s3_lan_http_server_bind_bootstrap_authorizer(
    companion_s3_lan_bootstrap_authorize_fn authorize, void *context);

/* URI descriptors are owned by the configured WeChat target and remain
 * registered only while the LAN server owns the listener. */
bool companion_s3_lan_http_server_bind_wechat_webhook(const httpd_uri_t *get_uri,
                                                      const httpd_uri_t *post_uri);

/* Target-owned, one-shot camera provider. The callback receives only the
 * authenticated session/request identity and a caller-owned bounded buffer;
 * it must not retain the buffer or perform arbitrary network/file work. */
typedef companion_s3_pwa_photo_provider_fn companion_s3_lan_http_photo_provider_fn;
typedef bool (*companion_s3_lan_http_face_assessor_fn)(void *context, const uint8_t *jpeg,
                                                       size_t bytes,
                                                       companion_face_capture_sample_t *sample);
bool companion_s3_lan_http_server_bind_face_assessor(
    companion_s3_lan_http_face_assessor_fn assessor, void *context);
typedef bool (*companion_s3_lan_http_aligned_face_provider_fn)(void *context, uint32_t session_id,
                                                               uint32_t request_id, uint8_t *output,
                                                               size_t capacity, size_t *length,
                                                               const char **reason);
bool companion_s3_lan_http_server_bind_aligned_face_provider(
    companion_s3_lan_http_aligned_face_provider_fn provider, void *context);
typedef const char *(*companion_s3_lan_http_face_observer_fn)(void *context, const uint8_t *jpeg,
                                                              size_t jpeg_bytes);
typedef bool (*companion_s3_lan_http_face_operation_fn)(void *context, bool enroll_admin,
                                                        const uint8_t *jpeg, size_t jpeg_bytes,
                                                        companion_s3_face_result_t *result);
bool companion_s3_lan_http_server_bind_face_operation(
    companion_s3_lan_http_face_operation_fn operation, void *context);

/* Video owns one camera lifecycle while the media lease is held. */
bool companion_s3_lan_http_server_bind_video_provider(
    bool (*begin)(void *context, const companion_s3_privacy_context_t *privacy,
                  const companion_s3_video_options_t *options),
    companion_s3_lan_http_photo_provider_fn capture, bool (*end)(void *context), void *context);

/* Model deployment is deliberately limited to the two compiled-in face
 * model identities. The
 * HTTP handler owns authentication and bounded receive. */
bool companion_s3_lan_http_server_bind_face_model_deployment(
    companion_s3_face_model_deployment_t *deployment);

/* Administrator POST /api/v1/voice/tts/asset installs the compiled-in voice
 * identity through the mounted product storage adapter. Bind before startup. */
bool companion_s3_lan_http_server_bind_tts_storage(companion_s3_storage_target_adapter_t *storage);
bool companion_s3_lan_http_server_bind_alarm_storage(companion_s3_storage_target_adapter_t *storage,
                                                     companion_s3_sd_storage_backend_t *backend);

/* Binds the target-owned asynchronous online-AI service before listener
 * startup. The server still starts without it, but chat endpoints then return
 * unavailable rather than performing work in an HTTP callback. */
bool companion_s3_lan_http_server_bind_online_ai_service(
    companion_s3_online_ai_target_service_t *service);

bool companion_s3_lan_http_server_bind_online_ai_provisioning_owner(
    companion_s3_online_ai_provisioning_owner_t *owner);

/* Binds the main-loop-owned administrator provider credential queue. Provider
 * key values are never readable from the LAN listener. */
bool companion_s3_lan_http_server_bind_espclaw_provider_provisioning_owner(
    companion_s3_espclaw_provider_provisioning_owner_t *owner);

/* Binds the pinned official cap_im_wechat QR lifecycle. HTTP callbacks may
 * start/query/cancel it only with a current administrator grant; encrypted
 * app_config storage remains owned by the main loop. */
bool companion_s3_lan_http_server_bind_espclaw_official_wechat_login_target(
    companion_s3_espclaw_official_wechat_login_target_t *target);

/* Binds the main-loop-owned administrator Wi-Fi provisioning queue. */
bool companion_s3_lan_http_server_bind_wifi_provisioning_owner(
    companion_s3_wifi_provisioning_owner_t *owner);

/* Binds the target-owned session fact/ID adapter before listener startup. The
 * HTTP route remains unavailable when no adapter is bound. */
bool companion_s3_lan_http_server_bind_session_bootstrap_adapter(
    companion_s3_session_bootstrap_target_adapter_t *adapter);

/* Binds the target-entropy, physical-serial administrator pairing owner. The
 * LAN response never contains the active pairing code. */
bool companion_s3_lan_http_server_bind_administrator_pairing(
    companion_s3_administrator_pairing_t *pairing);
bool companion_s3_lan_http_server_bind_owner_identity(companion_s3_owner_identity_target_t *owner);
bool companion_s3_lan_http_server_bind_member_directory(
    companion_s3_member_directory_target_t *members);
bool companion_s3_lan_http_server_bind_radio_control(const companion_s3_radio_control_ops_t *ops);

/* Binds the target main-loop owner for authenticated Xiaozhi provisioning and
 * interaction requests. HTTP callbacks only queue requests into this owner. */
bool companion_s3_lan_http_server_bind_xiaozhi_interaction_owner(
    companion_s3_xiaozhi_interaction_owner_t *owner);

/* Binds the fixed-memory ESP-Claw target bridge before listener startup. */
bool companion_s3_lan_http_server_bind_espclaw_bridge(companion_s3_espclaw_target_bridge_t *bridge);

bool companion_s3_lan_http_server_bind_espclaw_wechat_owner(
    companion_s3_espclaw_wechat_owner_t *owner);
bool companion_s3_lan_http_server_bind_espclaw_wechat_target(
    companion_s3_espclaw_wechat_target_t *target);

/* Binds the target camera provider before listener startup. A NULL provider
 * leaves the route explicitly unavailable rather than producing synthetic
 * media. */
bool companion_s3_lan_http_server_bind_photo_provider(
    companion_s3_lan_http_photo_provider_fn provider, void *context);

/* An optional observer receives one already-authorized photo buffer while the
 * photo handler
 * still owns its media lease. It cannot capture or retain media. */
bool companion_s3_lan_http_server_bind_face_observer(
    companion_s3_lan_http_face_observer_fn observer, void *context);

/* Delivers one externally authenticated WeChat message through the same
 * bridge and target queue as the LAN/PWA skill path. The transport owns
 * signature verification and must provide a bounded parsed view. */
bool companion_s3_lan_http_server_submit_wechat(const companion_s3_wechat_message_view_t *message,
                                                companion_s3_espclaw_target_result_t *result);

/**
 * Owner: the S3 ESP-IDF target adapter. Starts one bounded LAN HTTP listener and stores accepted
 * high-level intent frames in a one-item static queue. The caller owns and must retain runtime;
 * runtime session, connectivity, and privacy facts must come from separately authenticated
 * adapters. Return/error: ESP_OK or an ESP-IDF startup/registration error. A stopped-generation
 * completion token can conservatively delay restart until its late completion is acknowledged.
 * It configures no network interface, credential, UART, pin, or hardware resource. Call context:
 * one lifecycle owner task; not an ISR. Start and stop must not run concurrently with each other.
 * Blocking behavior is limited to ESP-IDF HTTP server startup.
 */
esp_err_t companion_s3_lan_http_server_start(companion_s3_lan_http_runtime_t *runtime);

/* Reports whether the target-owned HTTP listener remains attached after a lifecycle attempt. */
bool companion_s3_lan_http_server_is_attached(void);

/**
 * Closes LAN admission while retaining the queue and runtime for cancellation.
 * The lifecycle owner must call this before draining accepted intents and then
 * call companion_s3_lan_http_server_stop to detach the server handles.
 */
esp_err_t companion_s3_lan_http_server_begin_stop(void);

/**
 * Stops the target-owned listener. Stop marks the listener as stopping, rejects new adapter
 * operations, waits for the current serialized operation, then releases the HTTP server and
 * handles. A failed mutex handoff quarantines the adapter; a later begin-stop performs the
 * queue/reservation recovery without taking the quarantined mutex, and stop then detaches the
 * listener without admitting more work. Call context: one lifecycle owner task; not an ISR.
 * Blocking behavior includes the ESP-IDF server stop and one in-flight adapter operation.
 */
esp_err_t companion_s3_lan_http_server_stop(void);

/**
 * Owner: the separately authenticated LAN session adapter. Nonblocking; serializes a validated
 * session update with request admission. A changed admission fact invalidates queued work, which
 * is revalidated by take_intent before forwarding. This function does not validate credentials
 * itself. A changed admission fact cancels the one queued item while the runtime mutex is held and
 * releases its scheduler reservation before the update is published; an already taken item
 * remains owned until completion. Return/error: false before server start, for invalid input,
 * while the runtime is busy, when a queued reservation cannot be safely cancelled, or while stop
 * is quiescing the listener. Call context: task or callback; not an ISR. Stop cannot clear the
 * runtime or mutex while this operation is in flight.
 */
bool companion_s3_lan_http_server_set_session(companion_role_t role, uint32_t session_id,
                                              uint32_t started_ms, bool temporary_photo_granted);

/* Validates a target-owned, already-issued session grant against the current
 * LAN runtime. It accepts no untrusted HTTP fields and does not mint roles. */
companion_s3_session_check_t
companion_s3_lan_http_server_check_session(const companion_s3_session_grant_t *grant,
                                           bool require_administrator);
bool companion_s3_lan_http_server_authorize_session(const companion_s3_session_grant_t *grant,
                                                    bool require_administrator);

/* Nonblocking, serialized connectivity update; a changed fact cancels queued work. */
bool companion_s3_lan_http_server_set_connectivity(companion_s3_connectivity_t connectivity);

/* Nonblocking, serialized physical/logical privacy update; a changed fact cancels queued work. */
bool companion_s3_lan_http_server_set_privacy(const companion_s3_privacy_context_t *privacy);

/* Nonblocking, serialized update from one CRC-decoded U5 telemetry frame.
 * received_at_ms is always generated by the S3 monotonic clock. */
bool companion_s3_lan_http_server_set_u5_telemetry(
    const companion_uart_u5_telemetry_frame_t *telemetry, uint32_t received_at_ms);

/* Nonblocking update from one CRC-decoded, identity-free U5 affect frame.
 * Freshness is based only on the S3 receive timestamp. */
bool companion_s3_lan_http_server_set_u5_affect_context(
    const companion_uart_affect_context_frame_t *affect, uint32_t received_at_ms);

/* Services UTC retention and commits a dirty encrypted history snapshot.
 * Call from the S3 owner loop; persistent writes occur only after a new hour
 * bucket or expiry changes the bounded seven-day snapshot. */
void companion_s3_lan_http_server_service_mood_history(void);

/* Cancels all queued work while preserving the ownership of any taken request. */
bool companion_s3_lan_http_server_cancel_queued_intents(void);

/**
 * Owner: the future S3-to-U5 transport task. Nonblocking; copies one queued fixed-size intent
 * frame to caller-owned storage and returns its request ID. A successful take does not release a
 * high-load reservation; call companion_s3_lan_http_server_complete after downstream completion.
 * If admission facts changed, or the mutex handoff fails after dequeue, the result is TAKE_ERROR
 * with a nonzero request ID when ownership was transferred; completion must still acknowledge it.
 * TAKE_BUSY leaves ownership untouched and returns zero frame length and request ID for retry.
 * No UART access occurs here. Call context: task; not an ISR.
 */
companion_s3_target_take_result_t
companion_s3_lan_http_server_take_intent(uint8_t *intent_frame, size_t intent_frame_capacity,
                                         size_t *intent_frame_length, uint32_t *request_id);

/* Completes a taken request; releases a matching photo/speech reservation and
 * acknowledges non-reserving intents without changing scheduler state. A matching
 * stopped-generation token is acknowledged without touching a new server instance. */
bool companion_s3_lan_http_server_complete(uint32_t request_id);

#endif
