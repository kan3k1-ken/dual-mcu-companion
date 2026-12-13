#include "lan_http_server.h"
#include "ai_target_composition.h"
#include "audio_target_adapter.h"
#include "audio_hil_playback_probe.h"
#include "ble_gatt_transport.h"
#include "biometric_fact_provider.h"
#include "camera_perception_target_composition.h"
#include "ov2640_esp_camera_adapter.h"
#include "ov2640_target_binding.h"
#include "esp_sr_voice_service.h"
#include "esp_sr_voice_runtime.h"
#include "espclaw_target_bridge.h"
#include "espclaw_official_adapter.h"
#include "espclaw_provider_provisioning_owner.h"
#include "espclaw_provider_provisioning_target.h"
#include "espclaw_official_wechat_login_target.h"
#include "espclaw_wechat_owner.h"
#include "espclaw_wechat_provider_bridge.h"
#include "espclaw_wechat_target.h"
#include "i2s_audio_backend.h"
#include "local_model_target_backend.h"
#include "local_model_sd_backend.h"
#include "local_model_inference_target.h"
#include "local_model_resident_assets.h"
#include "local_model_runtime.h"
#include "network_state.h"
#include "network_target_adapter.h"
#include "wifi_provisioning.h"
#include "xiaozhi_interaction_service.h"
#include "xiaozhi_interaction_owner.h"
#include "xiaozhi_provisioning.h"
#include "xiaozhi_interaction_target_adapter.h"
#include "xiaozhi_activation_target.h"
#include "xiaozhi_activation_system_info.h"
#include "xiaozhi_observation_bridge.h"
#include "xiaozhi_assistant_affect_bridge.h"
#include "xiaozhi_opus_audio_target.h"
#include "xiaozhi_audio_handoff.h"
#include "xiaozhi_opus_audio_uplink_target.h"
#include "xiaozhi_websocket_target.h"
#include "xiaozhi_wake_request.h"
#include "offline_voice_target_backend.h"
#include "sd_storage_backend.h"
#include "face_recognition_target.h"
#include "esp_jpeg_dec.h"
#include "face_model_deployment.h"
#include "offline_tts_asset.h"
#include "alarm_target.h"
#include "cota_file.h"
#include "cota_read_service.h"
#include "cota_successor_binding.h"
#include "cota_successor_preparation.h"
#include "cota_successor_boot.h"
#include "cota_admission.h"
#include "cota_trust_coordinator.h"
#include "cota_first_provision.h"
#include "cota_nvs_preserve.h"
#include "cota_storage_witness.h"
#include "cota_storage_snapshot.h"
#include "cota_fe_install.h"
#include "cota_deployment.h"
#include "cota_partition_identity.h"
#include "storage_service.h"
#include "session_bootstrap_biometric_adapter.h"
#include "administrator_pairing.h"
#include "member_directory_target.h"
#include "owner_identity_target.h"
#include "radio_control.h"
#include "target_runtime.h"
#include "online_ai_target_backend.h"
#include "online_ai_provisioning.h"
#include "online_ai_provisioning_owner.h"
#include "online_ai_runtime.h"
#include "online_ai_target_service.h"
#include "s3_u5_affect_context.h"
#include "s3_cota_session_owner.h"
#include "s3_cota_pair_record.h"
#include "cota_remote_bridge_target.h"
#include "s3_cota_pair_usb.h"
#include "esp_memory_utils.h"
#include "s3_cota_install_request.h"
#include "s3_cota_admit_owner.h"
#include "s3_cota_image_sender.h"
#include "s3_cota_u5_staged_binding.h"
#include "s3_cota_s3_activation_binding.h"
#include "s3_cota_s3_staging_binding.h"
#include "s3_cota_coordinator_phase_binding.h"
#include "s3_cota_u5_trial_ready_binding.h"
#include "s3_cota_u5_trial_owner.h"
#include "s3_cota_u5_rollback_owner.h"
#include "s3_cota_u5_snapshot_owner.h"
#include "s3_cota_u5_durable_state_reconciliation.h"
#include "s3_cota_first_selection.h"
#include "s3_cota_u5_health_owner.h"
#include "s3_cota_u5_decision_owner.h"
#include "s3_cota_reconnect.h"
#include "s3_cota_probe.h"
#include "s3_cota_trusted_facts.h"
#include "s3_cota_decision_binding.h"
#include "s3_cota_decision_nvs.h"
#include "s3_cota_floor_nvs.h"
#include "s3_cota_pair_finalization.h"
#include "s3_cota_candidate_boot_nvs.h"
#include "s3_cota_health_nvs.h"
#include "s3_cota_trial_runtime.h"
#include "u5_uart_backend.h"
#include "pwa_state_api.h"
#include "joint_ota_coordinator.h"
#include "joint_ota_nvs.h"
#include "ota_target_backend.h"
#include "wifi_provisioning_owner.h"

#include "esp_tts.h"
#include "esp_tts_voice_xiaole.h"
#include "esp_wifi.h"

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_app_desc.h"
#include "esp_flash_encrypt.h"
#include "esp_secure_boot.h"
#include "esp_ota_ops.h"
#include "esp_attr.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_partition.h"
#include "esp_psram.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_system.h"
#if defined(CONFIG_BT_NIMBLE_ENABLED) && CONFIG_BT_NIMBLE_ENABLED
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#endif
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include <stdatomic.h>

static const char *const TAG = "companion_lan_http";
/* The installed product model is the official Chinese 你好小智 WakeNet
 * model; keep the protocol text UTF-8 without exposing credentials. */
static const char XIAOZHI_WAKE_WORD[] = "\xE4\xBD\xA0\xE5\xA5\xBD\xE5\xB0\x8F\xE6\x99\xBA";

/* HIL Scenario 6 only. Default remains fail-closed (facts stay 0/false at
 * init). Admission uses the reviewed 3.3 V Mini module on the S3 3V3 pin;
 * there is no DMM reading. Mount/write failure quarantines the interface. */
#ifndef COMPANION_S3_HIL_SD_ADMIT
#define COMPANION_S3_HIL_SD_ADMIT 0
#endif

#ifndef COMPANION_S3_PRODUCT_SD_ENABLED
#define COMPANION_S3_PRODUCT_SD_ENABLED 0
#endif

#ifndef COMPANION_S3_DIAGNOSTIC_BOOT_STAGE
#define COMPANION_S3_DIAGNOSTIC_BOOT_STAGE 0
#endif

#ifndef COMPANION_S3_HIL_CAMERA_ADMIT
#define COMPANION_S3_HIL_CAMERA_ADMIT 0
#endif

#ifndef COMPANION_S3_HIL_AUDIO_ADMIT
#define COMPANION_S3_HIL_AUDIO_ADMIT 0
#endif

#ifndef COMPANION_S3_HIL_AUDIO_PLAYBACK_ADMIT
#define COMPANION_S3_HIL_AUDIO_PLAYBACK_ADMIT 0
#endif

#ifndef COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC
#define COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC 0
#endif

#if COMPANION_S3_HIL_SD_ADMIT
static void companion_s3_hil_sd_admit(companion_s3_sd_storage_backend_t *backend) {
    static const char k_path[] = "/logs/hil-s3-sd-r1.log";
    static const char k_cleanup_path[] = "/sdcard/logs/hil-s3-sd-r1.log";
    static const char k_cleanup_pending_path[] = "/sdcard/logs/hil-s3-sd-r1.log.pending";
    static const uint8_t k_payload[] = "companion-s3-hil-sd-20260825-r1\n";
    companion_s3_storage_mount_facts_t mount_facts;
    companion_s3_storage_write_manifest_t manifest;
    companion_s3_storage_commit_evidence_t evidence;
    uint8_t reread_digest[COMPANION_S3_STORAGE_SHA256_BYTES];
    uint32_t reread_bytes = 0U;
    size_t i;

    ESP_LOGW(TAG, "HIL SD admit: scenario=6 port=COM21 gpio=CS10/MOSI11/MISO12/SCK13 "
                  "supply=attested-3V3+P-01 residual=no-DMM");
    if (!companion_s3_sd_storage_backend_set_verified_facts(backend, true, 3300U)) {
        ESP_LOGE(TAG, "HIL SD admit rejected facts; interface quarantined");
        return;
    }
    if (!companion_s3_sd_storage_backend_read_mount_facts(backend, &mount_facts) ||
        !mount_facts.card_identified) {
        ESP_LOGE(TAG, "HIL SD mount failed; interface quarantined");
        return;
    }
    ESP_LOGI(TAG, "HIL SD mount ok card=1 fs=FAT32 mv=%u",
             (unsigned)mount_facts.measured_supply_mv);

    /* This is a dedicated repeatable HIL fixture. Never remove product data;
     * only the fixed evidence file from this scenario is cleaned before a
     * rerun so a previous interrupted boot cannot cause EEXIST. */
    (void)remove(k_cleanup_path);
    (void)remove(k_cleanup_pending_path);

    (void)memset(&manifest, 0, sizeof(manifest));
    manifest.byte_count = (uint32_t)(sizeof(k_payload) - 1U);
    if (mbedtls_sha256(k_payload, manifest.byte_count, manifest.sha256, 0) != 0) {
        ESP_LOGE(TAG, "HIL SD hash prepare failed; interface quarantined");
        return;
    }
    if (!companion_s3_sd_storage_backend_begin_write(backend, k_path, sizeof(k_path), &manifest)) {
        ESP_LOGE(TAG, "HIL SD begin write failed errno=%d (%s); interface quarantined", errno,
                 strerror(errno));
        (void)companion_s3_sd_storage_backend_abort_write(backend);
        return;
    }
    if (!companion_s3_sd_storage_backend_write_chunk(backend, k_payload, manifest.byte_count)) {
        ESP_LOGE(TAG, "HIL SD write chunk failed errno=%d (%s); interface quarantined", errno,
                 strerror(errno));
        (void)companion_s3_sd_storage_backend_abort_write(backend);
        return;
    }
    if (!companion_s3_sd_storage_backend_commit_write(backend, &evidence) || !evidence.hash_valid) {
        ESP_LOGE(TAG, "HIL SD commit/hash mismatch; interface quarantined");
        return;
    }
    if (!companion_s3_sd_storage_backend_hash_committed(
            backend, k_path, sizeof(k_path), manifest.byte_count, reread_digest, &reread_bytes) ||
        reread_bytes != manifest.byte_count ||
        memcmp(reread_digest, evidence.sha256, sizeof(reread_digest)) != 0) {
        ESP_LOGE(TAG, "HIL SD sustained reread failed; interface quarantined");
        return;
    }
    {
        char hex[65];
        for (i = 0; i < sizeof(evidence.sha256); ++i) {
            (void)snprintf(&hex[i * 2U], 3, "%02x", evidence.sha256[i]);
        }
        hex[64] = '\0';
        ESP_LOGI(TAG, "HIL SD write ok bytes=%u sha256=%s", (unsigned)evidence.written_byte_count,
                 hex);
    }
}
#endif

#if COMPANION_S3_PRODUCT_SD_ENABLED
static void companion_s3_product_sd_admit(companion_s3_sd_storage_backend_t *backend) {
    companion_s3_storage_mount_facts_t mount_facts;
    if (backend == NULL ||
        !companion_s3_sd_storage_backend_set_verified_facts(backend, true, 3300U) ||
        !companion_s3_sd_storage_backend_read_mount_facts(backend, &mount_facts) ||
        !mount_facts.card_identified) {
        ESP_LOGW(TAG, "Product MicroSD mount unavailable; storage remains fail-closed");
        return;
    }
    ESP_LOGI(TAG, "Product MicroSD mounted card=1 fs=FAT32 mv=%u",
             (unsigned)mount_facts.measured_supply_mv);
}
#endif
static companion_s3_target_runtime_t target_runtime;
static companion_s3_espclaw_target_bridge_t espclaw_bridge;
static companion_s3_espclaw_wechat_target_t *espclaw_wechat_target;
static companion_s3_espclaw_wechat_owner_t espclaw_wechat_owner;
static bool espclaw_wechat_ready;
static companion_s3_espclaw_provider_bridge_t espclaw_provider_bridge;
static bool espclaw_provider_bridge_ready;
static companion_s3_network_state_t network_state;
static companion_s3_network_target_adapter_t network_target_adapter;
static companion_s3_wifi_credentials_t wifi_credentials;
static companion_s3_session_id_source_t session_id_source;
static companion_s3_biometric_fact_provider_t biometric_fact_provider;
static companion_s3_session_bootstrap_biometric_adapter_t biometric_session_adapter;
static companion_s3_session_bootstrap_target_adapter_t session_bootstrap_adapter;
static companion_s3_administrator_pairing_t administrator_pairing;
static companion_s3_owner_identity_target_t owner_identity_target;
static companion_s3_member_directory_target_t member_directory_target;
static SemaphoreHandle_t radio_control_mutex;
static StaticSemaphore_t radio_control_mutex_storage;
static companion_s3_local_model_target_backend_t local_model_backend;
/* Task-only model state must not consume the camera's internal DMA heap. */
static EXT_RAM_BSS_ATTR companion_s3_local_model_inference_target_t local_model_inference_target;
static companion_s3_local_model_inference_t local_model_inference;
static companion_s3_local_model_runtime_t local_model_runtime;
/* HTTP credentials and request state are task-only, not DMA or ISR storage. */
static EXT_RAM_BSS_ATTR companion_s3_online_ai_target_backend_t online_ai_backend;
static companion_s3_scheduler_state_t scheduler;
static companion_s3_ov2640_esp_camera_adapter_t ov2640_camera_adapter;
static companion_s3_face_recognition_target_t face_recognition_target;
static companion_s3_face_model_deployment_t face_model_deployment;
static EXT_RAM_BSS_ATTR companion_cota_file_store_t cota_file_store;
static companion_s3_camera_perception_target_composition_t camera_perception_target;
static companion_local_voice_provider_t local_voice_provider;
static companion_s3_offline_voice_target_backend_t offline_voice_backend;
static companion_s3_local_voice_runtime_adapter_t offline_voice_runtime;
static esp_tts_handle_t offline_tts;
static esp_tts_voice_t *offline_tts_voice;
static uint8_t *offline_tts_voice_data;
static bool offline_tts_asset_verified;
static bool offline_tts_asset_retry_scheduled;
static uint32_t offline_tts_asset_retry_at_ms;
static bool offline_voice_runtime_ready;
typedef enum {
    OFFLINE_VOICE_FEEDBACK_NONE = 0,
    OFFLINE_VOICE_FEEDBACK_WAKE,
    OFFLINE_VOICE_FEEDBACK_TIMEOUT,
    OFFLINE_VOICE_FEEDBACK_CLOUD_UNAVAILABLE
} offline_voice_feedback_kind_t;
static offline_voice_feedback_kind_t offline_voice_feedback_pending;
static uint32_t offline_voice_feedback_next_request_id;
static companion_s3_esp_sr_voice_service_t esp_sr_voice_service;
static companion_s3_esp_sr_voice_model_backend_t esp_sr_voice_model;
static companion_s3_esp_sr_voice_runtime_t esp_sr_voice_runtime;
static companion_s3_i2s_audio_backend_t i2s_audio_backend;
static companion_s3_audio_rx_arbiter_t audio_rx_arbiter;
static companion_s3_audio_target_adapter_t audio_target;
static companion_s3_u5_uart_backend_t u5_uart_backend;
static companion_s3_pwa_source_facts_t u5_telemetry_facts;
static companion_s3_cota_session_owner_t cota_session_owner;
static companion_s3_cota_pair_record_store_t cota_pair_record;
static companion_s3_cota_admit_owner_t cota_admit_owner;
static companion_s3_cota_image_sender_t cota_image_sender;
static companion_s3_cota_u5_trial_owner_t cota_u5_trial_owner;
static EXT_RAM_BSS_ATTR companion_s3_cota_u5_rollback_owner_t cota_u5_rollback_owner;
static bool cota_rollback_candidate_phase;
static uint32_t cota_rollback_phase_started_ms;
static bool cota_rollback_phase_started;
static EXT_RAM_BSS_ATTR companion_s3_cota_u5_snapshot_owner_t cota_u5_snapshot_owner;
static EXT_RAM_BSS_ATTR companion_s3_cota_u5_durable_state_owner_t cota_u5_durable_state_owner;
static EXT_RAM_BSS_ATTR companion_s3_cota_u5_health_owner_t cota_u5_health_owner;
static EXT_RAM_BSS_ATTR companion_s3_cota_u5_decision_owner_t cota_u5_decision_owner;
static companion_s3_cota_reconnect_t cota_reconnect;
static companion_s3_cota_probe_t cota_probe;
static EXT_RAM_BSS_ATTR companion_cota_read_service_t cota_read_service;
static EXT_RAM_BSS_ATTR companion_cota_trust_nvs_t cota_trust_nvs;
static EXT_RAM_BSS_ATTR companion_cota_trust_coordinator_t cota_trust_coordinator;
static EXT_RAM_BSS_ATTR companion_cota_admission_t cota_admission;
static EXT_RAM_BSS_ATTR companion_cota_workspace_t cota_admission_workspace;
static companion_joint_ota_nvs_t joint_ota_nvs;
static companion_joint_ota_t joint_ota;
static companion_joint_ota_journal_snapshot_t joint_ota_snapshot;
static companion_s3_cota_decision_nvs_t cota_decision_nvs;
static companion_s3_cota_floor_nvs_t cota_floor_nvs;
static companion_s3_cota_candidate_boot_nvs_t cota_candidate_boot_nvs;
static companion_s3_cota_candidate_boot_identity_t cota_candidate_boot_identity;
static companion_s3_cota_health_nvs_t cota_health_nvs;
static companion_s3_cota_trial_runtime_t cota_trial_runtime;
static uint32_t cota_local_health_last_sample_ms;
static bool cota_local_health_sampled;
static bool cota_health_nvs_ready;
static uint32_t cota_runtime_step_observed_ms;
static bool cota_runtime_step_observed;
static bool cota_maintenance_step_observed;
static companion_s3_ota_target_backend_t s3_ota_backend;
static companion_s3_cota_admit_selection_t cota_admit_selection;
typedef struct {
    companion_s3_session_grant_t administrator;
    companion_cota_file_id_t package;
} cota_first_request_t;
static QueueHandle_t cota_first_queue;
static StaticQueue_t cota_first_queue_control;
static uint8_t cota_first_queue_storage[sizeof(cota_first_request_t)];
static atomic_bool cota_first_busy;
static cota_first_request_t cota_first_request;
static QueueHandle_t cota_install_queue;
static StaticQueue_t cota_install_queue_control;
static uint8_t cota_install_queue_storage[sizeof(companion_s3_cota_install_request_t)];
static atomic_bool cota_install_busy;
static companion_s3_cota_install_owner_t cota_install_owner;
static bool cota_install_block_reported;
typedef struct {
    companion_s3_session_grant_t administrator;
    uint8_t capsule[COMPANION_COTA_TRUST_WIRE_CAPSULE_BYTES];
    size_t capsule_bytes;
    uint32_t queued_at_ms;
} cota_trust_request_t;
static QueueHandle_t cota_trust_queue;
static StaticQueue_t cota_trust_queue_control;
static uint8_t cota_trust_queue_storage[sizeof(cota_trust_request_t)];
static cota_trust_request_t cota_trust_request;
static atomic_bool cota_trust_busy;
static bool cota_trust_active;
static bool cota_trust_request_pending;
static bool cota_trust_write_window;
static bool cota_trust_abandon_window;
static bool cota_trust_durable_refresh;
/* Diagnostic only; never grants authority or persists state. */
static uint32_t cota_trust_gate_refusal;
static unsigned cota_trust_attempts;
static uint32_t cota_trust_retry_at_ms;
static companion_s3_cota_first_source_t cota_first_source;
static companion_s3_cota_snapshot_t cota_first_commit_s3_snapshot;
static companion_cota_file_reader_t cota_first_reader;
static companion_cota_package_verifier_t cota_successor_verifier;
static companion_cota_successor_anchor_t cota_successor_anchor;
static companion_cota_manifest_t cota_successor_manifest;
static uint8_t cota_successor_session[COMPANION_S3_COTA_SESSION_BYTES];
static bool cota_successor_initial_refresh;
static bool cota_successor_final_refresh;
static bool cota_successor_checked;
static bool cota_successor_trial_predecessor;
static companion_cota_read_service_t cota_successor_read_service;
static companion_s3_cota_snapshot_t cota_successor_source_snapshot;
static bool cota_successor_transfer_active;
static bool cota_successor_prepare_pending;
static bool cota_successor_health_active;
static uint32_t cota_successor_health_started_ms;
#define COTA_SUCCESSOR_FIRST_HEALTH_TIMEOUT_MS 10000U
static companion_s3_cota_u5_health_owner_t cota_successor_health_owner;
static bool cota_successor_install_ready;
static uint32_t cota_successor_install_ready_ms;
static bool cota_successor_install_window;
static companion_s3_ota_target_backend_t cota_successor_staging;
static bool cota_successor_prepare_read_only;
static bool cota_successor_peer_prepared_window;
static uint8_t cota_successor_prepare_digest[32];
static companion_joint_ota_nvs_t cota_successor_joint_nvs;
static companion_joint_ota_t cota_successor_joint;
static companion_joint_ota_nvs_t cota_successor_health_nvs;
static companion_joint_ota_t cota_successor_health_joint;
static EXT_RAM_BSS_ATTR struct {
    companion_cota_file_reader_t reader;
    companion_cota_workspace_t workspace;
    companion_cota_package_verifier_t verifier;
    companion_cota_successor_anchor_t anchor;
    companion_cota_manifest_t manifest;
    companion_s3_successor_boot_hint_t hint;
    companion_joint_ota_journal_snapshot_t trial;
    companion_s3_cota_u5_health_owner_t health;
    companion_s3_cota_u5_decision_owner_t decision;
    companion_s3_cota_u5_snapshot_owner_t decision_snapshot;
    companion_s3_cota_u5_health_expected_t health_expected;
    uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t decision_digest[32];
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    const esp_partition_t *source;
    uint32_t retry_at_ms;
    uint32_t last_health_sequence;
    uint32_t last_health_received_ms;
    unsigned scan_attempts;
    uint8_t pending_boot_goal;
    uint8_t verified_boots;
    bool package_verified, record_window, finished, health_logged, decision_window, decision_ready;
    bool decision_peer_logged;
} cota_successor_boot;
static bool cota_successor_offer_sent;
static bool cota_successor_reply_pending;
static uint32_t cota_successor_transfer_start_ms;
static uint32_t cota_successor_query_ms;
static uint8_t cota_successor_wire[COMPANION_S3_COTA_FRAME_BYTES];
static companion_cota_file_reader_t cota_revalidation_reader;
static uint8_t cota_revalidation_session[COMPANION_S3_COTA_SESSION_BYTES];
static uint32_t cota_first_started_ms;
static uint32_t cota_first_last_capture_ms;
static bool cota_first_request_pending;
static bool cota_first_capture_attempted;
static bool cota_first_checking;
static bool cota_first_resuming;
static bool cota_first_commit_window;
static bool cota_first_persist_attempted;
static bool cota_admit_owner_ready;
static bool cota_admit_selection_ready;
static bool cota_file_store_ready;
static bool cota_trust_ready;
static bool cota_floor_ready;
static bool cota_admission_ready;
static bool cota_admission_revalidated;
static bool cota_image_sender_ready;
static bool cota_u5_trial_owner_ready;
static bool cota_u5_rollback_owner_ready;
static bool cota_u5_snapshot_owner_ready;
static bool cota_u5_durable_state_owner_ready;
static bool cota_u5_durable_state_attempted;
static bool cota_u5_durable_state_session_known;
static bool cota_u5_durable_source_idle;
static uint32_t cota_u5_durable_preinstall_transaction;
static uint32_t cota_u5_durable_source_observed_ms;
static uint32_t cota_u5_durable_state_retry_at_ms;
static uint8_t cota_u5_durable_state_session[COMPANION_S3_COTA_SESSION_BYTES];
static companion_s3_cota_u5_durable_reconciliation_t cota_u5_durable_reconciliation;
static bool cota_u5_health_owner_ready;
static bool cota_u5_decision_owner_ready;
static bool cota_u5_decision_peer_logged;
static bool cota_u5_decision_exchange_attempted;
static uint32_t cota_s3_confirmation_attempted_transaction;
static uint32_t cota_s3_confirmation_last_check_transaction;
static uint32_t cota_s3_confirmation_last_check_ms;
static uint32_t cota_u5_decision_exchange_last_attempt_ms;
static uint8_t cota_admission_binding[32];
static bool joint_ota_nvs_ready;
static bool joint_ota_snapshot_restored;
static bool joint_ota_write_window;
static bool cota_decision_nvs_ready;
static bool cota_decision_journal_empty;
static bool cota_decision_write_window;
static bool cota_candidate_boot_checked_this_boot;
static uint8_t cota_candidate_boot_attempts;
static uint32_t cota_decision_committed_transaction;
static uint8_t cota_decision_committed_digest[32];
static uint32_t cota_health_last_sample_ms;
static bool cota_health_sample_started;
static bool s3_ota_backend_ready;
static companion_s3_cota_snapshot_t cota_local_snapshot;
static uint32_t cota_local_snapshot_checked_at_ms;
static bool cota_local_snapshot_cached;
static bool cota_local_snapshot_valid;
enum { COTA_ADMISSION_BODY_BYTES = 264U };
static companion_s3_u5_affect_context_t u5_affect_context;
static bool esp_sr_voice_ready;
static companion_s3_sd_storage_backend_t sd_storage_backend;
static EXT_RAM_BSS_ATTR companion_s3_local_model_sd_backend_t local_model_sd_backend;
static companion_s3_local_model_resident_assets_t local_model_resident_assets;
static companion_s3_ai_target_composition_t ai_target_composition;
static companion_s3_online_ai_runtime_t online_ai_runtime;
static companion_s3_online_ai_target_service_t online_ai_target_service;
static companion_s3_online_ai_provisioning_owner_t online_ai_provisioning_owner;
static companion_s3_espclaw_provider_provisioning_owner_t espclaw_provider_provisioning_owner;
static companion_s3_espclaw_official_wechat_login_target_t espclaw_official_wechat_login_target;
static bool espclaw_official_wechat_login_ready;
static bool espclaw_official_wechat_store_completion_pending;
static bool espclaw_official_wechat_store_completed;
static companion_s3_wifi_provisioning_owner_t wifi_provisioning_owner;
static companion_s3_ble_gatt_transport_t ble_gatt_transport;
static companion_s3_xiaozhi_target_t xiaozhi_target;
static companion_s3_xiaozhi_opus_audio_target_t xiaozhi_opus_audio_target;
static companion_s3_xiaozhi_opus_audio_uplink_target_t xiaozhi_opus_audio_uplink_target;
static companion_s3_xiaozhi_interaction_target_adapter_t xiaozhi_interaction_adapter;
static companion_s3_xiaozhi_interaction_service_t xiaozhi_interaction_service;
static companion_s3_xiaozhi_interaction_owner_t xiaozhi_interaction_owner;
static companion_s3_xiaozhi_observation_bridge_t xiaozhi_observation_bridge;
static companion_s3_xiaozhi_assistant_affect_bridge_t xiaozhi_assistant_affect_bridge;
static companion_uart_assistant_affect_frame_t xiaozhi_assistant_affect_tx;
static bool xiaozhi_assistant_affect_tx_pending;
static bool xiaozhi_interaction_owner_ready;
static bool xiaozhi_opus_uplink_ready;
static bool xiaozhi_audio_handoff_active;
static bool u5_uart_ready;
static bool cota_session_owner_ready;
/* Serialized UART owner: clear only after leaving recovery or starting a retry. */
static bool cota_recovery_reported;
static void cota_first_selection_cancel(const char *reason);
static void cota_revalidation_abort(void);
static bool cota_install_authorized(uint32_t now_ms);
static bool cota_successor_install_facts(const companion_s3_session_grant_t *administrator,
                                         companion_s3_cota_install_facts_t *facts);
static bool cota_install_candidate_verification_facts(bool *s3_verified, bool *u5_verified);
static bool cota_durable_admission_current(void);
static bool cota_trial_admission_current(void);
static companion_s3_xiaozhi_activation_target_t xiaozhi_activation_target;
static bool xiaozhi_activation_task_ready;
static volatile bool xiaozhi_ota_first_check_complete;
static companion_s3_xiaozhi_session_config_t xiaozhi_pending_session;
static volatile bool xiaozhi_activation_session_pending;
static bool xiaozhi_autonomous_start_requested;
static companion_s3_xiaozhi_wake_request_t xiaozhi_wake_request;
static bool ai_target_ready;
static bool online_ai_task_ready;
static bool local_model_prepare_attempted;
static bool local_model_inference_ready;
static bool camera_perception_target_ready;
static bool ble_gatt_transport_initialized;
static bool ble_gatt_transport_started;
static bool ble_gatt_provider_ready_fact;

static bool target_radio_observe(void *context, companion_s3_radio_snapshot_t *snapshot) {
    wifi_mode_t mode = WIFI_MODE_NULL;
    (void)context;
    if (snapshot == NULL) {
        return false;
    }
    if (esp_wifi_get_mode(&mode) == ESP_OK && mode != WIFI_MODE_NULL) {
        companion_s3_connectivity_t connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        snapshot->wifi_enabled = true;
        if (companion_s3_network_target_adapter_bootstrap_active(&network_target_adapter)) {
            snapshot->wifi_status = COMPANION_S3_RADIO_STATUS_SOFTAP_RECOVERY;
        } else if (companion_s3_network_state_read(&network_state, &connectivity) &&
                   connectivity == COMPANION_S3_CONNECTIVITY_ONLINE) {
            snapshot->wifi_status = COMPANION_S3_RADIO_STATUS_ONLINE;
        } else {
            snapshot->wifi_status = COMPANION_S3_RADIO_STATUS_DEGRADED;
        }
    } else {
        snapshot->wifi_enabled = false;
        snapshot->wifi_status = COMPANION_S3_RADIO_STATUS_OFF;
    }
    if (radio_control_mutex == NULL ||
        xSemaphoreTake(radio_control_mutex, pdMS_TO_TICKS(200U)) != pdTRUE) {
        snapshot->bluetooth_enabled = false;
        snapshot->bluetooth_status = COMPANION_S3_RADIO_STATUS_UNAVAILABLE;
        snapshot->bluetooth_reason = "RESOURCE_BUSY";
        return true;
    }
    if (!ble_gatt_transport_initialized) {
        snapshot->bluetooth_enabled = false;
        snapshot->bluetooth_status = COMPANION_S3_RADIO_STATUS_UNAVAILABLE;
        snapshot->bluetooth_reason = "RADIO_UNAVAILABLE";
    } else if (!ble_gatt_transport_started) {
        snapshot->bluetooth_enabled = false;
        snapshot->bluetooth_status = ble_gatt_provider_ready_fact
                                         ? COMPANION_S3_RADIO_STATUS_OFF
                                         : COMPANION_S3_RADIO_STATUS_UNAVAILABLE;
        snapshot->bluetooth_reason =
            ble_gatt_provider_ready_fact ? "OK" : "BLE_POP_PROVIDER_UNAVAILABLE";
    } else {
        const companion_s3_ble_gatt_transport_state_t state =
            companion_s3_ble_gatt_transport_state(&ble_gatt_transport);
        snapshot->bluetooth_enabled = true;
        snapshot->bluetooth_status = state == COMPANION_S3_BLE_GATT_TRANSPORT_CONNECTED
                                         ? COMPANION_S3_RADIO_STATUS_CONNECTED
                                         : COMPANION_S3_RADIO_STATUS_ADVERTISING;
        snapshot->bluetooth_reason = "OK";
    }
    (void)xSemaphoreGive(radio_control_mutex);
    return true;
}

static const char *target_radio_set_wifi(void *context, bool enabled) {
    wifi_mode_t mode = WIFI_MODE_NULL;
    (void)context;
    if (enabled) {
        if (esp_wifi_get_mode(&mode) != ESP_OK || mode == WIFI_MODE_NULL) {
            return esp_wifi_start() == ESP_OK ? "OK" : "WIFI_START_FAILED";
        }
        return "OK";
    }
    (void)esp_wifi_disconnect();
    return esp_wifi_stop() == ESP_OK ? "OK" : "WIFI_STOP_FAILED";
}

static const char *target_radio_set_bluetooth(void *context, bool enabled) {
    const char *reason = "OK";
    (void)context;
    if (radio_control_mutex == NULL ||
        xSemaphoreTake(radio_control_mutex, pdMS_TO_TICKS(500U)) != pdTRUE) {
        return "RESOURCE_BUSY";
    }
    if (!ble_gatt_transport_initialized) {
        reason = "RADIO_UNAVAILABLE";
    } else if (!enabled) {
        if (ble_gatt_transport_started) {
            (void)companion_s3_ble_gatt_transport_stop(&ble_gatt_transport);
            ble_gatt_transport_started = false;
        }
        reason = "OK";
    } else if (!ble_gatt_provider_ready_fact) {
        reason = "BLE_POP_PROVIDER_UNAVAILABLE";
    } else if (!ble_gatt_transport_started) {
        ble_gatt_transport_started = companion_s3_ble_gatt_transport_start(&ble_gatt_transport);
        reason = ble_gatt_transport_started ? "OK" : "BLE_START_FAILED";
    }
    (void)xSemaphoreGive(radio_control_mutex);
    return reason;
}

static const companion_s3_radio_control_ops_t radio_control_ops = {
    .context = NULL,
    .observe = target_radio_observe,
    .set_wifi = target_radio_set_wifi,
    .set_bluetooth = target_radio_set_bluetooth,
};
static uint32_t u5_heartbeat_sequence;
static uint32_t u5_last_heartbeat_ms;
static uint32_t main_stack_last_report_ms;

#define COMPANION_S3_XIAOZHI_ACTIVATION_POLL_MS 3000U
/* HTTPS certificate validation has a materially deeper call chain than the
 * queue-driven online_ai worker. HIL proved 4096 words overflows in this task;
 * keep the larger stack in PSRAM so ESP-SR and Wi-Fi retain internal RAM. */
#define COMPANION_S3_XIAOZHI_OTA_TASK_STACK_WORDS 8192U

#define COMPANION_S3_XIAOZHI_UUID_BYTES 16U
#define COMPANION_S3_XIAOZHI_UUID_TEXT_BYTES 36U

/* This buffer is prepared by app_main while the current stack is internal.
 * The PSRAM-backed TLS worker must never perform NVS/flash operations. */
static char xiaozhi_client_id[COMPANION_S3_XIAOZHI_OTA_ID_MAX + 1U];

static bool xiaozhi_uuid_is_valid(const char *value) {
    static const uint8_t hyphen_offsets[] = {8U, 13U, 18U, 23U};
    size_t index;

    if (value == NULL || strlen(value) != COMPANION_S3_XIAOZHI_UUID_TEXT_BYTES ||
        value[14] != '4' ||
        (value[19] != '8' && value[19] != '9' && value[19] != 'a' && value[19] != 'b')) {
        return false;
    }
    for (index = 0U; index < COMPANION_S3_XIAOZHI_UUID_TEXT_BYTES; ++index) {
        const bool hyphen = index == hyphen_offsets[0] || index == hyphen_offsets[1] ||
                            index == hyphen_offsets[2] || index == hyphen_offsets[3];
        if (hyphen ? value[index] != '-'
                   : !((value[index] >= '0' && value[index] <= '9') ||
                       (value[index] >= 'a' && value[index] <= 'f'))) {
            return false;
        }
    }
    return true;
}

static bool xiaozhi_get_or_create_client_id(char *client_id, size_t capacity) {
    nvs_handle_t handle;
    size_t stored_bytes = capacity;
    uint8_t uuid[COMPANION_S3_XIAOZHI_UUID_BYTES];
    int written;

    if (client_id == NULL || capacity < COMPANION_S3_XIAOZHI_UUID_TEXT_BYTES + 1U ||
        nvs_open("board", NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    if (nvs_get_str(handle, "uuid", client_id, &stored_bytes) == ESP_OK &&
        xiaozhi_uuid_is_valid(client_id)) {
        nvs_close(handle);
        return true;
    }
    for (size_t index = 0U; index < sizeof(uuid); index += sizeof(uint32_t)) {
        const uint32_t random = esp_random();
        (void)memcpy(&uuid[index], &random, sizeof(random));
    }
    uuid[6] = (uint8_t)((uuid[6] & 0x0fU) | 0x40U);
    uuid[8] = (uint8_t)((uuid[8] & 0x3fU) | 0x80U);
    written = snprintf(
        client_id, capacity, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        uuid[0], uuid[1], uuid[2], uuid[3], uuid[4], uuid[5], uuid[6], uuid[7], uuid[8], uuid[9],
        uuid[10], uuid[11], uuid[12], uuid[13], uuid[14], uuid[15]);
    if (written != COMPANION_S3_XIAOZHI_UUID_TEXT_BYTES ||
        nvs_set_str(handle, "uuid", client_id) != ESP_OK || nvs_commit(handle) != ESP_OK) {
        nvs_close(handle);
        return false;
    }
    nvs_close(handle);
    return true;
}

static bool xiaozhi_prepare_client_id_for_activation(void) {
    return xiaozhi_get_or_create_client_id(xiaozhi_client_id, sizeof(xiaozhi_client_id));
}

static bool xiaozhi_build_official_system_info(const uint8_t mac[6], const char *device_id,
                                               const char *client_id, char *json,
                                               size_t json_capacity, size_t *json_bytes) {
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip = {0};
    uint32_t flash_size = 0U;
    char compile_time[40];
    char elf_sha256[65];
    size_t index;

    if (mac == NULL || device_id == NULL || client_id == NULL || json == NULL ||
        json_bytes == NULL || app == NULL || esp_flash_get_size(NULL, &flash_size) != ESP_OK) {
        return false;
    }
    esp_chip_info(&chip);
    for (index = 0U; index < 32U; ++index) {
        (void)snprintf(&elf_sha256[index * 2U], sizeof(elf_sha256) - index * 2U, "%02x",
                       app->app_elf_sha256[index]);
    }
    if (snprintf(compile_time, sizeof(compile_time), "%sT%sZ", app->date, app->time) <= 0) {
        return false;
    }
    return companion_s3_xiaozhi_system_info_build(
        &(const companion_s3_xiaozhi_system_info_t){
            .flash_size_bytes = flash_size,
            .psram_size_bytes = esp_psram_get_size(),
            .minimum_free_heap_bytes = esp_get_minimum_free_heap_size(),
            .mac_address = device_id,
            .uuid = client_id,
            .chip_model_name = "esp32s3",
            .chip_model = (uint32_t)chip.model,
            .chip_cores = (uint32_t)chip.cores,
            .chip_revision = (uint32_t)chip.revision,
            .chip_features = (uint32_t)chip.features,
            .application_name = app->project_name,
            .application_version = app->version,
            .application_compile_time = compile_time,
            .idf_version = app->idf_ver,
            .application_elf_sha256 = elf_sha256,
        },
        json, json_capacity, json_bytes);
}

static void xiaozhi_official_activation_task(void *argument) {
    uint8_t mac[6] = {0};
    char device_id[COMPANION_S3_XIAOZHI_OTA_ID_MAX + 1U];
    char system_info[COMPANION_S3_XIAOZHI_SYSTEM_INFO_JSON_MAX + 1U];
    size_t system_info_bytes = 0U;
    companion_s3_connectivity_t connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
    companion_s3_xiaozhi_session_config_t session;
    uint32_t next_poll_ms = 0U;
    bool checked = false;
    bool announced_code = false;

    (void)argument;
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK ||
        snprintf(device_id, sizeof(device_id), "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1],
                 mac[2], mac[3], mac[4], mac[5]) <= 0 ||
        !xiaozhi_uuid_is_valid(xiaozhi_client_id) ||
        !companion_s3_xiaozhi_activation_target_init(&xiaozhi_activation_target, NULL, device_id,
                                                     xiaozhi_client_id) ||
        !xiaozhi_build_official_system_info(mac, device_id, xiaozhi_client_id, system_info,
                                            sizeof(system_info), &system_info_bytes)) {
        ESP_LOGW(TAG, "official Xiaozhi activation identity unavailable");
        xiaozhi_activation_task_ready = false;
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        if (!companion_s3_network_state_read(&network_state, &connectivity) ||
            connectivity != COMPANION_S3_CONNECTIVITY_ONLINE) {
            vTaskDelay(pdMS_TO_TICKS(1000U));
            continue;
        }
        if (!checked) {
            checked = companion_s3_xiaozhi_activation_target_check(&xiaozhi_activation_target,
                                                                   system_info, system_info_bytes);
            xiaozhi_ota_first_check_complete = true;
            if (!checked) {
                ESP_LOGW(TAG, "official Xiaozhi OTA check failed; retrying");
                vTaskDelay(pdMS_TO_TICKS(10000U));
                continue;
            }
            next_poll_ms = now_ms;
        }
        if (!announced_code) {
            const companion_s3_xiaozhi_activation_t *activation =
                companion_s3_xiaozhi_activation_target_code(&xiaozhi_activation_target);
            char activation_output[64];
            size_t activation_output_bytes = 0U;
            if (activation != NULL && companion_s3_xiaozhi_activation_format_code(
                                          activation, activation_output, sizeof(activation_output),
                                          &activation_output_bytes)) {
                ESP_LOGI(TAG, "%.*s", (int)activation_output_bytes, activation_output);
                announced_code = true;
            }
        }
        if (xiaozhi_activation_target.state.state == COMPANION_S3_XIAOZHI_ACTIVATION_ACTIVE) {
            if (companion_s3_xiaozhi_activation_target_session(&xiaozhi_activation_target, 30000U,
                                                               &session) &&
                session.endpoint_url != NULL && session.bearer_token != NULL &&
                session.device_id != NULL && session.client_id != NULL) {
                xiaozhi_pending_session = session;
                xiaozhi_activation_session_pending = true;
                ESP_LOGI(TAG, "official Xiaozhi activation accepted; persistence deferred");
            } else {
                ESP_LOGW(TAG,
                         "official Xiaozhi activation completed without usable websocket config");
            }
            vTaskDelete(NULL);
            return;
        }
        if ((int32_t)(now_ms - next_poll_ms) >= 0) {
            if (!companion_s3_xiaozhi_activation_target_activate(&xiaozhi_activation_target)) {
                ESP_LOGW(TAG, "official Xiaozhi activation poll failed");
            }
            next_poll_ms = now_ms + COMPANION_S3_XIAOZHI_ACTIVATION_POLL_MS;
        }
        vTaskDelay(pdMS_TO_TICKS(200U));
    }
}

typedef struct {
    companion_s3_online_ai_target_service_t *service;
    companion_s3_espclaw_wechat_target_t *target;
} espclaw_provider_bridge_context_t;

static espclaw_provider_bridge_context_t espclaw_provider_bridge_context;

/* The official Claw text remains provider-owned. This callback only copies
 * one authenticated, bounded message at the target-task boundary; it never
 * guesses an intent or executes a local capability. */
static bool espclaw_wechat_receive_message(void *context,
                                           const companion_s3_espclaw_wechat_message_t *message) {
    (void)context;
    return espclaw_provider_bridge_ready &&
           companion_s3_espclaw_provider_bridge_receive(&espclaw_provider_bridge, message);
}

static bool espclaw_provider_submit(void *context,
                                    const companion_s3_online_ai_runtime_request_t *request) {
    const espclaw_provider_bridge_context_t *bridge_context = context;
    return bridge_context != NULL && bridge_context->service != NULL &&
           companion_s3_online_ai_target_service_submit(bridge_context->service, request);
}

static bool espclaw_provider_take_reply(void *context, uint32_t session_id, uint32_t request_id,
                                        companion_s3_online_ai_runtime_reply_t *reply) {
    const espclaw_provider_bridge_context_t *bridge_context = context;
    return bridge_context != NULL && bridge_context->service != NULL &&
           companion_s3_online_ai_target_service_take_reply(bridge_context->service, session_id,
                                                            request_id, reply);
}

static bool espclaw_provider_send_text(void *context, const char *chat_id,
                                       const char *context_token, const char *text) {
    const espclaw_provider_bridge_context_t *bridge_context = context;
    return bridge_context != NULL && bridge_context->target != NULL &&
           companion_s3_espclaw_wechat_target_send_text(bridge_context->target, chat_id,
                                                        context_token, text);
}

static bool espclaw_wechat_qr_start(void *context, companion_s3_espclaw_wechat_qr_t *qr) {
    return companion_s3_espclaw_wechat_target_qr_start(
        (companion_s3_espclaw_wechat_target_t *)context, qr);
}

static bool espclaw_wechat_qr_status(void *context, companion_s3_espclaw_wechat_qr_t *qr) {
    return companion_s3_espclaw_wechat_target_qr_status(
        (companion_s3_espclaw_wechat_target_t *)context, qr);
}

static bool espclaw_wechat_poll(void *context) {
    return companion_s3_espclaw_wechat_target_poll((companion_s3_espclaw_wechat_target_t *)context);
}

static bool espclaw_wechat_authenticated(void *context) {
    const companion_s3_espclaw_wechat_target_t *target = context;
    return target != NULL && target->authenticated;
}

static bool espclaw_wechat_send_text(void *context, const char *chat_id, const char *context_token,
                                     const char *text) {
    return companion_s3_espclaw_wechat_target_send_text(
        (companion_s3_espclaw_wechat_target_t *)context, chat_id, context_token, text);
}

static void report_main_stack_high_water(uint32_t now_ms) {
    if (main_stack_last_report_ms != 0U &&
        (uint32_t)(now_ms - main_stack_last_report_ms) < 10000U) {
        return;
    }
    main_stack_last_report_ms = now_ms;
    ESP_LOGI(TAG, "main task stack high-water=%u bytes runtime_step=%u state=%u reason=%u",
             (unsigned)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t)),
             (unsigned)cota_runtime_step_observed, (unsigned)target_runtime.state,
             (unsigned)target_runtime.last_reason);
}

#if COMPANION_S3_HIL_CAMERA_ADMIT
static void companion_s3_hil_camera_probe(void) {
    uint8_t *camera_frame = heap_caps_malloc(COMPANION_S3_OV2640_JPEG_BUFFER_CAPACITY,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const companion_s3_privacy_context_t privacy = {
        .camera = COMPANION_S3_PRIVACY_ENABLED,
        .microphone = COMPANION_S3_PRIVACY_DISABLED,
        .camera_scope = true,
        .microphone_scope = false,
    };
    companion_s3_capture_session_result_t started;
    companion_s3_capture_session_result_t stopped;
    size_t frame_length = 0U;
    uint8_t digest[COMPANION_S3_STORAGE_SHA256_BYTES];
    char hex[COMPANION_S3_STORAGE_SHA256_BYTES * 2U + 1U];

    if (camera_frame == NULL) {
        ESP_LOGE(TAG, "HIL camera capture failed reason=psram-buffer-unavailable");
        return;
    }
    started = companion_s3_camera_perception_target_composition_start(&camera_perception_target,
                                                                      &scheduler, &privacy);
    if (!started.accepted ||
        !companion_s3_camera_perception_target_composition_capture(
            &camera_perception_target, camera_frame, COMPANION_S3_OV2640_JPEG_BUFFER_CAPACITY,
            &frame_length) ||
        frame_length == 0U || mbedtls_sha256(camera_frame, frame_length, digest, 0) != 0) {
        ESP_LOGE(TAG, "HIL camera capture failed reason=%u", (unsigned)started.reason);
        if (started.accepted) {
            (void)companion_s3_camera_perception_target_composition_stop(&camera_perception_target,
                                                                         &scheduler);
        }
        heap_caps_free(camera_frame);
        return;
    }
    stopped = companion_s3_camera_perception_target_composition_stop(&camera_perception_target,
                                                                     &scheduler);
    if (!stopped.accepted) {
        ESP_LOGE(TAG, "HIL camera stop failed reason=%u", (unsigned)stopped.reason);
        heap_caps_free(camera_frame);
        return;
    }
    for (size_t i = 0U; i < sizeof(digest); ++i) {
        (void)snprintf(&hex[i * 2U], 3, "%02x", digest[i]);
    }
    hex[sizeof(hex) - 1U] = '\0';
    ESP_LOGI(TAG, "HIL camera frame ok bytes=%u sha256=%s", (unsigned)frame_length, hex);
    heap_caps_free(camera_frame);
}
#endif

#if COMPANION_S3_HIL_AUDIO_ADMIT
static void companion_s3_hil_audio_probe(void) {
    int16_t pcm[160U];
    size_t samples = 0U;
    int32_t peak = 0;
    size_t nonzero = 0U;

    if (!companion_s3_i2s_audio_backend_read_pcm(&i2s_audio_backend, pcm,
                                                 sizeof(pcm) / sizeof(pcm[0]), &samples)) {
        ESP_LOGE(TAG, "HIL audio capture failed");
        return;
    }
    for (size_t i = 0U; i < samples; ++i) {
        int32_t value = pcm[i];
        if (value < 0) {
            value = -value;
        }
        if (value > peak) {
            peak = value;
        }
        if (pcm[i] != 0) {
            nonzero++;
        }
    }
    ESP_LOGI(TAG, "HIL audio capture ok samples=%u peak=%ld nonzero=%u", (unsigned)samples,
             (long)peak, (unsigned)nonzero);
}

#if COMPANION_S3_HIL_AUDIO_PLAYBACK_ADMIT
static void companion_s3_hil_audio_playback_probe(void) {
    int16_t playback_pcm[COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES];
    int16_t capture_pcm[COMPANION_S3_AUDIO_HIL_PLAYBACK_SAMPLES];
    companion_s3_audio_hil_pcm_summary_t capture_summary = {0};
    size_t playback_samples = 0U;
    const size_t slot_count = COMPANION_S3_HIL_AUDIO_STEREO_DIAGNOSTIC ? 2U : 1U;

    if (!companion_s3_audio_hil_playback_probe_fill(
            playback_pcm, sizeof(playback_pcm) / sizeof(playback_pcm[0]), &playback_samples)) {
        ESP_LOGE(TAG, "HIL audio playback failed samples=%u", (unsigned)playback_samples);
        return;
    }
    ESP_LOGI(TAG, "HIL audio playback begin waveform=1khz duration_ms=2000 blocks=%u",
             (unsigned)COMPANION_S3_AUDIO_HIL_PLAYBACK_REPETITIONS);
    for (size_t block = 0U; block < COMPANION_S3_AUDIO_HIL_PLAYBACK_REPETITIONS; ++block) {
        size_t capture_samples = 0U;

        if (!companion_s3_i2s_audio_backend_write_pcm(&i2s_audio_backend, playback_pcm,
                                                      playback_samples)) {
            ESP_LOGE(TAG, "HIL audio playback failed block=%u samples=%u", (unsigned)block,
                     (unsigned)playback_samples);
            return;
        }
        if (!companion_s3_i2s_audio_backend_read_pcm(&i2s_audio_backend, capture_pcm,
                                                     sizeof(capture_pcm) / sizeof(capture_pcm[0]),
                                                     &capture_samples) ||
            !companion_s3_audio_hil_pcm_summary_add(&capture_summary, capture_pcm,
                                                    capture_samples)) {
            ESP_LOGE(TAG, "HIL audio loopback capture failed block=%u samples=%u", (unsigned)block,
                     (unsigned)capture_samples);
            return;
        }
    }
    ESP_LOGI(
        TAG, "HIL audio playback complete samples=%u bytes=%u waveform=1khz slot_bits=32 slots=%u",
        (unsigned)COMPANION_S3_AUDIO_HIL_PLAYBACK_TOTAL_SAMPLES,
        (unsigned)(COMPANION_S3_AUDIO_HIL_PLAYBACK_TOTAL_SAMPLES * slot_count * sizeof(int32_t)),
        (unsigned)slot_count);
    ESP_LOGI(TAG, "HIL audio loopback capture samples=%u peak=%ld nonzero=%u",
             (unsigned)capture_summary.samples, (long)capture_summary.peak,
             (unsigned)capture_summary.nonzero);
}
#endif
#endif

/* The HTTP photo route already owns the authenticated runtime mutex. This
 * provider therefore reuses that runtime's privacy snapshot and scheduler,
 * and performs one bounded start/capture/stop transaction without retaining
 * the frame after the caller returns. */
static companion_s3_scheduler_state_t video_camera_scheduler;
static bool video_camera_active;

static bool begin_pwa_video(void *context, const companion_s3_privacy_context_t *privacy,
                            const companion_s3_video_options_t *options) {
    companion_s3_target_runtime_t *runtime = context;
    if (runtime == NULL || privacy == NULL || !companion_s3_video_options_valid(options) ||
        video_camera_active || !camera_perception_target_ready ||
        !companion_s3_scheduler_init(&video_camera_scheduler)) {
        return false;
    }
    ov2640_camera_adapter.config.frame_size =
        options->width == 640U ? COMPANION_S3_OV2640_FRAME_VGA : COMPANION_S3_OV2640_FRAME_QVGA;
    ov2640_camera_adapter.config.jpeg_quality = options->quality;
    video_camera_active = companion_s3_camera_perception_target_composition_start(
                              &camera_perception_target, &video_camera_scheduler, privacy)
                              .accepted;
    /* The driver copied its configuration at start; restore one-shot defaults. */
    ov2640_camera_adapter.config.frame_size = COMPANION_S3_OV2640_FRAME_QVGA;
    ov2640_camera_adapter.config.jpeg_quality = COMPANION_S3_OV2640_JPEG_QUALITY;
    return video_camera_active;
}

static bool capture_pwa_video(void *context, uint32_t session_id, uint32_t request_id,
                              uint8_t *output, size_t capacity, size_t *length) {
    (void)context;
    (void)session_id;
    (void)request_id;
    return video_camera_active && companion_s3_camera_perception_target_composition_capture(
                                      &camera_perception_target, output, capacity, length);
}

static bool end_pwa_video(void *context) {
    (void)context;
    if (!video_camera_active) {
        return true;
    }
    const bool stopped = companion_s3_camera_perception_target_composition_stop(
                             &camera_perception_target, &video_camera_scheduler)
                             .accepted;
    video_camera_active = false;
    return stopped;
}

static bool capture_photo_profile(void *context, uint32_t session_id, uint32_t request_id,
                                  uint8_t *output, size_t output_capacity, size_t *output_length,
                                  bool aligned, const char **reason) {
    companion_s3_target_runtime_t *runtime = context;
    companion_s3_scheduler_state_t capture_scheduler;
    companion_s3_capture_session_result_t session_result;
    bool captured;
    companion_face_capture_gate_t gate = {0};

    (void)session_id;
    (void)request_id;
    if (runtime == NULL || output == NULL || output_length == NULL ||
        !camera_perception_target_ready) {
        return false;
    }
    /* The HTTP route holds the LAN scheduler reservation while invoking the
     * provider. The composition still owns its own start/stop reservation;
     * use a short-lived local scheduler to avoid attempting to reserve the
     * already-held LAN slot a second time. The route mutex remains the global
     * serialization boundary for this transaction. */
    if (!companion_s3_scheduler_init(&capture_scheduler)) {
        return false;
    }
    /* Recognition benefits from more face pixels than the balanced preview
     * profile. Keep
     * this one-shot path at VGA/quality 10, while continuous
     * video retains its QVGA/quality
     * 12 default for frame rate and headroom. */
    ov2640_camera_adapter.config.frame_size = COMPANION_S3_OV2640_FRAME_VGA;
    ov2640_camera_adapter.config.jpeg_quality = 10U;
    session_result = companion_s3_camera_perception_target_composition_start(
        &camera_perception_target, &capture_scheduler, &runtime->lan.privacy);
    if (!session_result.accepted) {
        ov2640_camera_adapter.config.frame_size = COMPANION_S3_OV2640_FRAME_QVGA;
        ov2640_camera_adapter.config.jpeg_quality = COMPANION_S3_OV2640_JPEG_QUALITY;
        return false;
    }
    captured = false;
    const int64_t started_us = esp_timer_get_time();
    for (unsigned attempt = 0; attempt < (aligned ? 8U : 1U); ++attempt) {
        if (aligned && esp_timer_get_time() - started_us >= 12000000LL) {
            *reason = "ALIGNMENT_TIMEOUT";
            break;
        }
        // Discard the queued frame; the single-buffer driver then captures a new frame.
        if (aligned && !companion_s3_camera_perception_target_composition_capture(
                           &camera_perception_target, output, output_capacity, output_length)) {
            *reason = "CAPTURE_FAILED";
            break;
        }
        captured = companion_s3_camera_perception_target_composition_capture(
            &camera_perception_target, output, output_capacity, output_length);
        if (!captured || !aligned) {
            break;
        }
        companion_s3_face_result_t assessment = {0};
        if ((!face_recognition_target.initialized &&
             !companion_s3_face_recognition_target_init(&face_recognition_target,
                                                        "/sdcard/profiles/face.db")) ||
            !companion_s3_face_recognition_target_assess_jpeg(&face_recognition_target, output,
                                                              *output_length, &assessment)) {
            *reason = "MODEL_UNAVAILABLE";
            captured = false;
            break;
        }
        const companion_face_capture_reason_t readiness = companion_face_capture_step(
            &gate, &assessment.capture_sample, (uint32_t)(esp_timer_get_time() / 1000LL));
        *reason = companion_face_capture_reason_name(readiness);
        if (readiness == COMPANION_FACE_CAPTURE_READY &&
            esp_timer_get_time() - started_us < 12000000LL) {
            break;
        }
        if (esp_timer_get_time() - started_us >= 12000000LL) {
            *reason = "ALIGNMENT_TIMEOUT";
        }
        captured = false;
        *output_length = 0U;
        vTaskDelay(pdMS_TO_TICKS(150U));
    }
    if (!companion_s3_camera_perception_target_composition_stop(&camera_perception_target,
                                                                &capture_scheduler)
             .accepted) {
        captured = false;
        *output_length = 0U;
    }
    ov2640_camera_adapter.config.frame_size = COMPANION_S3_OV2640_FRAME_QVGA;
    ov2640_camera_adapter.config.jpeg_quality = COMPANION_S3_OV2640_JPEG_QUALITY;
    return captured;
}

static bool capture_pwa_photo(void *context, uint32_t session_id, uint32_t request_id,
                              uint8_t *output, size_t output_capacity, size_t *output_length) {
    return capture_photo_profile(context, session_id, request_id, output, output_capacity,
                                 output_length, false, NULL);
}

static bool capture_pwa_aligned_face(void *context, uint32_t session_id, uint32_t request_id,
                                     uint8_t *output, size_t output_capacity, size_t *output_length,
                                     const char **reason) {
    *reason = "CAPTURE_FAILED";
    const bool captured = capture_photo_profile(context, session_id, request_id, output,
                                                output_capacity, output_length, true, reason);
    if (!captured) {
        *output_length = 0U;
    }
    return captured;
}

/* The LAN server invokes this only after its authenticated photo provider has
 * completed. It
 * consumes the JPEG in place and returns no identity detail to
 * the caller; enrollment remains an
 * explicit later workflow. */
static bool assess_preview_face(void *context, const uint8_t *jpeg, size_t bytes,
                                companion_face_capture_sample_t *sample) {
    companion_s3_face_result_t result = {0};
    (void)context;
    if ((!face_recognition_target.initialized &&
         !companion_s3_face_recognition_target_init(&face_recognition_target,
                                                    "/sdcard/profiles/face.db")) ||
        !companion_s3_face_recognition_target_assess_jpeg(&face_recognition_target, jpeg, bytes,
                                                          &result)) {
        return false;
    }
    *sample = result.capture_sample;
    return true;
}

static const char *observe_photo_face(void *context, const uint8_t *jpeg, size_t jpeg_bytes) {
    companion_s3_face_result_t result = {0};

    (void)context;
    if (!face_recognition_target.initialized &&
        !companion_s3_face_recognition_target_init(&face_recognition_target,
                                                   "/sdcard/profiles/face.db")) {
        return "unavailable";
    }
    if (!companion_s3_face_recognition_target_recognize_jpeg(&face_recognition_target, jpeg,
                                                             jpeg_bytes, &result)) {
        return "unknown";
    }
    return result.kind == COMPANION_S3_FACE_RESULT_RECOGNIZED ? "recognized" : "unknown";
}

static bool process_face_operation(void *context, bool enroll_admin, const uint8_t *jpeg,
                                   size_t bytes, companion_s3_face_result_t *result) {
    (void)context;
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    jpeg_dec_handle_t decoder = NULL;
    jpeg_dec_io_t io = {.inbuf = (uint8_t *)jpeg, .inbuf_len = (int)bytes};
    jpeg_dec_header_info_t header = {0};
    if (jpeg_dec_open(&config, &decoder) != JPEG_ERR_OK) {
        return false;
    }
    const bool bounded = jpeg_dec_parse_header(decoder, &io, &header) == JPEG_ERR_OK &&
                         header.width > 0 && header.width <= 640 && header.height > 0 &&
                         header.height <= 480;
    jpeg_dec_close(decoder);
    if (!bounded) {
        result->kind = COMPANION_S3_FACE_RESULT_LOW_QUALITY;
        return true;
    }
    if (enroll_admin) {
        struct stat directory = {0};
        if ((mkdir("/sdcard/profiles", 0775) != 0 && errno != EEXIST) ||
            stat("/sdcard/profiles", &directory) != 0 || !S_ISDIR(directory.st_mode)) {
            result->kind = COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
            return false;
        }
    }
    if (!face_recognition_target.initialized &&
        !companion_s3_face_recognition_target_init(&face_recognition_target,
                                                   "/sdcard/profiles/face.db")) {
        return false;
    }
    return enroll_admin
               ? companion_s3_face_recognition_target_enroll_admin_jpeg(&face_recognition_target,
                                                                        jpeg, bytes, result)
               : companion_s3_face_recognition_target_recognize_jpeg(&face_recognition_target, jpeg,
                                                                     bytes, result);
}

static bool authorize_online_ai_provisioning(void *context,
                                             const companion_s3_session_grant_t *grant,
                                             bool require_administrator) {
    (void)context;
    return companion_s3_lan_http_server_authorize_session(grant, require_administrator);
}

static bool store_online_ai_provisioning(void *context,
                                         const companion_s3_online_ai_target_config_t *config) {
    (void)context;
    return companion_s3_online_ai_provisioning_store(&online_ai_backend, config);
}

static bool clear_online_ai_provisioning(void *context) {
    (void)context;
    return companion_s3_online_ai_provisioning_clear(&online_ai_backend);
}

static bool authorize_espclaw_provider_provisioning(void *context,
                                                    const companion_s3_session_grant_t *grant,
                                                    bool require_administrator) {
    (void)context;
    return companion_s3_lan_http_server_authorize_session(grant, require_administrator);
}

static bool authorize_wifi_provisioning(void *context, const companion_s3_session_grant_t *grant,
                                        uint32_t now_ms,
                                        companion_s3_provisioning_authorization_t *authorization) {
    companion_s3_provisioning_authorization_result_t result;

    (void)context;
    if (grant == NULL || authorization == NULL ||
        !companion_s3_lan_http_server_authorize_session(grant, true)) {
        return false;
    }
    result = companion_s3_provisioning_authorize(grant, grant->role, grant->session_id, now_ms);
    if (!result.authorized) {
        return false;
    }
    *authorization = result.authorization;
    return true;
}

static bool authorize_wifi_bootstrap(void *context, const char *passphrase,
                                     size_t passphrase_length, uint32_t now_ms,
                                     uint32_t *session_id) {
    return companion_s3_network_target_adapter_authorize_bootstrap(
        (companion_s3_network_target_adapter_t *)context, passphrase, passphrase_length, now_ms,
        session_id);
}

static bool
store_wifi_provisioning(void *context, const companion_s3_wifi_credentials_t *credentials,
                        const companion_s3_provisioning_authorization_t *authorization) {
    (void)context;
    if (!companion_s3_wifi_provisioning_store(credentials, authorization)) {
        return false;
    }
    return companion_s3_network_target_adapter_apply_credentials(&network_target_adapter,
                                                                 credentials);
}

static bool
clear_wifi_provisioning(void *context,
                        const companion_s3_provisioning_authorization_t *authorization) {
    (void)context;
    if (!companion_s3_wifi_provisioning_clear(authorization)) {
        return false;
    }
    return companion_s3_network_target_adapter_clear_credentials(&network_target_adapter);
}

static bool online_ai_backend_is_available(void *context) {
    return companion_s3_online_ai_target_backend_available(
        (const companion_s3_online_ai_target_backend_t *)context);
}

static void prepare_local_model_if_available(void) {
    companion_s3_storage_mount_facts_t mount_facts;
    companion_s3_local_model_target_backend_result_t backend_result;
    const companion_s3_model_budget_t budget = {
        .max_flash_bytes = COMPANION_S3_MODEL_DEFAULT_FLASH_BUDGET_BYTES,
        .max_psram_peak_bytes = COMPANION_S3_MODEL_DEFAULT_PSRAM_BUDGET_BYTES,
        .max_heap_peak_bytes = COMPANION_S3_MODEL_DEFAULT_HEAP_BUDGET_BYTES,
        .max_context = COMPANION_S3_MODEL_DEFAULT_CONTEXT_TOKENS,
        .max_output_tokens = COMPANION_S3_MODEL_DEFAULT_OUTPUT_TOKENS,
        .max_latency_ms = COMPANION_S3_MODEL_DEFAULT_LATENCY_MS,
    };

    /* No physical SD fact means no mount attempt. Once a board profile/HIL
     * task supplies verified facts, the same loop will perform one bounded
     * activation attempt and then keep the result stable for this boot. */
    if (local_model_prepare_attempted || local_model_inference_ready ||
        !sd_storage_backend.config.fat32_verified ||
        sd_storage_backend.config.measured_supply_mv < 3000U ||
        sd_storage_backend.config.measured_supply_mv > 3600U) {
        return;
    }
    if (!companion_s3_sd_storage_backend_read_mount_facts(&sd_storage_backend, &mount_facts)) {
        return;
    }
    local_model_prepare_attempted = true;
    backend_result = companion_s3_local_model_target_backend_prepare(
        &local_model_backend, &target_runtime.local_model, &budget);
    if (!backend_result.accepted) {
        ESP_LOGW(TAG, "local model remains unavailable reason=%u", (unsigned)backend_result.reason);
        return;
    }
    local_model_inference_target.config.assets_preverified = true;
    if (!companion_s3_local_model_inference_target_prepare(
            &local_model_inference_target, &local_model_inference, &target_runtime.local_model)) {
        companion_s3_local_model_provider_disable(&target_runtime.local_model);
        local_model_inference_target.config.assets_preverified = false;
        companion_s3_local_model_resident_assets_reset(&local_model_resident_assets);
        ESP_LOGW(TAG, "local model assets/runtime rejected; provider disabled");
        return;
    }
    local_model_inference_ready = true;
    ESP_LOGI(TAG, "verified resident local model prepared id=%s",
             target_runtime.local_model.manifest.model_id);
}

static uint32_t target_session_entropy(void *context) {
    (void)context;
    return esp_random();
}

static bool cota_session_entropy(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    if (bytes == NULL || length == 0U) {
        return false;
    }
    for (size_t offset = 0U; offset < length; offset += sizeof(uint32_t)) {
        const uint32_t value = esp_random();
        const size_t remaining = length - offset;
        const size_t copy_length = remaining < sizeof(value) ? remaining : sizeof(value);
        memcpy(bytes + offset, &value, copy_length);
    }
    return true;
}

static bool cota_session_clock(void *context, uint32_t *now_ms) {
    (void)context;
    if (now_ms == NULL) {
        return false;
    }
    *now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    return true;
}

static bool cota_session_derive(void *context, const uint8_t s3_nonce[16],
                                const uint8_t u5_nonce[16], uint8_t session[16]) {
    static const uint8_t domain[] = "COTA-LINK-V1\0";
    mbedtls_sha256_context sha;
    uint8_t digest[32];
    bool ok;

    (void)context;
    if (s3_nonce == NULL || u5_nonce == NULL || session == NULL) {
        return false;
    }
    mbedtls_sha256_init(&sha);
    ok = mbedtls_sha256_starts(&sha, 0) == 0 &&
         mbedtls_sha256_update(&sha, domain, sizeof(domain) - 1U) == 0 &&
         mbedtls_sha256_update(&sha, u5_nonce, 16U) == 0 &&
         mbedtls_sha256_update(&sha, s3_nonce, 16U) == 0 &&
         mbedtls_sha256_finish(&sha, digest) == 0;
    mbedtls_sha256_free(&sha);
    if (!ok) {
        memset(session, 0, 16U);
        return false;
    }
    memcpy(session, digest, 16U);
    memset(digest, 0, sizeof(digest));
    return true;
}

static bool cota_reconnect_boundary(void *context) {
    (void)context;
    if (s3_ota_backend_ready &&
        (companion_s3_ota_target_stage_in_progress(&s3_ota_backend) || s3_ota_backend.active) &&
        !companion_s3_ota_target_abort(&s3_ota_backend).accepted) {
        return false;
    }
    /* No live install owner is attached yet. Never clear trust/admission/NVS
     * state here.
     * Future durable owner must reconcile before returning true. */
    cota_first_selection_cancel("COTA session boundary");
    cota_revalidation_abort();
    companion_cota_read_service_reset(&cota_read_service);
    cota_local_snapshot_cached = false;
    cota_local_snapshot_valid = false;
    memset(cota_admission_binding, 0, sizeof(cota_admission_binding));
    if (cota_u5_snapshot_owner_ready) {
        companion_s3_cota_u5_snapshot_owner_invalidate(&cota_u5_snapshot_owner);
    }
    if (cota_u5_health_owner_ready) {
        companion_s3_cota_u5_health_owner_invalidate(&cota_u5_health_owner);
    }
    cota_admission_revalidated = false;
    cota_admit_selection_ready = false;
    if (cota_image_sender_ready) {
        companion_s3_cota_image_sender_invalidate(&cota_image_sender);
    }
    if (cota_u5_trial_owner_ready) {
        companion_s3_cota_u5_trial_owner_invalidate(&cota_u5_trial_owner);
    }
    if (cota_admit_owner_ready) {
        companion_s3_cota_admit_owner_invalidate(&cota_admit_owner);
    }
    return companion_s3_u5_uart_backend_cota_boundary(&u5_uart_backend);
}
static bool cota_session_send(void *context, const uint8_t *wire, size_t length) {
    (void)context;
    return companion_s3_u5_uart_backend_write(&u5_uart_backend, wire, length);
}

static bool cota_bytes_nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool cota_u5_snapshot_fresh(uint32_t now_ms, companion_s3_cota_snapshot_t *snapshot,
                                   uint32_t *received_at_ms);
static bool cota_u5_source_health_fresh(uint32_t now_ms, companion_s3_cota_u5_health_t *health);
static bool cota_u5_health_facts(uint32_t now_ms, bool *stable_power, bool *u5_safe,
                                 bool *u5_healthy);
static bool cota_snapshot_produce(void *context, companion_s3_cota_snapshot_t *snapshot);
static bool s3_ota_target_read_facts(void *context, companion_s3_ota_target_facts_t *facts);

static bool cota_local_image_matches(uint32_t now_ms, bool candidate) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_image_expected_t expected = {0};
    const companion_cota_image_t *image;
    const char *hardware_end;
    const char *version_end;
    const char *version;

    if (!joint_ota.initialized || !cota_admission_revalidated || !cota_admission_ready ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        admission.transaction_id != joint_ota.record.transaction_id ||
        memcmp(admission.manifest.manifest_sha256, joint_ota.record.manifest_sha256,
               sizeof(joint_ota.record.manifest_sha256)) != 0) {
        return false;
    }
    image = &admission.manifest.images[1];
    version = candidate ? image->to_version : image->from_version;
    hardware_end = memchr(image->hardware, '\0', sizeof(image->hardware));
    version_end = memchr(version, '\0', sizeof(image->to_version));
    if (hardware_end == NULL || hardware_end == image->hardware ||
        (size_t)(hardware_end - image->hardware) >= sizeof(expected.hardware) ||
        version_end == NULL || version_end == version ||
        (size_t)(version_end - version) >= sizeof(expected.version)) {
        return false;
    }
    expected.transaction = admission.transaction_id;
    expected.security_counter = candidate ? image->security_counter : admission.source_counter[1];
    expected.rollback_floor = admission.rollback_floor[1];
    expected.trust_epoch = admission.policy_epoch;
    memcpy(expected.image_sha256, candidate ? image->sha256 : admission.source_sha256[1],
           sizeof(expected.image_sha256));
    memcpy(expected.trust_sha256, admission.policy_sha256, sizeof(expected.trust_sha256));
    memcpy(expected.package_sha256, admission.package.sha256, sizeof(expected.package_sha256));
    memcpy(expected.hardware, image->hardware, (size_t)(hardware_end - image->hardware) + 1U);
    memcpy(expected.version, version, (size_t)(version_end - version) + 1U);

    if (!cota_local_snapshot_cached ||
        (uint32_t)(now_ms - cota_local_snapshot_checked_at_ms) >= 1000U) {
        cota_local_snapshot_checked_at_ms = now_ms;
        cota_local_snapshot_cached = true;
        cota_local_snapshot_valid = cota_snapshot_produce(NULL, &cota_local_snapshot);
    }
    if (!cota_local_snapshot_valid) {
        return false;
    }
    const uint64_t observed_now_ms = (uint64_t)esp_timer_get_time() / 1000ULL;
    return candidate ? companion_s3_cota_snapshot_matches_candidate(&cota_local_snapshot, &expected,
                                                                    observed_now_ms)
                     : companion_s3_cota_snapshot_matches_source(&cota_local_snapshot, &expected,
                                                                 observed_now_ms);
}

static bool cota_local_candidate_matches(uint32_t now_ms) {
    return cota_local_image_matches(now_ms, true);
}

static uint32_t cota_camera_health_time(void) { return (uint32_t)(esp_timer_get_time() / 1000LL); }

static bool cota_health_identity(companion_s3_cota_health_identity_t *identity) {
    companion_cota_admission_record_t admission;
    if (identity == NULL || !joint_ota.initialized || joint_ota.faulted ||
        !cota_admission_revalidated ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        admission.transaction_id != joint_ota.record.transaction_id ||
        memcmp(admission.manifest.manifest_sha256, joint_ota.record.manifest_sha256, 32U) != 0) {
        return false;
    }
    identity->transaction = admission.transaction_id;
    memcpy(identity->source_sha256, admission.source_sha256[1], 32U);
    memcpy(identity->package_sha256, admission.package.sha256, 32U);
    memcpy(identity->manifest_sha256, admission.manifest.manifest_sha256, 32U);
    return true;
}

static bool cota_health_event_fresh(uint32_t event, uint32_t now_ms) {
    return (event & 1U) != 0U &&
           (uint32_t)(now_ms - (event & ~(uint32_t)1U)) <= COMPANION_S3_COTA_LOCAL_HEALTH_FRESH_MS;
}

static void cota_local_health_try_poll(uint32_t now_ms) {
    if (!cota_health_nvs_ready) {
        cota_health_nvs_ready = companion_s3_cota_health_nvs_open(&cota_health_nvs);
    }
    if (!cota_health_nvs_ready || (cota_local_health_sampled &&
                                   (uint32_t)(now_ms - cota_local_health_last_sample_ms) < 1000U)) {
        return;
    }
    cota_local_health_last_sample_ms = now_ms;
    cota_local_health_sampled = true;
    uint32_t available = COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED;
    uint32_t healthy = 0U;
    companion_s3_ov2640_target_config_t camera_config;
    if (companion_s3_ov2640_target_config_get(&camera_config) &&
        camera_config.physical_binding_released) {
        available |= COMPANION_S3_COTA_LOCAL_HEALTH_CAMERA;
        if (camera_perception_target.initialized &&
            cota_health_event_fresh(
                atomic_load_explicit(&camera_perception_target.camera.capture_health_event,
                                     memory_order_acquire),
                now_ms)) {
            healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_CAMERA;
        }
    }
    if (companion_s3_i2s_audio_backend_physical_binding_released()) {
        available |=
            COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_RX | COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_TX;
        if (cota_health_event_fresh(
                atomic_load_explicit(&i2s_audio_backend.rx_health_event, memory_order_acquire),
                now_ms)) {
            healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_RX;
        }
        if (cota_health_event_fresh(
                atomic_load_explicit(&i2s_audio_backend.tx_health_event, memory_order_acquire),
                now_ms)) {
            healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_TX;
        }
    }
#if defined(CONFIG_BT_NIMBLE_ENABLED) && CONFIG_BT_NIMBLE_ENABLED
    if (ble_gatt_transport.started) {
        available |= COMPANION_S3_COTA_LOCAL_HEALTH_BLE;
        if (ble_hs_synced() && (ble_gap_adv_active() || ble_gap_conn_active())) {
            healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_BLE;
        }
    }
#endif
    bool stable_power = false, u5_safe = false, peer_healthy = false;
    if (cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &peer_healthy) && peer_healthy) {
        healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_LINK;
    }
    if (cota_runtime_step_observed && (uint32_t)(now_ms - cota_runtime_step_observed_ms) <=
                                          COMPANION_S3_COTA_LOCAL_HEALTH_FRESH_MS) {
        healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_RUNTIME;
    }
    uint8_t probe;
    if (sd_storage_backend.mounted && cota_read_service.state == COMPANION_COTA_READ_READY &&
        companion_cota_file_read(&cota_read_service.reader, 0U, &probe, sizeof(probe))) {
        healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_STORAGE;
    }
    wifi_mode_t mode;
    if (esp_wifi_get_mode(&mode) == ESP_OK) {
        wifi_ap_record_t station;
        wifi_sta_list_t clients;
        const bool station_ok = (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) &&
                                esp_wifi_sta_get_ap_info(&station) == ESP_OK;
        const bool ap_ok = (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) &&
                           esp_wifi_ap_get_sta_list(&clients) == ESP_OK;
        if (station_ok || ap_ok) {
            healthy |= COMPANION_S3_COTA_LOCAL_HEALTH_WIFI;
        }
    }
    /* Synchronous probes start at now_ms. Consumers independently recheck the
     * original async event/peer timestamps; polling never renews their TTL. */
    (void)companion_s3_cota_runtime_health_observe(&cota_health_nvs.owner, available, healthy,
                                                   now_ms);
}

static bool cota_local_health_events_fresh(uint32_t now_ms, uint32_t required) {
    if ((required & COMPANION_S3_COTA_LOCAL_HEALTH_RUNTIME) != 0U &&
        (!cota_runtime_step_observed || (uint32_t)(now_ms - cota_runtime_step_observed_ms) >
                                            COMPANION_S3_COTA_LOCAL_HEALTH_FRESH_MS)) {
        return false;
    }
    if ((required & COMPANION_S3_COTA_LOCAL_HEALTH_LINK) != 0U) {
        bool stable_power = false, u5_safe = false, peer_healthy = false;
        if (!cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &peer_healthy) ||
            !peer_healthy) {
            return false;
        }
    }
    return true;
}

static bool cota_local_healthy(uint32_t now_ms) {
    companion_s3_cota_health_identity_t identity;
    return cota_health_nvs_ready && cota_health_identity(&identity) &&
           companion_s3_cota_runtime_health_healthy(&cota_health_nvs.owner, &identity, now_ms) &&
           cota_local_health_events_fresh(now_ms, cota_health_nvs.owner.baseline.required_mask);
}

static bool cota_runtime_pair_verified(uint32_t now_ms, bool transitional) {
    companion_s3_cota_snapshot_t peer;
    if (!cota_local_candidate_matches(now_ms)) {
        return false;
    }
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    /* The revalidated signed manifest certifies the exact transitional and
     * target pairs. Owner snapshots prove both live identities separately;
     * signing still requires the real compatibility matrix before release. */
    return cota_u5_snapshot_fresh(now_ms, &peer, NULL) &&
           (transitional ? !peer.candidate_running &&
                               (peer.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U
                         : peer.candidate_running) &&
           cota_local_healthy(now_ms);
}

static bool cota_old_pair_verified(uint32_t now_ms) {
    companion_s3_ota_target_facts_t deployment = {0};
    companion_s3_cota_health_identity_t identity;
    bool source_verified =
        joint_ota.initialized &&
        (joint_ota.record.stage == COMPANION_JOINT_OTA_VERIFIED ||
         joint_ota.record.stage == COMPANION_JOINT_OTA_WAIT_POWER) &&
        cota_local_image_matches(now_ms, false) && cota_u5_snapshot_fresh(now_ms, NULL, NULL) &&
        s3_ota_target_read_facts(NULL, &deployment) && deployment.physical_binding_released;
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    return source_verified && cota_health_nvs_ready && cota_health_identity(&identity) &&
           companion_s3_cota_runtime_health_bind_source(&cota_health_nvs.owner, &identity, true,
                                                        now_ms) &&
           cota_local_healthy(now_ms);
}

static bool cota_s3_candidate_staged(void) {
    companion_cota_admission_record_t admission;
    const companion_cota_image_t *image;
    if (!s3_ota_backend_ready || !joint_ota.initialized || !cota_admission_revalidated ||
        s3_ota_backend.state != COMPANION_S3_OTA_TARGET_READY || s3_ota_backend.active ||
        s3_ota_backend.partition == NULL ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        admission.transaction_id != joint_ota.record.transaction_id ||
        s3_ota_backend.transaction_id != admission.transaction_id ||
        memcmp(admission.manifest.manifest_sha256, joint_ota.record.manifest_sha256,
               sizeof(joint_ota.record.manifest_sha256)) != 0 ||
        memcmp(s3_ota_backend.manifest_sha256, admission.manifest.manifest_sha256,
               sizeof(s3_ota_backend.manifest_sha256)) != 0) {
        return false;
    }
    image = &admission.manifest.images[1];
    return s3_ota_backend.image.bytes == image->bytes &&
           s3_ota_backend.image.security_counter == image->security_counter &&
           memcmp(s3_ota_backend.image.sha256, image->sha256, sizeof(image->sha256)) == 0 &&
           strcmp(s3_ota_backend.image.hardware, image->hardware) == 0 &&
           strcmp(s3_ota_backend.image.to_version, image->to_version) == 0;
}

static bool cota_image_sender_read(void *context, uint32_t offset, uint8_t *bytes, size_t length) {
    companion_cota_read_service_t *service = context;
    if (service == NULL || service->state != COMPANION_COTA_READ_READY ||
        service->reader.file == NULL || offset > service->package.bytes ||
        length > service->package.bytes - offset) {
        return false;
    }
    return companion_cota_file_read(&service->reader, offset, bytes, length);
}

/* Bind a future U5_TRANSFER coordinator phase to the exact U5 image entry.
 * The S3 trial/staging owner is a separate phase; this sender intentionally
 * remains dormant while the coordinator is still VERIFIED/WAIT_POWER. */
static void cota_image_sender_try_start(void) {
    companion_cota_admission_record_t record;
    companion_s3_cota_image_identity_t identity;
    const companion_s3_cota_image_sender_state_t state =
        companion_s3_cota_image_sender_state(&cota_image_sender);

    if (!cota_image_sender_ready || !cota_durable_admission_current() ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_U5_TRANSFER ||
        (state != COMPANION_S3_COTA_IMAGE_SENDER_IDLE &&
         state != COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY) ||
        !companion_cota_admission_status(&cota_admission, &record) ||
        record.phase != COMPANION_COTA_ADMISSION_BOUND ||
        record.transaction_id != joint_ota.record.transaction_id ||
        memcmp(record.manifest.manifest_sha256, joint_ota.record.manifest_sha256,
               sizeof(joint_ota.record.manifest_sha256)) != 0 ||
        record.manifest.images[0].offset > record.package.bytes ||
        record.manifest.images[0].bytes > record.package.bytes - record.manifest.images[0].offset ||
        !cota_bytes_nonzero(record.manifest.images[0].sha256,
                            sizeof(record.manifest.images[0].sha256)) ||
        !cota_bytes_nonzero(cota_admission_binding, sizeof(cota_admission_binding))) {
        return;
    }
    memset(&identity, 0, sizeof(identity));
    identity.image_bytes = record.manifest.images[0].bytes;
    identity.security_counter = record.manifest.images[0].security_counter;
    memcpy(identity.manifest_sha256, record.manifest.manifest_sha256,
           sizeof(identity.manifest_sha256));
    memcpy(identity.admission_sha256, cota_admission_binding, sizeof(identity.admission_sha256));
    memcpy(identity.image_sha256, record.manifest.images[0].sha256, sizeof(identity.image_sha256));
    if (!companion_s3_cota_image_sender_bind(&cota_image_sender, record.transaction_id,
                                             record.manifest.images[0].offset, &identity) ||
        !companion_s3_cota_image_sender_start(&cota_image_sender)) {
        ESP_LOGW(TAG, "S3 COTA U5 image sender could not start; recovery required");
    } else {
        ESP_LOGI(TAG, "S3 COTA U5 image sender started transaction=%lu bytes=%lu",
                 (unsigned long)record.transaction_id, (unsigned long)identity.image_bytes);
    }
}

static void cota_u5_staged_try_commit(uint32_t now_ms) {
    companion_s3_cota_u5_staged_facts_t facts;
    companion_joint_ota_event_t event;
    bool s3_candidate_verified;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;

    if (!cota_image_sender_ready || !joint_ota.initialized ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_U5_TRANSFER ||
        companion_s3_cota_image_sender_state(&cota_image_sender) !=
            COMPANION_S3_COTA_IMAGE_SENDER_READY ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return;
    }
    s3_candidate_verified = cota_local_candidate_matches(now_ms);
    (void)cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy);
    /* IMAGE_FINISH READY verifies the staged image; independent physical
     * binding and release predicates remain separate admission gates. */
    facts = (companion_s3_cota_u5_staged_facts_t){
        .transaction_id = joint_ota.record.transaction_id,
        .now_ms = now_ms,
        .session_established = true,
        .manifest_matches =
            memcmp(cota_image_sender.identity.manifest_sha256, joint_ota.record.manifest_sha256,
                   sizeof(joint_ota.record.manifest_sha256)) == 0,
        .s3_candidate_verified = s3_candidate_verified,
        .u5_candidate_verified = true,
        .transitional_pair_verified = cota_runtime_pair_verified(now_ms, true),
        .link_healthy = u5_healthy,
        .stable_power = stable_power,
        .u5_safe = u5_safe,
    };
    facts.now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    (void)cota_u5_health_facts(facts.now_ms, &facts.stable_power, &facts.u5_safe, &u5_healthy);
    facts.link_healthy = facts.link_healthy && u5_healthy;
    if (!companion_s3_cota_u5_staged_event(&joint_ota, &cota_image_sender, &facts, &event)) {
        return;
    }
    joint_ota_write_window = true;
    if (!companion_joint_ota_step(&joint_ota, &event)) {
        ESP_LOGW(TAG, "COTA U5_STAGED coordinator commit failed; maintenance required");
    } else if (cota_u5_trial_owner_ready &&
               joint_ota.record.stage == COMPANION_JOINT_OTA_U5_TRIAL &&
               companion_s3_cota_u5_trial_owner_state(&cota_u5_trial_owner) ==
                   COMPANION_S3_COTA_U5_TRIAL_IDLE) {
        companion_s3_cota_u5_trial_identity_t identity = {
            .image_bytes = cota_image_sender.identity.image_bytes,
            .security_counter = cota_image_sender.identity.security_counter,
        };
        memcpy(identity.manifest_sha256, cota_image_sender.identity.manifest_sha256,
               sizeof(identity.manifest_sha256));
        memcpy(identity.admission_sha256, cota_image_sender.identity.admission_sha256,
               sizeof(identity.admission_sha256));
        memcpy(identity.image_sha256, cota_image_sender.identity.image_sha256,
               sizeof(identity.image_sha256));
        if (!companion_s3_cota_u5_trial_owner_bind(&cota_u5_trial_owner,
                                                   joint_ota.record.transaction_id, &identity) ||
            !companion_s3_cota_u5_trial_owner_start(&cota_u5_trial_owner)) {
            ESP_LOGW(TAG, "S3 COTA U5 TRIAL owner could not start; recovery required");
        } else {
            ESP_LOGI(TAG, "S3 COTA U5 TRIAL owner started transaction=%lu",
                     (unsigned long)joint_ota.record.transaction_id);
        }
    }
    joint_ota_write_window = false;
}

static void cota_u5_trial_try_requery(void) {
    companion_cota_admission_record_t record;
    companion_s3_cota_u5_trial_identity_t identity;
    companion_s3_cota_u5_trial_state_t state;

    if (!cota_u5_trial_owner_ready || !cota_durable_admission_current() ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_U5_TRIAL ||
        !companion_cota_admission_status(&cota_admission, &record) ||
        record.phase != COMPANION_COTA_ADMISSION_BOUND ||
        record.transaction_id != joint_ota.record.transaction_id ||
        memcmp(record.manifest.manifest_sha256, joint_ota.record.manifest_sha256,
               sizeof(joint_ota.record.manifest_sha256)) != 0 ||
        !cota_bytes_nonzero(cota_admission_binding, sizeof(cota_admission_binding))) {
        return;
    }
    state = companion_s3_cota_u5_trial_owner_state(&cota_u5_trial_owner);
    if (state != COMPANION_S3_COTA_U5_TRIAL_IDLE && state != COMPANION_S3_COTA_U5_TRIAL_RECOVERY) {
        return;
    }
    identity = (companion_s3_cota_u5_trial_identity_t){
        .image_bytes = record.manifest.images[0].bytes,
        .security_counter = record.manifest.images[0].security_counter,
    };
    memcpy(identity.manifest_sha256, record.manifest.manifest_sha256,
           sizeof(identity.manifest_sha256));
    memcpy(identity.admission_sha256, cota_admission_binding, sizeof(identity.admission_sha256));
    memcpy(identity.image_sha256, record.manifest.images[0].sha256, sizeof(identity.image_sha256));
    if (state == COMPANION_S3_COTA_U5_TRIAL_IDLE) {
        if (!companion_s3_cota_u5_trial_owner_bind_recovery(&cota_u5_trial_owner,
                                                            record.transaction_id, &identity)) {
            ESP_LOGW(TAG, "S3 COTA U5 TRIAL recovery binding rejected");
            return;
        }
    } else if (!cota_u5_trial_owner.bound ||
               cota_u5_trial_owner.transaction != record.transaction_id ||
               cota_u5_trial_owner.identity.image_bytes != identity.image_bytes ||
               cota_u5_trial_owner.identity.security_counter != identity.security_counter ||
               memcmp(cota_u5_trial_owner.identity.manifest_sha256, identity.manifest_sha256,
                      sizeof(identity.manifest_sha256)) != 0 ||
               memcmp(cota_u5_trial_owner.identity.admission_sha256, identity.admission_sha256,
                      sizeof(identity.admission_sha256)) != 0 ||
               memcmp(cota_u5_trial_owner.identity.image_sha256, identity.image_sha256,
                      sizeof(identity.image_sha256)) != 0) {
        ESP_LOGW(TAG, "S3 COTA U5 TRIAL recovery identity mismatch");
        return;
    }
    if (!companion_s3_cota_u5_trial_owner_requery(&cota_u5_trial_owner)) {
        ESP_LOGW(TAG, "S3 COTA U5 TRIAL requery deferred or rejected");
    }
}

static void cota_u5_trial_try_commit(uint32_t now_ms) {
    companion_s3_cota_u5_trial_ready_facts_t facts;
    companion_joint_ota_event_t event;
    if (!joint_ota.initialized || joint_ota.record.stage != COMPANION_JOINT_OTA_U5_TRIAL) {
        return;
    }
    const companion_s3_cota_u5_trial_state_t trial_state =
        companion_s3_cota_u5_trial_owner_state(&cota_u5_trial_owner);
    const bool trial_acknowledged =
        cota_u5_trial_owner_ready && (trial_state == COMPANION_S3_COTA_U5_TRIAL_ARMED ||
                                      trial_state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_ACKED);
    const bool candidate_observed = cota_u5_snapshot_fresh(now_ms, NULL, NULL);
    const bool s3_candidate_verified = cota_local_candidate_matches(now_ms);
    const bool preboot = joint_ota.record.u5_boots == 0U;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    (void)cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy);
    facts = (companion_s3_cota_u5_trial_ready_facts_t){
        .transaction_id = joint_ota.record.transaction_id,
        .now_ms = now_ms,
        /* TRIAL owner ARMED means U5 accepted the exact admitted image bytes,
         * security counter and hashes. Physical power/safety and post-reset
         * health remain independent fail-closed facts. */
        .authorized =
            trial_acknowledged && cota_admission_revalidated && cota_admit_selection_ready,
        .session_established = cota_session_owner_ready &&
                               companion_s3_cota_session_owner_state(&cota_session_owner) ==
                                   COMPANION_S3_COTA_SESSION_ESTABLISHED,
        .response_received = preboot ? trial_acknowledged : candidate_observed,
        .response_identity_matches = preboot ? trial_acknowledged : candidate_observed,
        .u5_candidate_running = candidate_observed,
        .s3_candidate_verified = s3_candidate_verified,
        .u5_candidate_verified = preboot ? trial_acknowledged : candidate_observed,
        .new_pair_verified = !preboot && cota_runtime_pair_verified(now_ms, false),
        .s3_healthy = cota_local_healthy((uint32_t)(esp_timer_get_time() / 1000LL)),
        .u5_healthy = u5_healthy,
        .link_healthy = trial_acknowledged && cota_session_owner_ready && u5_healthy,
        .stable_power = stable_power,
        .u5_safe = u5_safe,
    };
    facts.now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    (void)cota_u5_health_facts(facts.now_ms, &facts.stable_power, &facts.u5_safe,
                               &facts.u5_healthy);
    facts.s3_healthy = cota_local_healthy(facts.now_ms);
    facts.link_healthy = facts.link_healthy && facts.u5_healthy;
    if (joint_ota.record.u5_boots != 0U
            ? !companion_s3_cota_u5_ready_event(&joint_ota, &facts, &event)
            : !companion_s3_cota_u5_boot_event(&joint_ota, &facts, &event)) {
        return;
    }
    joint_ota_write_window = true;
    if (!companion_joint_ota_step(&joint_ota, &event)) {
        ESP_LOGW(TAG, "COTA U5 trial coordinator commit failed; maintenance required");
    }
    joint_ota_write_window = false;
}

static void cota_s3_activation_try_commit(uint32_t now_ms) {
    companion_s3_cota_s3_activation_facts_t facts;
    companion_s3_ota_target_facts_t deployment = {0};
    companion_joint_ota_event_t event;
    companion_s3_ota_target_result_t result;
    bool candidate_staged;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;

    if (!s3_ota_backend_ready || !joint_ota.initialized ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_S3_TRIAL ||
        s3_ota_backend.state != COMPANION_S3_OTA_TARGET_READY) {
        return;
    }
    candidate_staged = cota_s3_candidate_staged();
    (void)s3_ota_target_read_facts(NULL, &deployment);
    (void)cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy);
    /* Physical binding, release security and S3 compatibility remain separate. */
    facts = (companion_s3_cota_s3_activation_facts_t){
        .transaction_id = joint_ota.record.transaction_id,
        .now_ms = now_ms,
        .candidate_staged = candidate_staged,
        .physical_binding_verified = deployment.physical_binding_released &&
                                     deployment.secure_boot_facts_verified &&
                                     deployment.flash_encryption_facts_verified,
        .stable_power = stable_power,
        .u5_safe = u5_safe,
        .s3_candidate_verified = candidate_staged,
        /* Before activation, exact source snapshots plus the revalidated
         * signed two-image admission bind the certified transitional pair.
         * Postboot READY independently requires live candidate/peer health. */
        .transitional_pair_verified =
            cota_local_image_matches(now_ms, false) &&
            cota_u5_snapshot_fresh((uint32_t)(esp_timer_get_time() / 1000LL), NULL, NULL) &&
            cota_local_healthy((uint32_t)(esp_timer_get_time() / 1000LL)),
        .link_healthy = u5_healthy,
    };
    if (!companion_s3_cota_s3_boot_event(&joint_ota, &facts, &event)) {
        return;
    }
    result = companion_s3_ota_target_activate(&s3_ota_backend, &joint_ota);
    if (!result.accepted) {
        ESP_LOGW(TAG, "S3 OTA activation remained closed reason=%u gate=%u",
                 (unsigned)result.reason, (unsigned)result.gate_reason);
        return;
    }
    /* Selection is not a measured boot. The trial runtime verifies selected
     * partition metadata and fresh safety, restarts once, and records S3_BOOT
     * only from the candidate's target-owned durable measured-boot journal. */
    cota_local_snapshot_cached = false;
}

static void cota_s3_stage_try_start(void) {
    static uint32_t waiting_transaction = 0U;
    static companion_s3_ota_target_gate_t waiting_gate = COMPANION_S3_OTA_GATE_ALLOWED;
    companion_cota_admission_record_t record;
    companion_s3_cota_s3_staging_facts_t facts;
    companion_s3_ota_target_facts_t deployment = {0};
    companion_s3_ota_target_result_t result;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;

    if (!s3_ota_backend_ready || !joint_ota.initialized || !cota_admission_revalidated ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !cota_admit_selection_ready || cota_read_service.state != COMPANION_COTA_READ_READY ||
        s3_ota_backend.state != COMPANION_S3_OTA_TARGET_IDLE ||
        !companion_cota_admission_status(&cota_admission, &record) ||
        record.phase != COMPANION_COTA_ADMISSION_BOUND) {
        return;
    }
    (void)s3_ota_target_read_facts(NULL, &deployment);
    (void)cota_u5_health_facts((uint32_t)(esp_timer_get_time() / 1000LL), &stable_power, &u5_safe,
                               &u5_healthy);
    facts = (companion_s3_cota_s3_staging_facts_t){
        .transaction_id = record.transaction_id,
        .package_bytes = record.package.bytes,
        .admission_bound = true,
        .admission_revalidated = cota_admission_revalidated,
        .package_reader_ready = cota_read_service.state == COMPANION_COTA_READ_READY,
        .backend_idle = s3_ota_backend.state == COMPANION_S3_OTA_TARGET_IDLE,
        .physical_binding_verified = deployment.physical_binding_released &&
                                     deployment.secure_boot_facts_verified &&
                                     deployment.flash_encryption_facts_verified,
        .stable_power = stable_power,
        .u5_safe = u5_safe,
    };
    memcpy(facts.package_sha256, record.package.sha256, sizeof(facts.package_sha256));
    memcpy(facts.manifest_sha256, record.manifest.manifest_sha256, sizeof(facts.manifest_sha256));
    memcpy(facts.policy_sha256, record.policy_sha256, sizeof(facts.policy_sha256));
    if (!companion_s3_cota_s3_stage_allowed(&joint_ota, &facts)) {
        return;
    }
    result = companion_s3_ota_target_stage_begin(
        &s3_ota_backend, &joint_ota, cota_image_sender_read, &cota_read_service,
        record.package.bytes, &cota_admission.policy, &cota_admission_workspace);
    if (!result.accepted) {
        if (result.reason == COMPANION_S3_OTA_TARGET_WAIT_GATE) {
            if (waiting_transaction != record.transaction_id ||
                waiting_gate != result.gate_reason) {
                ESP_LOGI(TAG, "S3 OTA staging start waiting gate=%u transaction=%lu",
                         (unsigned)result.gate_reason, (unsigned long)record.transaction_id);
            }
            waiting_transaction = record.transaction_id;
            waiting_gate = result.gate_reason;
        } else {
            waiting_transaction = 0U;
            waiting_gate = COMPANION_S3_OTA_GATE_ALLOWED;
            ESP_LOGW(TAG, "S3 OTA staging remained closed reason=%u package=%u gate=%u",
                     (unsigned)result.reason, (unsigned)result.package_reason,
                     (unsigned)result.gate_reason);
        }
    } else {
        waiting_transaction = 0U;
        waiting_gate = COMPANION_S3_OTA_GATE_ALLOWED;
        ESP_LOGI(TAG, "S3 OTA bounded staging started transaction=%lu",
                 (unsigned long)record.transaction_id);
    }
}

static void cota_s3_stage_try_poll(void) {
    static companion_s3_ota_target_gate_t pending_gate = COMPANION_S3_OTA_GATE_ALLOWED;
    if (!s3_ota_backend_ready || !companion_s3_ota_target_stage_in_progress(&s3_ota_backend)) {
        pending_gate = COMPANION_S3_OTA_GATE_ALLOWED;
        return;
    }
    const companion_s3_cota_session_state_t session_state =
        companion_s3_cota_session_owner_state(&cota_session_owner);
    if (session_state == COMPANION_S3_COTA_SESSION_WAIT_OPERATION ||
        session_state == COMPANION_S3_COTA_SESSION_RESPONSE_READY) {
        /* Let the UART owner finish its request before entering the SDK gate. */
        return;
    }
    const companion_s3_ota_target_state_t state = s3_ota_backend.state;
    const uint32_t offset = s3_ota_backend.offset;
    const companion_s3_ota_target_result_t result =
        companion_s3_ota_target_stage_step(&s3_ota_backend, &joint_ota);
    if (result.reason == COMPANION_S3_OTA_TARGET_WAIT_GATE) {
        if (pending_gate != result.gate_reason) {
            ESP_LOGI(TAG, "S3 OTA staging waiting gate=%u transaction=%lu state=%u offset=%lu",
                     (unsigned)result.gate_reason, (unsigned long)s3_ota_backend.transaction_id,
                     (unsigned)state, (unsigned long)offset);
        }
        pending_gate = result.gate_reason;
        return;
    }
    pending_gate = COMPANION_S3_OTA_GATE_ALLOWED;
    if (!result.accepted) {
        ESP_LOGW(TAG,
                 "S3 OTA staging stopped reason=%u package=%u gate=%u transaction=%lu "
                 "state=%u offset=%lu",
                 (unsigned)result.reason, (unsigned)result.package_reason,
                 (unsigned)result.gate_reason, (unsigned long)s3_ota_backend.transaction_id,
                 (unsigned)state, (unsigned long)offset);
    } else if (s3_ota_backend.state == COMPANION_S3_OTA_TARGET_READY) {
        ESP_LOGI(TAG, "S3 OTA candidate staged transaction=%lu",
                 (unsigned long)s3_ota_backend.transaction_id);
    }
}

static void cota_install_try_commit(uint32_t now_ms) {
    /* Collect install evidence only when an explicit request can advance this phase. */
    if (!joint_ota.initialized || joint_ota.faulted ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_VERIFIED || !cota_install_owner.active) {
        return;
    }

    bool s3_candidate_verified = false;
    bool u5_candidate_verified = false;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    (void)cota_install_candidate_verification_facts(&s3_candidate_verified, &u5_candidate_verified);
    (void)cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy);
    companion_s3_cota_coordinator_facts_t facts = {
        .transaction_id = joint_ota.record.transaction_id,
        .now_ms = now_ms,
        /* Only a distinct current install request grants user intent. Image,
         * safety, power and physical binding remain independent. */
        .authorized = cota_install_authorized(now_ms),
        .u5_safe = u5_safe,
        .stable_power = stable_power,
        .old_pair_verified = cota_old_pair_verified(now_ms),
        .s3_candidate_verified = s3_candidate_verified,
        .u5_candidate_verified = u5_candidate_verified,
    };
    companion_joint_ota_event_t event;

    facts.now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    facts.authorized = cota_install_authorized(facts.now_ms);
    (void)cota_u5_health_facts(facts.now_ms, &facts.stable_power, &facts.u5_safe, &u5_healthy);
    facts.old_pair_verified = facts.old_pair_verified && cota_local_healthy(facts.now_ms);
    if (!joint_ota.initialized || !companion_s3_cota_install_event(&joint_ota, &facts, &event)) {
        if (!cota_install_block_reported) {
            companion_s3_cota_u5_health_t peer = {0};
            const bool peer_fresh = cota_u5_source_health_fresh(facts.now_ms, &peer);
            const companion_s3_cota_runtime_health_t *local = &cota_health_nvs.owner;
            ESP_LOGW(TAG,
                     "COTA INSTALL waiting tx=%lu authorized=%u pair=%u candidates=%u/%u "
                     "power=%u safe=%u s3_observed=%u s3_available=%02lx s3_healthy=%02lx "
                     "s3_required=%02lx u5_fresh=%u u5_valid=%02lx u5_healthy=%02lx",
                     (unsigned long)facts.transaction_id, (unsigned)facts.authorized,
                     (unsigned)facts.old_pair_verified, (unsigned)facts.s3_candidate_verified,
                     (unsigned)facts.u5_candidate_verified, (unsigned)facts.stable_power,
                     (unsigned)facts.u5_safe, (unsigned)local->observed,
                     (unsigned long)local->available_mask, (unsigned long)local->healthy_mask,
                     (unsigned long)companion_s3_cota_ota_required_mask(local->available_mask),
                     (unsigned)peer_fresh, (unsigned long)peer.valid_mask,
                     (unsigned long)peer.healthy_mask);
            cota_install_block_reported = true;
        }
        return;
    }
    joint_ota_write_window = true;
    if (!companion_joint_ota_step(&joint_ota, &event)) {
        ESP_LOGW(TAG, "COTA INSTALL coordinator commit failed; maintenance required");
    }
    joint_ota_write_window = false;
}

static void cota_power_ready_try_commit(uint32_t now_ms) {
    bool s3_candidate_verified = false;
    bool u5_candidate_verified = false;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    if (!joint_ota.initialized || joint_ota.record.stage != COMPANION_JOINT_OTA_WAIT_POWER ||
        !cota_s3_candidate_staged()) {
        return;
    }
    (void)cota_install_candidate_verification_facts(&s3_candidate_verified, &u5_candidate_verified);
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    (void)cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy);
    companion_s3_cota_coordinator_facts_t facts = {
        .transaction_id = joint_ota.record.transaction_id,
        .now_ms = now_ms,
        .authorized = cota_install_authorized(now_ms),
        .u5_safe = u5_safe,
        .stable_power = stable_power,
        .old_pair_verified = cota_old_pair_verified(now_ms),
        .s3_candidate_verified = s3_candidate_verified,
        .u5_candidate_verified = u5_candidate_verified,
    };
    companion_joint_ota_event_t event;

    facts.now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    facts.authorized = cota_install_authorized(facts.now_ms);
    facts.now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    (void)cota_u5_health_facts(facts.now_ms, &facts.stable_power, &facts.u5_safe, &u5_healthy);
    if (!joint_ota.initialized ||
        !companion_s3_cota_power_ready_event(&joint_ota, &facts, &event)) {
        return;
    }
    joint_ota_write_window = true;
    if (!companion_joint_ota_step(&joint_ota, &event)) {
        ESP_LOGW(TAG, "COTA POWER_READY coordinator commit failed; maintenance required");
    }
    joint_ota_write_window = false;
}

static void cota_s3_ready_try_commit(uint32_t now_ms) {
    companion_joint_ota_event_t event;
    companion_s3_cota_u5_health_t source_health;
    bool s3_candidate_verified;
    bool source_health_available;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    if (!joint_ota.initialized || joint_ota.record.stage != COMPANION_JOINT_OTA_S3_TRIAL ||
        joint_ota.record.s3_boots == 0U) {
        return;
    }
    const bool admission_current = cota_trial_admission_current();
    if (!admission_current) {
        return;
    }
    s3_candidate_verified = cota_local_candidate_matches(now_ms);
    source_health_available = cota_u5_source_health_fresh(now_ms, &source_health);
    const bool health_facts_available =
        cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy);
    companion_s3_cota_coordinator_facts_t facts = {
        .transaction_id = joint_ota.record.transaction_id,
        .now_ms = now_ms,
        .authorized = admission_current,
        .u5_safe = health_facts_available && u5_safe,
        .stable_power = health_facts_available && stable_power,
        .s3_candidate_verified = s3_candidate_verified,
        /* U5 admitted these signed bytes before INSTALL. It still runs its source here. */
        .u5_candidate_verified = admission_current,
        .transitional_pair_verified = cota_runtime_pair_verified(now_ms, true),
        .s3_healthy = cota_local_healthy((uint32_t)(esp_timer_get_time() / 1000LL)),
        .u5_healthy = source_health_available && u5_healthy &&
                      source_health.healthy_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK,
        .link_healthy = source_health_available &&
                        (source_health.healthy_mask & COMPANION_S3_COTA_U5_HEALTH_LINK_MASK) != 0U,
    };
    facts.now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    (void)cota_u5_health_facts(facts.now_ms, &facts.stable_power, &facts.u5_safe,
                               &facts.u5_healthy);
    facts.s3_healthy = cota_local_healthy(facts.now_ms);
    facts.link_healthy = facts.link_healthy && facts.u5_healthy;
    if (!companion_s3_cota_s3_ready_event(&joint_ota, &facts, &event)) {
        return;
    }
    joint_ota_write_window = true;
    if (!companion_joint_ota_step(&joint_ota, &event)) {
        ESP_LOGW(TAG, "COTA S3_READY coordinator commit failed; maintenance required");
    }
    joint_ota_write_window = false;
}

static void cota_put_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static bool cota_admit_selection_matches(const companion_s3_cota_admit_selection_t *left,
                                         const companion_s3_cota_admit_selection_t *right) {
    return left != NULL && right != NULL && left->bytes == right->bytes &&
           left->epoch == right->epoch && left->transaction == right->transaction &&
           memcmp(left->package, right->package, sizeof(left->package)) == 0 &&
           memcmp(left->policy, right->policy, sizeof(left->policy)) == 0;
}

static bool cota_admission_body_from_record(const companion_cota_admission_record_t *record,
                                            uint8_t body[COTA_ADMISSION_BODY_BYTES]) {
    if (record == NULL || body == NULL || record->phase != COMPANION_COTA_ADMISSION_BOUND) {
        return false;
    }
    memset(body, 0, COTA_ADMISSION_BODY_BYTES);
    memcpy(body, "CJD1", 4U);
    cota_put_le32(body + 4U, record->transaction_id);
    cota_put_le32(body + 8U, record->package.bytes);
    memcpy(body + 12U, record->package.sha256, 32U);
    memcpy(body + 44U, record->manifest.manifest_sha256, 32U);
    cota_put_le32(body + 76U, record->policy_epoch);
    memcpy(body + 80U, record->policy_sha256, 32U);
    memcpy(body + 112U, record->source_sha256[0], 32U);
    memcpy(body + 144U, record->source_sha256[1], 32U);
    memcpy(body + 176U, record->manifest.images[0].sha256, 32U);
    memcpy(body + 208U, record->manifest.images[1].sha256, 32U);
    cota_put_le32(body + 240U, record->source_counter[0]);
    cota_put_le32(body + 244U, record->source_counter[1]);
    cota_put_le32(body + 248U, record->rollback_floor[0]);
    cota_put_le32(body + 252U, record->rollback_floor[1]);
    cota_put_le32(body + 256U, record->manifest.images[0].security_counter);
    cota_put_le32(body + 260U, record->manifest.images[1].security_counter);
    return true;
}

static bool cota_admission_binding_digest(const companion_cota_admission_record_t *record,
                                          uint8_t digest[32]) {
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    uint8_t body[COTA_ADMISSION_BODY_BYTES];
    mbedtls_sha256_context sha;
    bool ok;

    if (digest == NULL || !cota_admission_body_from_record(record, body)) {
        return false;
    }
    mbedtls_sha256_init(&sha);
    ok = mbedtls_sha256_starts(&sha, 0) == 0 &&
         mbedtls_sha256_update(&sha, domain, sizeof(domain)) == 0 &&
         mbedtls_sha256_update(&sha, body, sizeof(body)) == 0 &&
         mbedtls_sha256_finish(&sha, digest) == 0;
    mbedtls_sha256_free(&sha);
    return ok;
}

static bool cota_admission_binding_matches(const companion_cota_admission_record_t *record,
                                           const uint8_t binding[32]) {
    uint8_t digest[32];
    return binding != NULL && cota_admission_binding_digest(record, digest) &&
           memcmp(digest, binding, sizeof(digest)) == 0;
}

static bool cota_snapshot_short_string(char destination[COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES],
                                       const char *source, size_t source_capacity) {
    const char *end = source == NULL ? NULL : memchr(source, '\0', source_capacity);
    if (end == NULL || end == source ||
        (size_t)(end - source) >= COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES) {
        return false;
    }
    memset(destination, 0, COMPANION_S3_COTA_SNAPSHOT_STRING_BYTES);
    memcpy(destination, source, (size_t)(end - source));
    return true;
}

static bool
cota_u5_preflight_expected_from_record(const companion_cota_admission_record_t *before,
                                       companion_s3_cota_u5_snapshot_expected_t *expected) {
    companion_cota_trust_status_t trust;

    if (before == NULL || expected == NULL || !cota_u5_snapshot_owner_ready ||
        !cota_admission_ready || !cota_trust_ready || !joint_ota_nvs_ready ||
        !joint_ota_snapshot_restored || joint_ota_snapshot.present ||
        joint_ota_nvs.journal.faulted || joint_ota.initialized || joint_ota.faulted ||
        !cota_decision_nvs_ready || !cota_decision_journal_empty ||
        cota_decision_nvs.journal.faulted || cota_admission_revalidated ||
        cota_admit_selection_ready || cota_read_service.state != COMPANION_COTA_READ_EMPTY ||
        companion_cota_admission_next_first(before) == 0U ||
        (before->phase == COMPANION_COTA_ADMISSION_BOUND &&
         !(cota_admit_owner_ready && !cota_admit_owner.attempted &&
           (cota_admit_owner.state == COMPANION_S3_COTA_ADMIT_IDLE ||
            cota_admit_owner.state == COMPANION_S3_COTA_ADMIT_RECOVERY) &&
           !atomic_load(&cota_install_busy) && !cota_install_owner.active && s3_ota_backend_ready &&
           s3_ota_backend.state == COMPANION_S3_OTA_TARGET_IDLE && !s3_ota_backend.active &&
           !companion_s3_ota_target_stage_in_progress(&s3_ota_backend))) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        trust.phase != COMPANION_COTA_TRUST_IDLE ||
        !cota_bytes_nonzero(trust.policy_sha256, sizeof(trust.policy_sha256))) {
        return false;
    }
    memset(expected, 0, sizeof(*expected));
    expected->phase = COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE;
    expected->trust_epoch = trust.policy_epoch;
    memcpy(expected->trust_sha256, trust.policy_sha256, sizeof(expected->trust_sha256));
    memcpy(expected->hardware, "STM32U575", sizeof("STM32U575"));
    return true;
}

static bool
cota_u5_selection_expected_from_record(const companion_cota_admission_record_t *record,
                                       companion_s3_cota_u5_snapshot_expected_t *expected) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!cota_u5_preflight_expected_from_record(record, expected)) {
        return false;
    }
    const bool exact_request =
        record->phase == COMPANION_COTA_ADMISSION_BOUND &&
        (cota_first_request_pending || cota_first_resuming) && record->transaction_id != 0U &&
        cota_first_request.package.bytes == record->package.bytes &&
        memcmp(cota_first_request.package.sha256, record->package.sha256, 32U) == 0;
    const bool peer_matches =
        exact_request && cota_u5_durable_state_session_known &&
        cota_u5_durable_preinstall_transaction == record->transaction_id &&
        now_ms - cota_u5_durable_source_observed_ms <= COMPANION_S3_COTA_SNAPSHOT_FRESH_MS &&
        cota_session_owner.authenticated && !cota_session_owner.legacy_session &&
        companion_s3_cota_session_owner_get_session(&cota_session_owner, session) &&
        memcmp(session, cota_u5_durable_state_session, sizeof(session)) == 0;
    if (!peer_matches) {
        return !cota_first_resuming;
    }
    if (expected->trust_epoch != record->policy_epoch ||
        memcmp(expected->trust_sha256, record->policy_sha256, 32U) != 0 ||
        !cota_snapshot_short_string(expected->source_version,
                                    record->manifest.images[0].from_version,
                                    sizeof(record->manifest.images[0].from_version)) ||
        !cota_snapshot_short_string(expected->candidate_version,
                                    record->manifest.images[0].to_version,
                                    sizeof(record->manifest.images[0].to_version))) {
        return false;
    }
    expected->phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
    expected->transaction = record->transaction_id;
    expected->source_counter = record->source_counter[0];
    expected->candidate_counter = record->manifest.images[0].security_counter;
    expected->rollback_floor = record->rollback_floor[0];
    memcpy(expected->package_sha256, record->package.sha256, 32U);
    memcpy(expected->source_sha256, record->source_sha256[0], 32U);
    memcpy(expected->candidate_sha256, record->manifest.images[0].sha256, 32U);
    return true;
}

static bool cota_u5_selection_expected(companion_s3_cota_u5_snapshot_expected_t *expected) {
    companion_cota_admission_record_t record;
    return companion_cota_admission_status(&cota_admission, &record) &&
           cota_u5_selection_expected_from_record(&record, expected);
}

static bool cota_u5_snapshot_build_expected(companion_s3_cota_u5_snapshot_expected_t *expected,
                                            bool observe_completed) {
    static const uint8_t decision_domain[] = "COTA-JOINT-DECISION-V1";
    companion_cota_admission_record_t admission;
    companion_cota_trust_status_t trust;
    companion_s3_cota_decision_snapshot_t decision_state;
    esp_ota_img_states_t ota_state;
    uint8_t body[COTA_ADMISSION_BODY_BYTES];
    mbedtls_sha256_context sha;
    bool hashed, local_candidate_pending = false;

    if (observe_completed != (joint_ota.record.stage == COMPANION_JOINT_OTA_COMPLETED) ||
        (observe_completed &&
         (!cota_session_owner.authenticated || cota_session_owner.legacy_session)) ||
        expected == NULL || !cota_u5_snapshot_owner_ready || !cota_admission_revalidated ||
        !cota_admission_ready || !cota_trust_ready || !joint_ota.initialized || joint_ota.faulted ||
        !cota_bytes_nonzero(cota_admission_binding, 32U) ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        admission.transaction_id != joint_ota.record.transaction_id ||
        memcmp(admission.manifest.manifest_sha256, joint_ota.record.manifest_sha256, 32U) != 0 ||
        !cota_admission_binding_matches(&admission, cota_admission_binding) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        trust.phase != COMPANION_COTA_TRUST_IDLE || trust.policy_epoch != admission.policy_epoch ||
        memcmp(trust.policy_sha256, admission.policy_sha256, 32U) != 0 ||
        !cota_admission_body_from_record(&admission, body)) {
        return false;
    }
    if (joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM ||
        joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY) {
        const esp_partition_t *running = esp_ota_get_running_partition();
        if (running == NULL || esp_ota_get_state_partition(running, &ota_state) != ESP_OK ||
            (ota_state != ESP_OTA_IMG_PENDING_VERIFY && ota_state != ESP_OTA_IMG_VALID)) {
            return false;
        }
        local_candidate_pending = ota_state == ESP_OTA_IMG_PENDING_VERIFY;
    }
    memset(expected, 0, sizeof(*expected));
    switch (joint_ota.record.stage) {
    case COMPANION_JOINT_OTA_VERIFIED:
    case COMPANION_JOINT_OTA_WAIT_POWER:
    case COMPANION_JOINT_OTA_S3_TRIAL:
    case COMPANION_JOINT_OTA_U5_TRANSFER:
    case COMPANION_JOINT_OTA_REVERTED:
        expected->phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
        break;
    case COMPANION_JOINT_OTA_ROLLBACK:
        expected->phase = cota_rollback_candidate_phase ? COMPANION_S3_COTA_U5_EXPECT_CANDIDATE
                                                        : COMPANION_S3_COTA_U5_EXPECT_SOURCE;
        break;
    case COMPANION_JOINT_OTA_U5_TRIAL:
        expected->phase = joint_ota.record.u5_boots == 0U ? COMPANION_S3_COTA_U5_EXPECT_SOURCE
                                                          : COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
        break;
    case COMPANION_JOINT_OTA_HEALTH:
    case COMPANION_JOINT_OTA_CONFIRM:
        expected->phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
        break;
    case COMPANION_JOINT_OTA_CONFIRM_RECOVERY:
        expected->phase = local_candidate_pending ? COMPANION_S3_COTA_U5_EXPECT_CANDIDATE
                                                  : COMPANION_S3_COTA_U5_EXPECT_CONFIRMED;
        break;
    case COMPANION_JOINT_OTA_COMPLETED:
        expected->phase = COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED;
        break;
    default:
        return false;
    }
    const bool confirmed =
        expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED || observe_completed;
    expected->transaction = admission.transaction_id;
    expected->trust_epoch = admission.policy_epoch;
    expected->rollback_floor =
        confirmed ? admission.manifest.images[0].security_counter : admission.rollback_floor[0];
    expected->source_counter = admission.source_counter[0];
    expected->candidate_counter = admission.manifest.images[0].security_counter;
    memcpy(expected->package_sha256, admission.package.sha256, 32U);
    memcpy(expected->trust_sha256, admission.policy_sha256, 32U);
    memcpy(expected->source_sha256, admission.source_sha256[0], 32U);
    memcpy(expected->candidate_sha256, admission.manifest.images[0].sha256, 32U);
    if (!cota_snapshot_short_string(expected->hardware, admission.manifest.images[0].hardware,
                                    sizeof(admission.manifest.images[0].hardware)) ||
        !cota_snapshot_short_string(expected->source_version,
                                    admission.manifest.images[0].from_version,
                                    sizeof(admission.manifest.images[0].from_version)) ||
        !cota_snapshot_short_string(expected->candidate_version,
                                    admission.manifest.images[0].to_version,
                                    sizeof(admission.manifest.images[0].to_version))) {
        return false;
    }
    mbedtls_sha256_init(&sha);
    hashed = mbedtls_sha256_starts(&sha, 0) == 0 &&
             mbedtls_sha256_update(&sha, decision_domain, sizeof(decision_domain)) == 0 &&
             mbedtls_sha256_update(&sha, body, sizeof(body)) == 0 &&
             mbedtls_sha256_finish(&sha, expected->decision_sha256) == 0;
    mbedtls_sha256_free(&sha);
    if (!hashed) {
        return false;
    }
    if (!cota_decision_nvs_ready || cota_decision_nvs.journal.faulted ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend,
                                                 &decision_state)) {
        return false;
    }
    const bool decision_committed =
        decision_state.present && !cota_decision_nvs.pending && !cota_decision_write_window;
    if (decision_state.present) {
        uint8_t durable_digest[32];
        if (!companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body,
                                                          durable_digest) ||
            memcmp(expected->decision_sha256, durable_digest, sizeof(durable_digest)) != 0) {
            return false;
        }
        if (decision_committed && !observe_completed) {
            cota_decision_committed_transaction = admission.transaction_id;
            memcpy(cota_decision_committed_digest, durable_digest, sizeof(durable_digest));
        }
        /* Require U5's SNAPSHOT to expose the durable decision only after U5
         * has acknowledged DECIDE in this session or S3 is already confirmed
         * and reconciling a confirmed U5. Requiring it earlier causes local
         * sync_slot() to self-reject on the uncommitted nvs_set_blob record
         * and blocks pre-DECIDE fact collection in cota_u5_decision_try_exchange(). */
        if (confirmed || (decision_committed &&
                          ((cota_u5_decision_owner_ready && cota_u5_decision_owner.acknowledged &&
                            !cota_u5_decision_owner.pending) ||
                           cota_u5_decision_peer_logged))) {
            expected->require_decision = true;
        }
    }
    if (confirmed && !expected->require_decision) {
        return false;
    }
    if ((joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY || observe_completed) &&
        !decision_committed) {
        return false;
    }
    return true;
}

static bool cota_u5_snapshot_expected(companion_s3_cota_u5_snapshot_expected_t *expected) {
    return cota_u5_snapshot_build_expected(expected, false);
}

static bool cota_successor_snapshot_expected(companion_s3_cota_u5_snapshot_expected_t *expected) {
    if (!cota_u5_snapshot_build_expected(expected, true)) {
        return false;
    }
    if (cota_successor_trial_predecessor) {
        expected->phase = COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;
    }
    return true;
}

static bool cota_u5_snapshot_request_expected(companion_s3_cota_u5_snapshot_expected_t *expected) {
    /* Only the serialized UART observer can ask for a terminal snapshot.
     * Write/health consumers use cota_u5_snapshot_expected instead. */
    return cota_u5_snapshot_expected(expected) || cota_successor_snapshot_expected(expected) ||
           cota_u5_selection_expected(expected);
}

static bool cota_u5_snapshot_fresh(uint32_t now_ms, companion_s3_cota_snapshot_t *snapshot,
                                   uint32_t *received_at_ms) {
    companion_s3_cota_u5_snapshot_expected_t expected;
    return cota_u5_snapshot_expected(&expected) &&
           companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected, now_ms,
                                                     snapshot, received_at_ms);
}

static void cota_u5_snapshot_hash_hex(const uint8_t hash[32], char output[65]) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0U; i < 32U; ++i) {
        output[i * 2U] = digits[hash[i] >> 4U];
        output[i * 2U + 1U] = digits[hash[i] & 0x0fU];
    }
    output[64] = '\0';
}

enum {
    COTA_U5_SNAPSHOT_MISMATCH_PROTOCOL = 1U << 0,
    COTA_U5_SNAPSHOT_MISMATCH_FLAGS = 1U << 1,
    COTA_U5_SNAPSHOT_MISMATCH_TRIAL = 1U << 2,
    COTA_U5_SNAPSHOT_MISMATCH_CANDIDATE = 1U << 3,
    COTA_U5_SNAPSHOT_MISMATCH_COUNTER = 1U << 4,
    COTA_U5_SNAPSHOT_MISMATCH_FLOOR = 1U << 5,
    COTA_U5_SNAPSHOT_MISMATCH_TRUST_EPOCH = 1U << 6,
    COTA_U5_SNAPSHOT_MISMATCH_TRANSACTION = 1U << 7,
    COTA_U5_SNAPSHOT_MISMATCH_HARDWARE = 1U << 8,
    COTA_U5_SNAPSHOT_MISMATCH_VERSION = 1U << 9,
    COTA_U5_SNAPSHOT_MISMATCH_IMAGE = 1U << 10,
    COTA_U5_SNAPSHOT_MISMATCH_TRUST = 1U << 11,
    COTA_U5_SNAPSHOT_MISMATCH_PACKAGE = 1U << 12,
    COTA_U5_SNAPSHOT_MISMATCH_DECISION = 1U << 13
};

static uint16_t
cota_u5_snapshot_mismatch_mask(const companion_s3_cota_u5_snapshot_expected_t *expected,
                               const companion_s3_cota_snapshot_t *snapshot, uint16_t version) {
    const uint16_t source_flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                                  COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                  COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    uint16_t mask = 0U;
    bool candidate;
    bool confirmed;
    bool decision;
    if (expected == NULL || snapshot == NULL) {
        return UINT16_MAX;
    }
    if (version != COMPANION_S3_COTA_SNAPSHOT_VERSION) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_PROTOCOL;
    }
    candidate = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    confirmed = expected->phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED ||
                expected->phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED ||
                expected->phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR;
    decision = (snapshot->flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U;
    if (expected->phase == COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE) {
        if (snapshot->flags != source_flags) {
            mask |= COTA_U5_SNAPSHOT_MISMATCH_FLAGS;
        }
    } else {
        uint16_t expected_flags =
            COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
        if (!candidate) {
            expected_flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED;
        } else {
            expected_flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                              COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
        }
        if (expected->require_decision) {
            expected_flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
        }
        if ((snapshot->flags & expected_flags) != expected_flags) {
            mask |= COTA_U5_SNAPSHOT_MISMATCH_FLAGS;
        }
    }
    if ((candidate && (!snapshot->candidate_running || snapshot->trial_attempts == 0U ||
                       snapshot->trial_attempts > 3U)) ||
        (!candidate && (snapshot->candidate_running || snapshot->trial_attempts != 0U))) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_CANDIDATE | COTA_U5_SNAPSHOT_MISMATCH_TRIAL;
    }
    if ((!confirmed && snapshot->active_transaction != expected->transaction) ||
        (confirmed && snapshot->active_transaction != 0U &&
         snapshot->active_transaction != expected->transaction)) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_TRANSACTION;
    }
    if (snapshot->trust_epoch != expected->trust_epoch) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_TRUST_EPOCH;
    }
    if (memcmp(snapshot->trust_sha256, expected->trust_sha256, 32U) != 0) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_TRUST;
    }
    if (strcmp(snapshot->hardware, expected->hardware) != 0) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_HARDWARE;
    }
    if (expected->phase != COMPANION_S3_COTA_U5_EXPECT_PREFLIGHT_SOURCE) {
        const uint8_t *image =
            confirmed || candidate ? expected->candidate_sha256 : expected->source_sha256;
        const uint32_t counter =
            confirmed || candidate ? expected->candidate_counter : expected->source_counter;
        const char *version_text =
            confirmed || candidate ? expected->candidate_version : expected->source_version;
        if (snapshot->security_counter != counter) {
            mask |= COTA_U5_SNAPSHOT_MISMATCH_COUNTER;
        }
        if (snapshot->rollback_floor != expected->rollback_floor) {
            mask |= COTA_U5_SNAPSHOT_MISMATCH_FLOOR;
        }
        if (memcmp(snapshot->image_sha256, image, 32U) != 0) {
            mask |= COTA_U5_SNAPSHOT_MISMATCH_IMAGE;
        }
        if (strcmp(snapshot->version, version_text) != 0) {
            mask |= COTA_U5_SNAPSHOT_MISMATCH_VERSION;
        }
    }
    if (!confirmed && memcmp(snapshot->active_package_sha256, expected->package_sha256, 32U) != 0) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_PACKAGE;
    }
    if (expected->require_decision != decision ||
        (decision &&
         memcmp(snapshot->durable_decision_sha256, expected->decision_sha256, 32U) != 0)) {
        mask |= COTA_U5_SNAPSHOT_MISMATCH_DECISION;
    }
    return mask;
}

static bool cota_u5_snapshot_same_identity(const companion_s3_cota_snapshot_t *left,
                                           const companion_s3_cota_snapshot_t *right) {
    return left->flags == right->flags && left->boot_slot == right->boot_slot &&
           left->trial_attempts == right->trial_attempts &&
           left->candidate_running == right->candidate_running &&
           left->security_counter == right->security_counter &&
           left->rollback_floor == right->rollback_floor &&
           left->trust_epoch == right->trust_epoch &&
           left->active_transaction == right->active_transaction &&
           memcmp(left->image_sha256, right->image_sha256, sizeof(left->image_sha256)) == 0 &&
           memcmp(left->trust_sha256, right->trust_sha256, sizeof(left->trust_sha256)) == 0 &&
           memcmp(left->active_package_sha256, right->active_package_sha256,
                  sizeof(left->active_package_sha256)) == 0 &&
           memcmp(left->durable_decision_sha256, right->durable_decision_sha256,
                  sizeof(left->durable_decision_sha256)) == 0 &&
           memcmp(left->hardware, right->hardware, sizeof(left->hardware)) == 0 &&
           memcmp(left->version, right->version, sizeof(left->version)) == 0;
}

static bool
cota_u5_terminal_probe_finished(const uint8_t session[COMPANION_S3_COTA_SESSION_BYTES]) {
    return joint_ota.initialized && joint_ota.record.stage == COMPANION_JOINT_OTA_COMPLETED &&
           cota_u5_snapshot_owner.requested &&
           cota_u5_snapshot_owner.expected.phase ==
               (cota_successor_trial_predecessor
                    ? COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR
                    : COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED) &&
           memcmp(cota_u5_snapshot_owner.session, session, COMPANION_S3_COTA_SESSION_BYTES) == 0 &&
           (cota_u5_snapshot_owner.valid ||
            (!cota_successor_trial_predecessor && cota_u5_snapshot_owner.terminal_attempts >=
                                                      COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS));
}

static void cota_u5_snapshot_try_poll(uint32_t now_ms) {
    static uint8_t reported_session[COMPANION_S3_COTA_SESSION_BYTES];
    static companion_s3_cota_snapshot_t reported_snapshot;
    static bool session_reported;
    static bool preflight_reported;
    static bool result_reported;
    static bool reported_valid;
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_snapshot_t snapshot;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint32_t received_at_ms = 0U;
    companion_s3_cota_u5_snapshot_diagnostic_t diagnostic;
    uint8_t peer_error = 0U;
    companion_s3_cota_snapshot_t diagnostic_snapshot;
    uint16_t diagnostic_version = 0U;
    memset(&diagnostic_snapshot, 0, sizeof(diagnostic_snapshot));
    if (!cota_u5_snapshot_owner_ready) {
        return;
    }
    if (!companion_s3_cota_session_owner_get_session(&cota_session_owner, session)) {
        (void)companion_s3_cota_u5_snapshot_owner_poll(&cota_u5_snapshot_owner, NULL, now_ms);
        session_reported = false;
        preflight_reported = false;
        result_reported = false;
        reported_valid = false;
        memset(reported_session, 0, sizeof(reported_session));
        return;
    }
    if (!session_reported || memcmp(reported_session, session, sizeof(session)) != 0) {
        memcpy(reported_session, session, sizeof(reported_session));
        session_reported = true;
        preflight_reported = false;
        result_reported = false;
        reported_valid = false;
        memset(&reported_snapshot, 0, sizeof(reported_snapshot));
    }
    if (!cota_u5_snapshot_owner.pending && cota_u5_terminal_probe_finished(session)) {
        return;
    }
    const bool available = cota_u5_snapshot_request_expected(&expected);
    (void)companion_s3_cota_u5_snapshot_owner_poll(&cota_u5_snapshot_owner,
                                                   available ? &expected : NULL, now_ms);
    if (companion_s3_cota_u5_snapshot_owner_take_diagnostic_ex(&cota_u5_snapshot_owner, &diagnostic,
                                                               &peer_error, &diagnostic_snapshot,
                                                               &diagnostic_version)) {
        switch (diagnostic) {
        case COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_PEER_ERROR:
            ESP_LOGW(TAG, "COTA_U5_SNAPSHOT peer_error=%u transaction=%lu", (unsigned)peer_error,
                     (unsigned long)cota_u5_snapshot_owner.expected.transaction);
            if (cota_successor_trial_predecessor && peer_error != 4U &&
                cota_u5_snapshot_owner.expected.phase ==
                    COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR) {
                cota_first_selection_cancel("peer rejected successor predecessor proof");
                return;
            }
            break;
        case COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_RESPONSE_INVALID:
            ESP_LOGW(TAG, "COTA_U5_SNAPSHOT response_invalid sequence=%lu",
                     (unsigned long)cota_u5_snapshot_owner.sequence);
            break;
        case COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_SOURCE_MISMATCH: {
            char image_hash[65];
            char trust_hash[65];
            char package_hash[65];
            char decision_hash[65];
            char expected_trust_hash[65];
            cota_u5_snapshot_hash_hex(diagnostic_snapshot.image_sha256, image_hash);
            cota_u5_snapshot_hash_hex(diagnostic_snapshot.trust_sha256, trust_hash);
            cota_u5_snapshot_hash_hex(diagnostic_snapshot.active_package_sha256, package_hash);
            cota_u5_snapshot_hash_hex(diagnostic_snapshot.durable_decision_sha256, decision_hash);
            cota_u5_snapshot_hash_hex(cota_u5_snapshot_owner.expected.trust_sha256,
                                      expected_trust_hash);
            ESP_LOGW(TAG,
                     "COTA_U5_SNAPSHOT source_mismatch mask=0x%04x protocol=%u "
                     "flags=%u counter=%lu floor=%lu trust_epoch=%lu transaction=%lu "
                     "candidate=%u attempts=%u hardware=%s version=%s",
                     (unsigned)cota_u5_snapshot_mismatch_mask(&cota_u5_snapshot_owner.expected,
                                                              &diagnostic_snapshot,
                                                              diagnostic_version),
                     (unsigned)diagnostic_version, (unsigned)diagnostic_snapshot.flags,
                     (unsigned long)diagnostic_snapshot.security_counter,
                     (unsigned long)diagnostic_snapshot.rollback_floor,
                     (unsigned long)diagnostic_snapshot.trust_epoch,
                     (unsigned long)diagnostic_snapshot.active_transaction,
                     diagnostic_snapshot.candidate_running ? 1U : 0U,
                     (unsigned)diagnostic_snapshot.trial_attempts, diagnostic_snapshot.hardware,
                     diagnostic_snapshot.version);
            ESP_LOGW(TAG,
                     "COTA_U5_SNAPSHOT hashes image=%s trust=%s package=%s decision=%s "
                     "expected_hardware=%s expected_trust_epoch=%lu expected_trust=%s",
                     image_hash, trust_hash, package_hash, decision_hash,
                     cota_u5_snapshot_owner.expected.hardware,
                     (unsigned long)cota_u5_snapshot_owner.expected.trust_epoch,
                     expected_trust_hash);
        } break;
        case COMPANION_S3_COTA_U5_SNAPSHOT_DIAGNOSTIC_NONE:
        default:
            break;
        }
    }
    if (!available && !preflight_reported) {
        ESP_LOGW(TAG,
                 "COTA_U5_SNAPSHOT request unavailable admission=%u trust=%u revalidated=%u "
                 "joint_ready=%u decision_ready=%u decision_empty=%u",
                 (unsigned)cota_admission_ready, (unsigned)cota_trust_ready,
                 (unsigned)cota_admission_revalidated, (unsigned)joint_ota_nvs_ready,
                 (unsigned)cota_decision_nvs_ready, (unsigned)cota_decision_journal_empty);
        preflight_reported = true;
    }
    if (!cota_u5_snapshot_owner.requested || cota_u5_snapshot_owner.pending) {
        return;
    }
    const bool valid =
        available && companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected,
                                                               now_ms, &snapshot, &received_at_ms);
    if (valid) {
        static companion_s3_cota_u5_snapshot_phase_t reported_phase;
        if (result_reported && reported_valid && reported_phase == expected.phase &&
            cota_u5_snapshot_same_identity(&snapshot, &reported_snapshot)) {
            return;
        }
        char image_hash[65];
        char trust_hash[65];
        cota_u5_snapshot_hash_hex(snapshot.image_sha256, image_hash);
        cota_u5_snapshot_hash_hex(snapshot.trust_sha256, trust_hash);
        ESP_LOGI(TAG,
                 "COTA_U5_SNAPSHOT valid=1 flags=%u hardware=%s version=%s image_sha256=%s "
                 "counter=%lu rollback_floor=%lu trust_epoch=%lu trust_sha256=%s "
                 "candidate=%u attempts=%u transaction=%lu received_ms=%lu terminal_read_only=%u "
                 "trial_predecessor=%u",
                 (unsigned)snapshot.flags, snapshot.hardware, snapshot.version, image_hash,
                 (unsigned long)snapshot.security_counter, (unsigned long)snapshot.rollback_floor,
                 (unsigned long)snapshot.trust_epoch, trust_hash,
                 (unsigned)snapshot.candidate_running, (unsigned)snapshot.trial_attempts,
                 (unsigned long)snapshot.active_transaction, (unsigned long)received_at_ms,
                 (unsigned)(expected.phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED ||
                            expected.phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR),
                 (unsigned)(expected.phase == COMPANION_S3_COTA_U5_EXPECT_TRIAL_PREDECESSOR));
        if (expected.phase == COMPANION_S3_COTA_U5_EXPECT_TERMINAL_CONFIRMED) {
            companion_s3_cota_floor_snapshot_t floor;
            if (cota_floor_ready && companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor)) {
                const bool matching_decision =
                    floor.record.transaction_id == expected.transaction &&
                    memcmp(floor.record.decision_sha256, expected.decision_sha256, 32U) == 0;
                ESP_LOGI(TAG,
                         "COTA S3 protected floor=%lu generation=%lu transaction=%lu "
                         "matches_terminal_decision=%u",
                         (unsigned long)floor.record.floor, (unsigned long)floor.record.generation,
                         (unsigned long)floor.record.transaction_id, (unsigned)matching_decision);
            } else {
                ESP_LOGW(TAG, "COTA S3 protected floor unavailable; no successor anchor");
            }
        }
        reported_snapshot = snapshot;
        reported_phase = expected.phase;
        result_reported = true;
        reported_valid = true;
    } else if (!result_reported || reported_valid) {
        ESP_LOGW(TAG,
                 "COTA_U5_SNAPSHOT valid=0 sequence=%lu transaction=%lu phase=%u "
                 "pending=%u; no validated U5 source facts",
                 (unsigned long)cota_u5_snapshot_owner.sequence,
                 (unsigned long)cota_u5_snapshot_owner.expected.transaction,
                 (unsigned)cota_u5_snapshot_owner.expected.phase,
                 (unsigned)cota_u5_snapshot_owner.pending);
        result_reported = true;
        reported_valid = false;
    }
}

static void cota_u5_snapshot_try_start(uint32_t now_ms) {
    companion_s3_cota_u5_snapshot_expected_t expected;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (cota_successor_transfer_active || !cota_u5_snapshot_owner_ready ||
        cota_u5_snapshot_owner.pending ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        cota_u5_terminal_probe_finished(session)) {
        return;
    }
    if (cota_u5_snapshot_request_expected(&expected)) {
        if (companion_s3_cota_u5_snapshot_owner_start(&cota_u5_snapshot_owner, &expected, now_ms)) {
            ESP_LOGI(TAG, "COTA_U5_SNAPSHOT request started transaction=%lu phase=%u",
                     (unsigned long)expected.transaction, (unsigned)expected.phase);
        }
    }
}

static bool cota_u5_durable_state_matches_journal(void) {
    return cota_u5_durable_reconciliation ==
           COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_TRANSACTION_MATCH;
}

static void cota_first_release_rejected(void) {
    companion_cota_admission_record_t record;
    companion_s3_cota_decision_snapshot_t decision;
    if (!cota_admit_owner_ready || cota_admit_owner.rejection_reason == 0U ||
        !cota_first_persist_attempted || !atomic_load(&cota_first_busy) || joint_ota.initialized ||
        joint_ota.faulted || joint_ota_nvs.journal.faulted || !cota_decision_nvs_ready ||
        cota_decision_nvs.journal.faulted || !cota_decision_journal_empty ||
        cota_install_owner.active || atomic_load(&cota_install_busy) || !s3_ota_backend_ready ||
        s3_ota_backend.active || s3_ota_backend.state != COMPANION_S3_OTA_TARGET_IDLE ||
        cota_read_service.state != COMPANION_COTA_READ_EMPTY ||
        cota_read_service.reader.file != NULL ||
        !companion_cota_admission_status(&cota_admission, &record) ||
        record.phase != COMPANION_COTA_ADMISSION_BOUND ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend, &decision) ||
        decision.present) {
        return;
    }
    companion_s3_cota_admit_selection_t bound = {.transaction = record.transaction_id,
                                                 .bytes = record.package.bytes,
                                                 .epoch = record.policy_epoch};
    memcpy(bound.package, record.package.sha256, sizeof(bound.package));
    memcpy(bound.policy, record.policy_sha256, sizeof(bound.policy));
    if (companion_s3_cota_admit_owner_rearm_rejected(&cota_admit_owner, &bound, true)) {
        cota_first_persist_attempted = false;
        cota_first_selection_cancel("rejected admission reconciled on new session");
        ESP_LOGI(TAG, "COTA rejected SELECT transaction=%lu retained for administrator replacement",
                 (unsigned long)record.transaction_id);
    }
}

static void cota_u5_durable_state_try_poll(uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    companion_s3_cota_u5_durable_state_t peer;
    companion_s3_cota_u5_durable_state_diagnostic_t diagnostic;
    uint8_t peer_error = 0U;
    if (!cota_u5_durable_state_owner_ready ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session)) {
        cota_u5_durable_state_session_known = false;
        cota_u5_durable_source_idle = false;
        cota_u5_durable_preinstall_transaction = 0U;
        cota_u5_durable_state_attempted = false;
        cota_u5_durable_state_retry_at_ms = now_ms;
        cota_u5_durable_reconciliation = COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE;
        return;
    }
    if (!cota_u5_durable_state_session_known ||
        memcmp(session, cota_u5_durable_state_session, sizeof(session)) != 0) {
        companion_s3_cota_u5_durable_state_owner_invalidate(&cota_u5_durable_state_owner);
        memcpy(cota_u5_durable_state_session, session, sizeof(session));
        cota_u5_durable_state_session_known = true;
        cota_u5_durable_source_idle = false;
        cota_u5_durable_preinstall_transaction = 0U;
        cota_u5_durable_state_attempted = false;
        cota_u5_durable_state_retry_at_ms = now_ms;
        cota_u5_durable_reconciliation = COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE;
    }
    if (cota_u5_durable_state_owner.pending) {
        (void)companion_s3_cota_u5_durable_state_owner_poll(&cota_u5_durable_state_owner);
    }
    if (companion_s3_cota_u5_durable_state_owner_take_diagnostic(&cota_u5_durable_state_owner,
                                                                 &diagnostic, &peer_error)) {
        cota_u5_durable_preinstall_transaction = 0U;
        if (diagnostic == COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_PEER_ERROR) {
            ESP_LOGW(TAG, "COTA_U5_DURABLE_STATE peer_error=%u", (unsigned)peer_error);
        } else {
            ESP_LOGW(TAG, "COTA_U5_DURABLE_STATE response_invalid");
        }
    }
    if (companion_s3_cota_u5_durable_state_owner_take(&cota_u5_durable_state_owner, &peer)) {
        cota_u5_durable_source_idle = companion_s3_cota_u5_durable_source_idle(&peer);
        cota_u5_durable_preinstall_transaction =
            companion_s3_cota_u5_durable_preinstall_transaction(&peer);
        cota_u5_durable_source_observed_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        companion_joint_ota_journal_snapshot_t local = {0};
        if (!joint_ota_nvs_ready ||
            !companion_joint_ota_journal_load(&joint_ota_nvs.journal.backend, &local)) {
            cota_u5_durable_reconciliation =
                COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE;
        } else {
            cota_u5_durable_reconciliation =
                companion_s3_cota_u5_durable_state_reconcile(&peer, &local);
            if (cota_u5_durable_source_idle &&
                cota_u5_durable_reconciliation ==
                    COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_EMPTY_MATCH) {
                cota_first_release_rejected();
            }
        }
        if (peer.install_result == 5U && peer.install_valid == 0U) {
            cota_u5_durable_state_attempted = false;
            cota_u5_durable_state_retry_at_ms = now_ms + 1000U;
        } else if (cota_u5_durable_reconciliation !=
                   COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE) {
            ESP_LOGI(TAG,
                     "COTA_U5_DURABLE_STATE reconciliation=%u local_present=%u "
                     "local_transaction=%lu peer_admission=%lu peer_install=%lu",
                     (unsigned)cota_u5_durable_reconciliation, (unsigned)local.present,
                     (unsigned long)local.record.transaction_id,
                     (unsigned long)peer.admission_transaction,
                     (unsigned long)peer.install_transaction);
        }
    }
}

static void cota_u5_durable_state_try_start(uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    const bool selection_refresh =
        cota_first_request_pending || (cota_first_checking && cota_first_resuming);
    if (cota_successor_transfer_active || !cota_u5_durable_state_owner_ready ||
        !joint_ota_nvs_ready || (cota_u5_durable_state_attempted && !selection_refresh) ||
        cota_u5_durable_state_owner.pending || cota_u5_durable_state_owner.valid ||
        (int32_t)(now_ms - cota_u5_durable_state_retry_at_ms) < 0 ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        !cota_u5_durable_state_session_known ||
        memcmp(session, cota_u5_durable_state_session, sizeof(session)) != 0) {
        return;
    }
    if (companion_s3_cota_u5_durable_state_owner_start(&cota_u5_durable_state_owner,
                                                       COMPANION_S3_COTA_HELLO_TIMEOUT_MS)) {
        cota_u5_durable_state_attempted = true;
        cota_u5_durable_state_retry_at_ms = now_ms + 1000U;
    }
}

static bool cota_first_floor_read(uint32_t *floor) {
    companion_s3_cota_floor_snapshot_t stored;
    if (!cota_floor_ready || !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &stored) ||
        stored.record.generation != 1U || stored.record.transaction_id != 0U) {
        return false;
    }
    if (floor != NULL) {
        *floor = stored.record.floor;
    }
    return true;
}

static bool cota_confirmed_partition_source_snapshot(const esp_partition_t *partition,
                                                     const companion_cota_trust_status_t *trust,
                                                     uint32_t floor,
                                                     companion_s3_cota_snapshot_t *snapshot) {
    esp_app_desc_t description;
    esp_ota_img_states_t ota_state;
    uint8_t image_hash[32];
    companion_s3_cota_trusted_facts_t facts;
    if (trust == NULL || snapshot == NULL || trust->phase != COMPANION_COTA_TRUST_IDLE ||
        esp_get_flash_encryption_mode() != ESP_FLASH_ENC_MODE_RELEASE ||
        !esp_secure_boot_enabled() || !esp_flash_encryption_enabled()) {
        return false;
    }
    if (partition == NULL || partition->type != ESP_PARTITION_TYPE_APP ||
        (partition->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
         partition->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1) ||
        esp_ota_get_partition_description(partition, &description) != ESP_OK ||
        esp_ota_get_state_partition(partition, &ota_state) != ESP_OK ||
        ota_state != ESP_OTA_IMG_VALID || description.secure_version != floor ||
        !companion_s3_cota_partition_identity(partition, 0U, image_hash, NULL) ||
        memchr(description.version, '\0', sizeof(description.version)) == NULL ||
        description.version[0] == '\0') {
        return false;
    }
    facts = (companion_s3_cota_trusted_facts_t){
        .secure_boot_enabled = true,
        .flash_encryption_enabled = true,
        .flash_encryption_release = true,
        .boot_slot = (uint8_t)(partition->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0),
        .security_counter = description.secure_version,
        .rollback_floor = floor,
        .trust_epoch = trust->policy_epoch,
        .observed_timestamp_ms = (uint64_t)esp_timer_get_time() / 1000ULL,
        .hardware = "ESP32-S3-N16R8",
        .version = description.version,
        .confirmed = true,
    };
    memcpy(facts.image_sha256, image_hash, sizeof(image_hash));
    memcpy(facts.trust_sha256, trust->policy_sha256, sizeof(facts.trust_sha256));
    return companion_s3_cota_trusted_facts_build(&facts, snapshot);
}

static bool cota_confirmed_local_source_snapshot(const companion_cota_trust_status_t *trust,
                                                 uint32_t floor,
                                                 companion_s3_cota_snapshot_t *snapshot) {
    return cota_confirmed_partition_source_snapshot(esp_ota_get_running_partition(), trust, floor,
                                                    snapshot);
}

static bool cota_first_local_source_snapshot(const companion_cota_trust_status_t *trust,
                                             companion_s3_cota_snapshot_t *snapshot) {
    uint32_t floor;
    return cota_decision_nvs_ready && cota_decision_journal_empty && joint_ota_nvs_ready &&
           joint_ota_snapshot_restored && !joint_ota_snapshot.present && !joint_ota.initialized &&
           !joint_ota.faulted && cota_first_floor_read(&floor) &&
           cota_confirmed_local_source_snapshot(trust, floor, snapshot);
}

static bool cota_first_source_snapshot_produce(void *context,
                                               companion_s3_cota_snapshot_t *snapshot) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_cota_trust_status_t trust;
    (void)context;
    if (snapshot == NULL || !cota_admission_ready || cota_admission_revalidated ||
        cota_admit_selection_ready || cota_read_service.state != COMPANION_COTA_READ_EMPTY ||
        cota_read_service.reader.file != NULL ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        !cota_u5_selection_expected_from_record(&admission, &expected) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust)) {
        return false;
    }
    if (!atomic_load(&cota_first_busy)) {
        return !cota_first_checking && cota_first_local_source_snapshot(&trust, snapshot);
    }
    /* While exact resume waits for the U5 worker, let that peer attest this
     * still-confirmed S3 source. No grant or package bytes are exposed here. */
    return expected.transaction != 0U &&
           companion_s3_lan_http_server_authorize_session(&cota_first_request.administrator,
                                                          true) &&
           cota_first_local_source_snapshot(&trust, snapshot) &&
           memcmp(snapshot->image_sha256, admission.source_sha256[1], 32U) == 0 &&
           snapshot->security_counter == admission.source_counter[1] &&
           snapshot->rollback_floor == admission.rollback_floor[1] &&
           strcmp(snapshot->version, admission.manifest.images[1].from_version) == 0;
}

static bool cota_first_source_capture(companion_s3_cota_first_source_t *source,
                                      companion_s3_cota_snapshot_t *s3_snapshot) {
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_snapshot_t u5, s3;
    companion_cota_trust_status_t trust;
    uint32_t received_at_ms;
    uint64_t now_ms;
    if (source == NULL || !cota_u5_selection_expected(&expected) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        !cota_first_local_source_snapshot(&trust, &s3)) {
        return false;
    }
    now_ms = (uint64_t)esp_timer_get_time() / 1000ULL;
    if (!companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected,
                                                   (uint32_t)now_ms, &u5, &received_at_ms)) {
        return false;
    }
    const bool prepared = expected.transaction == 0U
                              ? companion_s3_cota_first_source_prepare(
                                    &u5, received_at_ms, &s3, cota_trust_nvs.environment,
                                    trust.policy_epoch, trust.policy_sha256, now_ms, source)
                              : companion_s3_cota_bound_source_prepare(
                                    &u5, received_at_ms, &s3, cota_trust_nvs.environment,
                                    trust.policy_epoch, trust.policy_sha256, now_ms,
                                    expected.transaction, expected.package_sha256, source);
    if (!prepared) {
        return false;
    }
    if (s3_snapshot != NULL) {
        *s3_snapshot = s3;
    }
    return true;
}

static bool cota_first_selection_gate(const companion_cota_admission_record_t *before,
                                      const companion_cota_admission_record_t *after) {
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_snapshot_t u5;
    companion_s3_cota_first_source_t current;
    companion_cota_trust_status_t trust;
    const esp_partition_t *running;
    esp_app_desc_t description;
    esp_ota_img_states_t ota_state;
    uint32_t received_at_ms;
    uint32_t floor;
    const uint64_t monotonic_ms = (uint64_t)esp_timer_get_time() / 1000ULL;
    const uint32_t now_ms = (uint32_t)monotonic_ms;
    /* The NVS writer clears admission.ready before its second gate. The
     * decoded, unchanged before-record remains authoritative here. An orphan
     * requires fresh peer proof of empty admission/install journals. */
    if (!cota_first_commit_window || !cota_first_checking || !cota_first_persist_attempted ||
        !atomic_load(&cota_first_busy) || after == NULL ||
        after->phase != COMPANION_COTA_ADMISSION_BOUND ||
        after->transaction_id != companion_cota_admission_next_first(before) ||
        after->package.bytes != cota_first_request.package.bytes ||
        memcmp(after->package.sha256, cota_first_request.package.sha256, 32U) != 0 ||
        cota_first_reader.file == NULL || cota_first_reader.bytes != after->package.bytes ||
        (uint32_t)(now_ms - cota_first_started_ms) > 120000U ||
        !companion_s3_lan_http_server_authorize_session(&cota_first_request.administrator, true) ||
        !cota_u5_selection_expected_from_record(before, &expected) ||
        (expected.transaction != 0U) != cota_first_resuming ||
        !companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected, now_ms, &u5,
                                                   &received_at_ms) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        !(cota_first_resuming
              ? companion_s3_cota_bound_source_prepare(
                    &u5, received_at_ms, &cota_first_commit_s3_snapshot, cota_trust_nvs.environment,
                    trust.policy_epoch, trust.policy_sha256, monotonic_ms, expected.transaction,
                    expected.package_sha256, &current)
              : companion_s3_cota_first_source_prepare(
                    &u5, received_at_ms, &cota_first_commit_s3_snapshot, cota_trust_nvs.environment,
                    trust.policy_epoch, trust.policy_sha256, monotonic_ms, &current)) ||
        !companion_s3_cota_first_source_equal(&current, &cota_first_source) ||
        trust.policy_epoch != after->policy_epoch ||
        memcmp(trust.policy_sha256, after->policy_sha256, 32U) != 0 ||
        strcmp(after->environment, current.policy.environment) != 0 ||
        strcmp(after->channel, current.policy.channel) != 0 ||
        memcmp(after->source_sha256, current.source_sha256, sizeof(current.source_sha256)) != 0 ||
        memcmp(after->source_counter, current.source_counter, sizeof(current.source_counter)) !=
            0 ||
        memcmp(after->rollback_floor, current.policy.rollback_floor,
               sizeof(current.policy.rollback_floor)) != 0 ||
        strcmp(after->manifest.images[0].hardware, current.policy.hardware[0]) != 0 ||
        strcmp(after->manifest.images[1].hardware, current.policy.hardware[1]) != 0 ||
        strcmp(after->manifest.images[0].from_version, current.policy.current_version[0]) != 0 ||
        strcmp(after->manifest.images[1].from_version, current.policy.current_version[1]) != 0 ||
        esp_get_flash_encryption_mode() != ESP_FLASH_ENC_MODE_RELEASE ||
        !esp_secure_boot_enabled() || !esp_flash_encryption_enabled() ||
        !cota_first_floor_read(&floor) || floor != cota_first_commit_s3_snapshot.rollback_floor) {
        return false;
    }
    running = esp_ota_get_running_partition();
    return running != NULL &&
           running->subtype == (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 +
                                                         cota_first_commit_s3_snapshot.boot_slot) &&
           esp_ota_get_state_partition(running, &ota_state) == ESP_OK &&
           ota_state == ESP_OTA_IMG_VALID &&
           esp_ota_get_partition_description(running, &description) == ESP_OK &&
           description.secure_version == cota_first_commit_s3_snapshot.security_counter &&
           memchr(description.version, '\0', sizeof(description.version)) != NULL &&
           strcmp(description.version, cota_first_commit_s3_snapshot.version) == 0;
}

static bool cota_u5_health_expected(companion_s3_cota_u5_health_expected_t *expected) {
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected;
    if (expected == NULL || !cota_u5_health_owner_ready ||
        !cota_u5_snapshot_expected(&snapshot_expected)) {
        return false;
    }
    *expected = (companion_s3_cota_u5_health_expected_t){
        .transaction = snapshot_expected.transaction,
        .security_counter = snapshot_expected.phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE
                                ? snapshot_expected.source_counter
                                : snapshot_expected.candidate_counter,
        .rollback_floor = snapshot_expected.rollback_floor,
        .phase = snapshot_expected.phase,
    };
    memcpy(expected->package_sha256, snapshot_expected.package_sha256, 32U);
    memcpy(expected->image_sha256,
           snapshot_expected.phase == COMPANION_S3_COTA_U5_EXPECT_SOURCE
               ? snapshot_expected.source_sha256
               : snapshot_expected.candidate_sha256,
           32U);
    memcpy(expected->decision_sha256, snapshot_expected.decision_sha256, 32U);
    return true;
}

static bool cota_u5_health_facts(uint32_t now_ms, bool *stable_power, bool *u5_safe,
                                 bool *u5_healthy) {
    companion_s3_cota_u5_health_expected_t expected;
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected;
    if (stable_power == NULL || u5_safe == NULL || u5_healthy == NULL) {
        return false;
    }
    *stable_power = false;
    *u5_safe = false;
    *u5_healthy = false;
    /* Legacy target field names carry compiled-scope operation permissions.
     * The health owner's physical power/motion facts are exported separately. */
    return cota_u5_snapshot_expected(&snapshot_expected) && cota_u5_health_expected(&expected) &&
           companion_s3_cota_u5_health_owner_write_permissions(
               &cota_u5_health_owner, &cota_u5_snapshot_owner, &expected, now_ms,
               &snapshot_expected, stable_power, u5_safe, u5_healthy);
}

static bool cota_u5_source_health_fresh(uint32_t now_ms, companion_s3_cota_u5_health_t *health) {
    companion_s3_cota_u5_health_expected_t expected;
    companion_s3_cota_snapshot_t snapshot;
    if (health == NULL || !cota_u5_health_expected(&expected) ||
        expected.phase != COMPANION_S3_COTA_U5_EXPECT_SOURCE ||
        !cota_u5_snapshot_fresh(now_ms, &snapshot, NULL) ||
        (snapshot.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U ||
        !companion_s3_cota_u5_health_owner_fresh(&cota_u5_health_owner, &expected, now_ms, health,
                                                 NULL)) {
        return false;
    }
    return companion_s3_cota_u5_health_matches_snapshot(&expected, health, &snapshot);
}

static void cota_u5_health_try_poll(uint32_t now_ms) {
    companion_s3_cota_u5_health_expected_t expected;
    if (!cota_u5_health_owner_ready) {
        return;
    }
    const bool available = cota_u5_health_expected(&expected);
    const bool was_pending = cota_u5_health_owner.pending;
    (void)companion_s3_cota_u5_health_owner_poll(&cota_u5_health_owner,
                                                 available ? &expected : NULL, now_ms);
    if (!available || expected.phase != COMPANION_S3_COTA_U5_EXPECT_SOURCE ||
        (joint_ota.record.stage != COMPANION_JOINT_OTA_VERIFIED &&
         joint_ota.record.stage != COMPANION_JOINT_OTA_WAIT_POWER) ||
        !was_pending || cota_u5_health_owner.pending) {
        return;
    }
    companion_s3_cota_u5_health_t health;
    if (!cota_u5_source_health_fresh(now_ms, &health)) {
        ESP_LOGI(TAG, "COTA_U5_HEALTH source unavailable transaction=%lu",
                 (unsigned long)expected.transaction);
        return;
    }
    ESP_LOGI(TAG,
             "COTA_U5_HEALTH source transaction=%lu valid_mask=0x%02lx healthy_mask=0x%02lx "
             "missing_mask=0x%02lx u5_observed_ms=%lu",
             (unsigned long)expected.transaction, (unsigned long)health.valid_mask,
             (unsigned long)health.healthy_mask,
             (unsigned long)(health.valid_mask & ~health.healthy_mask),
             (unsigned long)health.observed_at_ms);
}

static void cota_u5_health_try_start(uint32_t now_ms) {
    companion_s3_cota_u5_health_expected_t expected;
    companion_s3_cota_snapshot_t snapshot;
    if (!cota_successor_transfer_active && cota_u5_health_owner_ready &&
        !cota_u5_snapshot_owner.pending && cota_u5_health_expected(&expected) &&
        cota_u5_snapshot_fresh(now_ms, &snapshot, NULL)) {
        (void)companion_s3_cota_u5_health_owner_start(&cota_u5_health_owner, &expected, now_ms);
    }
}

static bool cota_u5_candidate_health_fresh(uint32_t now_ms, companion_s3_cota_u5_health_t *health) {
    companion_s3_cota_u5_health_expected_t expected;
    companion_s3_cota_snapshot_t snapshot;
    return health != NULL && cota_u5_health_expected(&expected) &&
           expected.phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE &&
           cota_u5_snapshot_fresh(now_ms, &snapshot, NULL) &&
           (snapshot.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U &&
           (snapshot.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) == 0U &&
           companion_s3_cota_u5_health_owner_fresh(&cota_u5_health_owner, &expected, now_ms, health,
                                                   NULL) &&
           companion_s3_cota_u5_health_matches_snapshot(&expected, health, &snapshot);
}

static void cota_rollback_peer_phase_poll(uint32_t now_ms) {
    if (!joint_ota.initialized || joint_ota.record.stage != COMPANION_JOINT_OTA_ROLLBACK) {
        cota_rollback_phase_started = false;
        cota_rollback_candidate_phase = false;
        return;
    }
    if (!cota_u5_rollback_owner_ready || cota_u5_rollback_owner.pending ||
        cota_u5_snapshot_owner.pending || cota_u5_health_owner.pending ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return;
    }
    if (cota_u5_rollback_owner.response_state != 0U) {
        cota_rollback_candidate_phase = false;
        if (companion_s3_cota_u5_rollback_owner_reconnect_due(&cota_u5_rollback_owner, now_ms)) {
            companion_s3_cota_session_owner_invalidate(&cota_session_owner);
        }
        return;
    }
    if (!cota_rollback_phase_started) {
        cota_rollback_phase_started = true;
        cota_rollback_phase_started_ms = now_ms;
    }
    /* Probe source first, then candidate only after a well-formed snapshot
     * failed the exact source expectation. Never relabel a cached snapshot. */
    if (cota_u5_snapshot_owner.requested && !cota_u5_snapshot_owner.valid &&
        (uint32_t)(now_ms - cota_rollback_phase_started_ms) >= 3000U) {
        cota_rollback_candidate_phase = !cota_rollback_candidate_phase;
        cota_rollback_phase_started_ms = now_ms;
        companion_s3_cota_u5_snapshot_owner_invalidate(&cota_u5_snapshot_owner);
        companion_s3_cota_u5_health_owner_invalidate(&cota_u5_health_owner);
    }
}

static bool cota_joint_storage_ready(void) {
    return cota_file_store_ready && cota_admission_revalidated && cota_session_owner_ready &&
           companion_s3_cota_session_owner_state(&cota_session_owner) ==
               COMPANION_S3_COTA_SESSION_ESTABLISHED &&
           sd_storage_backend.mounted;
}

static bool joint_ota_write_allowed(void *context) {
    (void)context;
    return joint_ota_write_window && cota_joint_storage_ready();
}

static companion_s3_ota_target_gate_t s3_ota_target_gate(void *context, bool activating) {
    companion_s3_ota_target_facts_t deployment = {0};
    bool candidate_facts_available;
    bool s3_verified = false;
    bool u5_verified = false;
    bool deployment_available;
    bool stable_power = false;
    bool u5_safe = false;
    bool u5_healthy = false;
    (void)context;

    if (!s3_ota_backend_ready || !joint_ota.initialized || joint_ota.faulted ||
        joint_ota.record.transaction_id == 0U || joint_ota.record.sequence == UINT32_MAX ||
        (activating ? joint_ota.record.stage != COMPANION_JOINT_OTA_S3_TRIAL ||
                          s3_ota_backend.state != COMPANION_S3_OTA_TARGET_READY ||
                          s3_ota_backend.active || !cota_s3_candidate_staged()
                    : joint_ota.record.stage != COMPANION_JOINT_OTA_WAIT_POWER ||
                          s3_ota_backend.state < COMPANION_S3_OTA_TARGET_IDLE ||
                          s3_ota_backend.state > COMPANION_S3_OTA_TARGET_READING_BACK)) {
        return COMPANION_S3_OTA_GATE_STATE_REJECTED;
    }
    candidate_facts_available =
        cota_install_candidate_verification_facts(&s3_verified, &u5_verified);
    if (!candidate_facts_available || !s3_verified || !u5_verified) {
        if (!activating && s3_ota_backend.state != COMPANION_S3_OTA_TARGET_IDLE) {
            ESP_LOGW(TAG,
                     "S3 OTA candidate gate rejected transaction=%lu facts=%u s3_verified=%u "
                     "u5_verified=%u",
                     (unsigned long)joint_ota.record.transaction_id,
                     (unsigned)candidate_facts_available, (unsigned)s3_verified,
                     (unsigned)u5_verified);
        }
        return COMPANION_S3_OTA_GATE_CANDIDATE_REJECTED;
    }
    deployment_available = s3_ota_target_read_facts(NULL, &deployment);
    if (!deployment_available || !deployment.physical_binding_released ||
        !deployment.secure_boot_facts_verified || !deployment.flash_encryption_facts_verified) {
        if (!activating && s3_ota_backend.state != COMPANION_S3_OTA_TARGET_IDLE) {
            ESP_LOGW(TAG,
                     "S3 OTA deployment gate rejected transaction=%lu read=%u physical=%u "
                     "secure_boot=%u flash_encryption=%u",
                     (unsigned long)joint_ota.record.transaction_id, (unsigned)deployment_available,
                     (unsigned)deployment.physical_binding_released,
                     (unsigned)deployment.secure_boot_facts_verified,
                     (unsigned)deployment.flash_encryption_facts_verified);
        }
        return COMPANION_S3_OTA_GATE_DEPLOYMENT_REJECTED;
    }
    /* Activation follows the exact durably admitted S3_TRIAL, not a restored
     * volatile administrator grant. Staging still requires the live request. */
    if (!activating && !cota_install_authorized((uint32_t)(esp_timer_get_time() / 1000LL))) {
        return cota_install_owner.active ? COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION
                                         : COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED;
    }
    /* Take time after the other checks. Never extend the peer health TTL to
     * cover blocking package verification or Flash writes. */
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!cota_u5_health_facts(now_ms, &stable_power, &u5_safe, &u5_healthy)) {
        return COMPANION_S3_OTA_GATE_WAIT_PEER;
    }
    if (!stable_power || !u5_safe || !u5_healthy) {
        static uint32_t reported_unsafe_transaction;
        static uint32_t reported_unsafe_received_ms;
        const companion_s3_cota_u5_health_t *health = &cota_u5_health_owner.health;
        const bool prewrite = s3_ota_backend.state == COMPANION_S3_OTA_TARGET_VERIFYING ||
                              s3_ota_backend.state == COMPANION_S3_OTA_TARGET_BEGINNING;
        const bool wait_scheduler =
            COMPANION_COTA_USB_BOARD_ONLY && !activating &&
            s3_ota_backend.state >= COMPANION_S3_OTA_TARGET_WRITING &&
            s3_ota_backend.state <= COMPANION_S3_OTA_TARGET_READING_BACK &&
            health->valid_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK &&
            health->healthy_mask == (COMPANION_S3_COTA_U5_HEALTH_FACT_MASK &
                                     ~COMPANION_S3_COTA_U5_HEALTH_SCHEDULER_MASK);
        const uint32_t received_ms = cota_u5_health_owner.received_at_ms;
        if (!activating && s3_ota_backend.state != COMPANION_S3_OTA_TARGET_IDLE &&
            ((!prewrite && !wait_scheduler) ||
             reported_unsafe_transaction != joint_ota.record.transaction_id ||
             reported_unsafe_received_ms != received_ms)) {
            /* The serialized loop still owns the exact pair validated above. */
            reported_unsafe_transaction = joint_ota.record.transaction_id;
            reported_unsafe_received_ms = received_ms;
            ESP_LOGW(TAG,
                     "S3 OTA peer gate unsafe transaction=%lu usb_only=%u power_permitted=%u "
                     "safe_permitted=%u u5_healthy=%u valid_mask=0x%02lx healthy_mask=0x%02lx "
                     "missing_mask=0x%02lx u5_observed_ms=%lu sample_age_ms=%lu",
                     (unsigned long)joint_ota.record.transaction_id,
                     (unsigned)COMPANION_COTA_USB_BOARD_ONLY, (unsigned)stable_power,
                     (unsigned)u5_safe, (unsigned)u5_healthy, (unsigned long)health->valid_mask,
                     (unsigned long)health->healthy_mask,
                     (unsigned long)(health->valid_mask & ~health->healthy_mask),
                     (unsigned long)health->observed_at_ms, (unsigned long)(now_ms - received_ms));
        }
        /* A wait never authorizes an SDK call. Recheck the original live
         * grant and the full health mask at the same offset on the next step. */
        return wait_scheduler ? COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER
                              : COMPANION_S3_OTA_GATE_PEER_UNSAFE;
    }
    return COMPANION_S3_OTA_GATE_ALLOWED;
}

static bool s3_ota_target_read_facts(void *context, companion_s3_ota_target_facts_t *facts) {
    (void)context;
    if (facts == NULL) {
        return false;
    }
    *facts = (companion_s3_ota_target_facts_t){0};
    return companion_cota_deployment_read_facts(facts);
}

static bool cota_decision_target_facts(companion_s3_cota_decision_facts_t *facts) {
    companion_s3_ota_target_facts_t deployment = {0};
    companion_s3_cota_snapshot_t u5_snapshot;
    companion_s3_cota_u5_health_expected_t u5_health_expected;
    companion_s3_cota_u5_health_t u5_health;
    uint32_t health_observed_at_ms = 0U;
    const esp_partition_t *running;
    esp_app_desc_t description;
    esp_ota_img_states_t ota_state;
    if (facts == NULL) {
        return false;
    }
    *facts = (companion_s3_cota_decision_facts_t){
        .now_ms = (uint32_t)(esp_timer_get_time() / 1000LL),
        .admission_revalidated = cota_admission_revalidated,
        .session_established = cota_session_owner_ready &&
                               companion_s3_cota_session_owner_state(&cota_session_owner) ==
                                   COMPANION_S3_COTA_SESSION_ESTABLISHED,
    };
    if (s3_ota_target_read_facts(NULL, &deployment)) {
        facts->security_facts_verified =
            deployment.secure_boot_facts_verified && deployment.flash_encryption_facts_verified;
        facts->physical_binding_verified = deployment.physical_binding_released;
    }
    if (!facts->admission_revalidated || !facts->session_established) {
        return true;
    }
    if (cota_u5_snapshot_fresh(facts->now_ms, &u5_snapshot, &facts->peer_observed_at_ms)) {
        facts->u5_security_counter = u5_snapshot.security_counter;
        facts->u5_candidate_running = u5_snapshot.candidate_running;
        memcpy(facts->u5_image_sha256, u5_snapshot.image_sha256, sizeof(facts->u5_image_sha256));
        if (cota_u5_health_expected(&u5_health_expected) &&
            u5_health_expected.phase == COMPANION_S3_COTA_U5_EXPECT_CANDIDATE &&
            companion_s3_cota_u5_health_owner_fresh(&cota_u5_health_owner, &u5_health_expected,
                                                    facts->now_ms, &u5_health,
                                                    &health_observed_at_ms) &&
            companion_s3_cota_u5_health_matches_snapshot(&u5_health_expected, &u5_health,
                                                         &u5_snapshot)) {
            /* Identity and health are separate observations. The older one
             * bounds the pair proof after local Flash hashing finishes. */
            if ((uint32_t)(facts->now_ms - health_observed_at_ms) >
                (uint32_t)(facts->now_ms - facts->peer_observed_at_ms)) {
                facts->peer_observed_at_ms = health_observed_at_ms;
            }
            (void)companion_s3_cota_u5_health_write_permissions(
                &u5_health, &facts->stable_power, &facts->u5_safe, &facts->u5_healthy);
            facts->link_healthy =
                (u5_health.healthy_mask & COMPANION_S3_COTA_U5_HEALTH_LINK_MASK) != 0U;
        }
    }
    running = esp_ota_get_running_partition();
    if (running != NULL && running->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
        running->subtype <= ESP_PARTITION_SUBTYPE_APP_OTA_1 &&
        esp_ota_get_partition_description(running, &description) == ESP_OK &&
        esp_ota_get_state_partition(running, &ota_state) == ESP_OK &&
        companion_s3_cota_partition_identity(running, 0U, facts->s3_image_sha256, NULL)) {
        facts->s3_security_counter = description.secure_version;
        facts->s3_candidate_running = ota_state == ESP_OTA_IMG_PENDING_VERIFY;
        facts->local_observed_at_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    }
    /* Do not let a long local image hash preserve stale peer health. */
    facts->now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    facts->new_pair_verified = cota_runtime_pair_verified(facts->now_ms, false);
    facts->now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    facts->s3_healthy = cota_local_healthy(facts->now_ms);
    return true;
}

static bool cota_trial_partition_matches(const esp_partition_t *partition,
                                         const companion_cota_admission_record_t *admission,
                                         bool candidate) {
    esp_app_desc_t description;
    esp_ota_img_states_t state;
    uint8_t hash[32];
    const companion_cota_image_t *image = &admission->manifest.images[1];
    if (partition == NULL || partition->type != ESP_PARTITION_TYPE_APP ||
        partition->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
        partition->subtype > ESP_PARTITION_SUBTYPE_APP_OTA_1 ||
        esp_ota_get_partition_description(partition, &description) != ESP_OK ||
        esp_ota_get_state_partition(partition, &state) != ESP_OK ||
        memchr(description.version, '\0', sizeof(description.version)) == NULL ||
        description.secure_version !=
            (candidate ? image->security_counter : admission->source_counter[1]) ||
        strcmp(description.version, candidate ? image->to_version : image->from_version) != 0 ||
        (candidate ? state != ESP_OTA_IMG_NEW && state != ESP_OTA_IMG_PENDING_VERIFY
                   : state != ESP_OTA_IMG_VALID) ||
        !companion_s3_cota_partition_identity(partition, candidate ? image->bytes : 0U, hash,
                                              NULL)) {
        return false;
    }
    return memcmp(hash, candidate ? image->sha256 : admission->source_sha256[1], 32U) == 0;
}

static void cota_trial_try_poll(void) {
    static uint32_t last_poll_ms;
    static bool polled;
    static struct {
        bool valid;
        bool candidate;
        uint32_t transaction_id;
        uint32_t address;
        uint32_t expected_bytes;
        uint8_t manifest_sha256[32];
        uint8_t expected_hash[32];
    } peer_slot_cache;
    companion_cota_admission_record_t admission;
    companion_s3_cota_health_identity_t identity;
    companion_s3_cota_decision_snapshot_t decision;
    companion_s3_cota_floor_snapshot_t floor;
    companion_s3_ota_target_facts_t deployment = {0};
    companion_s3_cota_trial_facts_t facts = {0};
    esp_ota_img_states_t running_state;
    companion_joint_ota_event_t event = {0};
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!joint_ota.initialized || joint_ota.faulted || !cota_admission_revalidated ||
        !cota_decision_nvs_ready || cota_decision_nvs.journal.faulted || !cota_health_nvs_ready ||
        (polled && (uint32_t)(now_ms - last_poll_ms) < 1000U) ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        admission.transaction_id != joint_ota.record.transaction_id ||
        memcmp(admission.manifest.manifest_sha256, joint_ota.record.manifest_sha256, 32U) != 0 ||
        !cota_health_identity(&identity) ||
        !companion_s3_cota_runtime_health_bound(&cota_health_nvs.owner, &identity) ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend, &decision)) {
        return;
    }
    const companion_joint_ota_stage_t stage = joint_ota.record.stage;
    if (stage < COMPANION_JOINT_OTA_S3_TRIAL ||
        (stage > COMPANION_JOINT_OTA_HEALTH && stage != COMPANION_JOINT_OTA_ROLLBACK) ||
        decision.present) {
        return;
    }
    if (!cota_trial_runtime.initialized) {
        peer_slot_cache.valid = false;
    }
    if (stage == COMPANION_JOINT_OTA_ROLLBACK) {
        if (!cota_u5_rollback_owner_ready || cota_u5_rollback_owner.faulted ||
            cota_u5_rollback_owner.pending || !cota_floor_ready ||
            !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor) ||
            floor.record.floor != admission.rollback_floor[1] ||
            admission.source_counter[1] < floor.record.floor) {
            polled = true;
            last_poll_ms = now_ms;
            return;
        }
        facts.rollback_floor_verified = true;
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (running == NULL || boot == NULL) {
        polled = true;
        last_poll_ms = now_ms;
        return;
    }
    facts.boot_is_running = running->address == boot->address;
    facts.running_source = cota_trial_partition_matches(running, &admission, false);
    facts.running_candidate = !facts.running_source &&
                              esp_ota_get_state_partition(running, &running_state) == ESP_OK &&
                              running_state == ESP_OTA_IMG_PENDING_VERIFY &&
                              cota_trial_partition_matches(running, &admission, true);
    if (facts.running_candidate && cota_local_candidate_matches(now_ms)) {
        facts.measured_boots = cota_local_snapshot.trial_attempts;
    }
    const esp_partition_t *peer_slot = NULL;
    bool peer_slot_candidate = false;
    if (facts.running_source && !facts.boot_is_running && stage == COMPANION_JOINT_OTA_S3_TRIAL) {
        peer_slot = boot;
        peer_slot_candidate = true;
    } else if (facts.running_candidate && stage == COMPANION_JOINT_OTA_ROLLBACK) {
        peer_slot = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                             running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0
                                                 ? ESP_PARTITION_SUBTYPE_APP_OTA_1
                                                 : ESP_PARTITION_SUBTYPE_APP_OTA_0,
                                             NULL);
        peer_slot_candidate = false;
        facts.rollback_possible = esp_ota_check_rollback_is_possible();
    }
    if (peer_slot != NULL) {
        const companion_cota_image_t *s3_image = &admission.manifest.images[1];
        const uint32_t expected_bytes = peer_slot_candidate ? s3_image->bytes : 0U;
        const uint8_t *expected_hash =
            peer_slot_candidate ? s3_image->sha256 : admission.source_sha256[1];
        const bool cache_match =
            peer_slot_cache.valid && peer_slot_cache.candidate == peer_slot_candidate &&
            peer_slot_cache.transaction_id == admission.transaction_id &&
            peer_slot_cache.address == peer_slot->address &&
            peer_slot_cache.expected_bytes == expected_bytes &&
            memcmp(peer_slot_cache.manifest_sha256, admission.manifest.manifest_sha256, 32U) == 0 &&
            memcmp(peer_slot_cache.expected_hash, expected_hash, 32U) == 0;
        bool verified = false;
        if (cache_match) {
            /* Re-verify live partition header and OTA state on every poll while
             * avoiding repeated ~1.5 s full-flash RSA+SHA256 scans of the
             * immutable non-running slot that would starve U5 UART health. */
            esp_app_desc_t description;
            esp_ota_img_states_t state;
            verified =
                peer_slot->type == ESP_PARTITION_TYPE_APP &&
                peer_slot->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
                peer_slot->subtype <= ESP_PARTITION_SUBTYPE_APP_OTA_1 &&
                esp_ota_get_partition_description(peer_slot, &description) == ESP_OK &&
                esp_ota_get_state_partition(peer_slot, &state) == ESP_OK &&
                memchr(description.version, '\0', sizeof(description.version)) != NULL &&
                description.secure_version == (peer_slot_candidate ? s3_image->security_counter
                                                                   : admission.source_counter[1]) &&
                strcmp(description.version,
                       peer_slot_candidate ? s3_image->to_version : s3_image->from_version) == 0 &&
                (peer_slot_candidate
                     ? (state == ESP_OTA_IMG_NEW || state == ESP_OTA_IMG_PENDING_VERIFY)
                     : state == ESP_OTA_IMG_VALID);
            if (!verified) {
                peer_slot_cache.valid = false;
            }
        } else {
            if (cota_session_owner_ready) {
                const companion_s3_cota_session_state_t session_state =
                    companion_s3_cota_session_owner_state(&cota_session_owner);
                if (session_state == COMPANION_S3_COTA_SESSION_WAIT_RESPONSE ||
                    session_state == COMPANION_S3_COTA_SESSION_WAIT_OPERATION ||
                    session_state == COMPANION_S3_COTA_SESSION_RESPONSE_READY) {
                    return;
                }
            }
            verified = cota_trial_partition_matches(peer_slot, &admission, peer_slot_candidate);
            if (verified) {
                peer_slot_cache.valid = true;
                peer_slot_cache.candidate = peer_slot_candidate;
                peer_slot_cache.transaction_id = admission.transaction_id;
                peer_slot_cache.address = peer_slot->address;
                peer_slot_cache.expected_bytes = expected_bytes;
                memcpy(peer_slot_cache.manifest_sha256, admission.manifest.manifest_sha256, 32U);
                memcpy(peer_slot_cache.expected_hash, expected_hash, 32U);
            }
        }
        if (peer_slot_candidate) {
            facts.selected_candidate_verified = verified;
        } else {
            facts.rollback_source_verified = verified;
        }
    }
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    polled = true;
    last_poll_ms = now_ms;
    companion_s3_cota_u5_health_t peer_health = {0};
    bool peer_healthy = false;
    facts.peer_source_verified = cota_u5_source_health_fresh(now_ms, &peer_health);
    if (stage == COMPANION_JOINT_OTA_ROLLBACK) {
        facts.peer_source_verified = facts.peer_source_verified &&
                                     companion_s3_cota_u5_rollback_owner_source_allowed(
                                         &cota_u5_rollback_owner, cota_u5_snapshot_owner.sequence,
                                         cota_u5_health_owner.sequence);
        facts.peer_candidate_verified = cota_u5_candidate_health_fresh(now_ms, &peer_health);
    }
    (void)cota_u5_health_facts(now_ms, &facts.stable_power, &facts.u5_safe, &peer_healthy);
    facts.peer_healthy = peer_healthy;
    facts.link_healthy = (facts.peer_source_verified || facts.peer_candidate_verified) &&
                         (peer_health.healthy_mask & COMPANION_S3_COTA_U5_HEALTH_LINK_MASK) != 0U;
    (void)s3_ota_target_read_facts(NULL, &deployment);
    facts.security_verified =
        deployment.secure_boot_facts_verified && deployment.flash_encryption_facts_verified;
    facts.physical_binding_verified = deployment.physical_binding_released;
    facts.local_healthy = cota_local_healthy(now_ms);
    facts.admission_revalidated = cota_admission_revalidated;
    facts.baseline_bound = true;
    facts.decision_checked = true;
    facts.decision_present = decision.present;
    facts.now_ms = now_ms;
    const companion_s3_cota_trial_action_t action =
        companion_s3_cota_trial_runtime_poll(&cota_trial_runtime, &joint_ota, &facts);
    if (action == COMPANION_S3_COTA_TRIAL_ROLLBACK_PEER) {
        companion_s3_cota_u5_trial_identity_t rollback_identity = {
            .image_bytes = admission.manifest.images[0].bytes,
            .security_counter = admission.manifest.images[0].security_counter,
        };
        memcpy(rollback_identity.manifest_sha256, admission.manifest.manifest_sha256, 32U);
        memcpy(rollback_identity.admission_sha256, cota_admission_binding, 32U);
        memcpy(rollback_identity.image_sha256, admission.manifest.images[0].sha256, 32U);
        (void)companion_s3_cota_u5_rollback_owner_start(
            &cota_u5_rollback_owner, admission.transaction_id, &rollback_identity, now_ms);
        return;
    }
    if (action == COMPANION_S3_COTA_TRIAL_RESTART_SELECTED) {
        /* Stage and source health requirements were durably read back before
         * boot selection. No intended reset is persisted as a measured boot. */
        companion_s3_cota_trial_runtime_mark_attempted(&cota_trial_runtime);
        ESP_LOGI(TAG, "COTA restarting into exact selected S3 candidate transaction=%lu",
                 (unsigned long)joint_ota.record.transaction_id);
        esp_restart();
        return;
    }
    if (action == COMPANION_S3_COTA_TRIAL_ROLLBACK_LOCAL) {
        companion_s3_cota_trial_runtime_mark_attempted(&cota_trial_runtime);
        ESP_LOGW(TAG, "COTA rolling back local candidate with exact healthy source U5");
        const esp_err_t result = esp_ota_mark_app_invalid_rollback_and_reboot();
        ESP_LOGE(TAG, "COTA rollback returned status=%d; no repeated actuation", (int)result);
        return;
    }
    if (action != COMPANION_S3_COTA_TRIAL_RECORD_BOOT &&
        action != COMPANION_S3_COTA_TRIAL_RECORD_FAILURE &&
        action != COMPANION_S3_COTA_TRIAL_OLD_PAIR_READY) {
        return;
    }
    if (!cota_joint_storage_ready()) {
        return;
    }
    event = (companion_joint_ota_event_t){
        .transaction_id = joint_ota.record.transaction_id,
        .sequence = joint_ota.record.sequence + 1U,
        .now_ms = now_ms,
        .kind = action == COMPANION_S3_COTA_TRIAL_RECORD_BOOT
                    ? COMPANION_JOINT_OTA_S3_BOOT
                    : (action == COMPANION_S3_COTA_TRIAL_RECORD_FAILURE
                           ? COMPANION_JOINT_OTA_FAIL
                           : COMPANION_JOINT_OTA_OLD_PAIR_READY),
        .old_pair_verified = facts.running_source && facts.peer_source_verified,
        .s3_healthy = facts.local_healthy,
        .u5_healthy = facts.peer_healthy,
        .link_healthy = facts.link_healthy,
        .stable_power = facts.stable_power,
        .u5_safe = facts.u5_safe,
    };
    joint_ota_write_window = true;
    const bool recorded = companion_joint_ota_step(&joint_ota, &event);
    joint_ota_write_window = false;
    if (!recorded) {
        ESP_LOGW(TAG, "COTA measured boot/failure/recovery record rejected; restricted state");
    }
}

static bool cota_decision_authorize_write(void *context,
                                          const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                                          const companion_s3_cota_decision_snapshot_t *current) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_decision_facts_t facts;
    uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    (void)context;
    if (!cota_decision_write_window || !cota_admission_ready ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        !cota_admission_body_from_record(&admission, expected) ||
        !cota_admission_binding_matches(&admission, cota_admission_binding) ||
        !cota_decision_target_facts(&facts)) {
        return false;
    }
    return companion_s3_cota_decision_authorized(&joint_ota, expected, body, current, &facts);
}

static bool cota_decision_write_allowed(void *context) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_decision_snapshot_t empty = {0};
    uint8_t expected[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    if (!cota_decision_write_window || !cota_admission_ready ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        !cota_admission_body_from_record(&admission, expected)) {
        return false;
    }
    return cota_decision_authorize_write(context, expected, &empty);
}

static bool cota_open_decision_owner(void) {
    companion_s3_cota_decision_snapshot_t snapshot;
    if (cota_decision_nvs_ready) {
        return true;
    }
    cota_decision_nvs_ready = companion_s3_cota_decision_nvs_open(
        &cota_decision_nvs, cota_decision_authorize_write, cota_decision_write_allowed, NULL);
    if (!cota_decision_nvs_ready) {
        ESP_LOGW(TAG, "COTA decision NVS unavailable; confirmation remains closed");
    } else if (!companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend,
                                                        &snapshot)) {
        companion_s3_cota_decision_nvs_close(&cota_decision_nvs);
        cota_decision_nvs_ready = false;
        ESP_LOGW(TAG, "COTA decision journal readback unavailable; confirmation remains closed");
    } else {
        cota_decision_journal_empty = !snapshot.present;
    }
    return cota_decision_nvs_ready;
}

static void cota_pair_finalization_try_sample(uint32_t now_ms);

static void cota_health_try_sample(uint32_t now_ms) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_decision_facts_t facts = {.now_ms = now_ms};
    companion_joint_ota_event_t event;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    bool has_body;
    if (!joint_ota.initialized ||
        (joint_ota.record.stage != COMPANION_JOINT_OTA_HEALTH &&
         joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM &&
         joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY) ||
        (cota_health_sample_started && now_ms - cota_health_last_sample_ms < 1000U) ||
        !cota_joint_storage_ready()) {
        return;
    }
    /* Immediately after DECIDE ACK invalidates the prior pre-DECIDE snapshot,
     * give the in-flight post-DECIDE SNAPSHOT a short bounded turn instead of
     * prematurely clearing joint_ota.health_active during that ~100 ms RTT. */
    if (joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM && cota_u5_decision_owner_ready &&
        cota_u5_decision_owner.acknowledged && !cota_u5_decision_peer_logged &&
        !cota_u5_snapshot_owner.valid &&
        (uint32_t)(now_ms - cota_u5_decision_owner.acknowledged_at_ms) < 500U) {
        return;
    }
    cota_health_sample_started = true;
    cota_health_last_sample_ms = now_ms;
    if (joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY) {
        companion_s3_cota_u5_snapshot_expected_t expected;
        if (cota_u5_snapshot_expected(&expected) &&
            expected.phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED) {
            cota_pair_finalization_try_sample(now_ms);
            return;
        }
    }
    has_body = cota_admission_ready &&
               companion_cota_admission_status(&cota_admission, &admission) &&
               cota_admission_body_from_record(&admission, body);
    (void)cota_decision_target_facts(&facts);
    if (!companion_s3_cota_health_sample_event(&joint_ota, has_body ? body : NULL, &facts,
                                               &event)) {
        return;
    }
    /* Only the transition at the end of the health window persists a record. */
    joint_ota_write_window = true;
    const bool recorded = companion_joint_ota_step(&joint_ota, &event);
    joint_ota_write_window = false;
    if (!recorded) {
        ESP_LOGW(TAG, "COTA joint health sample rejected; confirmation remains closed");
    }
}

static void cota_decision_try_commit(void) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_decision_facts_t facts;
    companion_s3_cota_decision_snapshot_t current;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    bool saved;
    if (cota_decision_nvs_ready && joint_ota.initialized && cota_admission_revalidated &&
        joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY &&
        companion_cota_admission_status(&cota_admission, &admission) &&
        admission.transaction_id == joint_ota.record.transaction_id &&
        cota_admission_body_from_record(&admission, body) && !cota_decision_nvs.journal.faulted &&
        companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend, &current) &&
        current.present &&
        companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest)) {
        cota_decision_committed_transaction = admission.transaction_id;
        memcpy(cota_decision_committed_digest, digest, sizeof(digest));
        return;
    }
    if (!cota_decision_nvs_ready || !joint_ota.initialized ||
        cota_decision_committed_transaction == joint_ota.record.transaction_id ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM || !cota_admission_revalidated ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        !cota_admission_body_from_record(&admission, body) || cota_decision_nvs.journal.faulted ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend, &current)) {
        return;
    }
    cota_decision_journal_empty = !current.present;
    if (current.present) {
        /* An uncertain local write may leave an exact durable decision.
         * Reconcile its bytes before any new write or U5 request. Reset from
         * CONFIRM remains restricted by the coordinator's recovery state. */
        if (companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest)) {
            cota_decision_committed_transaction = admission.transaction_id;
            memcpy(cota_decision_committed_digest, digest, sizeof(digest));
        }
        return;
    }
    if (!cota_decision_target_facts(&facts) ||
        !companion_s3_cota_decision_authorized(&joint_ota, body, body, &current, &facts)) {
        return;
    }
    cota_decision_write_window = true;
    cota_decision_journal_empty = false;
    saved = companion_s3_cota_decision_nvs_save(&cota_decision_nvs, body);
    cota_decision_write_window = false;
    if (saved && companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest)) {
        cota_decision_committed_transaction = admission.transaction_id;
        memcpy(cota_decision_committed_digest, digest, sizeof(digest));
        ESP_LOGI(TAG, "COTA exact joint decision durably stored transaction=%lu",
                 (unsigned long)admission.transaction_id);
    } else {
        ESP_LOGW(TAG, "COTA decision persist failed transaction=%lu saved=%u faulted=%u",
                 (unsigned long)admission.transaction_id, (unsigned)saved,
                 (unsigned)cota_decision_nvs.journal.faulted);
    }
}

static void cota_u5_decision_try_exchange(uint32_t now_ms) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_decision_snapshot_t current;
    companion_s3_cota_decision_facts_t facts;
    companion_s3_cota_u5_snapshot_expected_t expected;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[COMPANION_S3_COTA_U5_DECISION_ID_BYTES];
    const bool recovery = joint_ota.record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY;
    if (!cota_u5_decision_owner_ready || !joint_ota.initialized || joint_ota.faulted ||
        (joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM && !recovery) ||
        cota_decision_committed_transaction != joint_ota.record.transaction_id) {
        if (cota_u5_decision_owner.pending) {
            companion_s3_cota_session_owner_invalidate(&cota_session_owner);
        }
        companion_s3_cota_u5_decision_owner_invalidate(&cota_u5_decision_owner);
        cota_u5_decision_peer_logged = false;
        cota_u5_decision_exchange_attempted = false;
        return;
    }
    if (recovery && cota_u5_snapshot_expected(&expected) &&
        expected.phase == COMPANION_S3_COTA_U5_EXPECT_CONFIRMED) {
        companion_s3_cota_snapshot_t snapshot;
        if (cota_u5_snapshot_fresh(now_ms, &snapshot, NULL) &&
            (snapshot.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U &&
            memcmp(snapshot.durable_decision_sha256, expected.decision_sha256, 32U) == 0) {
            cota_u5_decision_peer_logged = true;
        }
        return;
    }
    if (cota_u5_decision_owner.pending) {
        if (!companion_s3_cota_u5_decision_owner_poll(&cota_u5_decision_owner, now_ms)) {
            ESP_LOGW(TAG, "COTA U5 DECIDE response invalid; session requires reconciliation");
            cota_u5_decision_peer_logged = false;
            return;
        }
        if (cota_u5_decision_owner.acknowledged) {
            /* A prior SNAPSHOT cannot prove a decision written after DECIDE. */
            companion_s3_cota_u5_snapshot_owner_invalidate(&cota_u5_snapshot_owner);
            ESP_LOGI(TAG, "COTA U5 DECIDE digest response matched; durable SNAPSHOT pending");
        }
        return;
    }
    if (cota_u5_decision_owner.acknowledged &&
        (cota_u5_decision_peer_logged || !cota_u5_snapshot_owner.valid)) {
        return;
    }
    if (!cota_u5_decision_owner.acknowledged &&
        (companion_s3_cota_session_owner_state(&cota_session_owner) !=
             COMPANION_S3_COTA_SESSION_ESTABLISHED ||
         (cota_u5_decision_owner.requested &&
          (uint32_t)(now_ms - cota_u5_decision_owner.requested_at_ms) <
              COMPANION_S3_COTA_U5_DECISION_RETRY_MS))) {
        return;
    }
    if (!cota_u5_decision_owner.acknowledged) {
        if (cota_u5_decision_exchange_attempted &&
            (uint32_t)(now_ms - cota_u5_decision_exchange_last_attempt_ms) <
                COMPANION_S3_COTA_U5_DECISION_RETRY_MS) {
            return;
        }
        cota_u5_decision_exchange_attempted = true;
        cota_u5_decision_exchange_last_attempt_ms = now_ms;
    }
    if (!cota_admission_revalidated || !cota_decision_nvs_ready ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.transaction_id != joint_ota.record.transaction_id ||
        !cota_admission_body_from_record(&admission, body) ||
        !companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest) ||
        memcmp(digest, cota_decision_committed_digest, sizeof(digest)) != 0) {
        companion_s3_cota_u5_decision_owner_invalidate(&cota_u5_decision_owner);
        return;
    }
    if (companion_s3_cota_u5_decision_owner_response_verified(&cota_u5_decision_owner, body,
                                                              digest)) {
        if (!cota_u5_decision_peer_logged && cota_u5_snapshot_expected(&expected) &&
            companion_s3_cota_u5_decision_owner_peer_proven(&cota_u5_decision_owner, body, digest,
                                                            &cota_u5_snapshot_owner, &expected,
                                                            now_ms)) {
            cota_u5_decision_peer_logged = true;
            ESP_LOGI(TAG, "COTA U5 durable DECIDE SNAPSHOT verified transaction=%lu",
                     (unsigned long)admission.transaction_id);
        }
        return;
    }
    if (cota_u5_decision_owner.acknowledged) {
        companion_s3_cota_u5_decision_owner_invalidate(&cota_u5_decision_owner);
        return;
    }
    if (!companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend, &current) ||
        !current.present || !cota_decision_target_facts(&facts) ||
        !companion_s3_cota_decision_authorized(&joint_ota, body, body, &current, &facts)) {
        return;
    }
    (void)companion_s3_cota_u5_decision_owner_start(&cota_u5_decision_owner, body, digest, now_ms);
}

static void cota_s3_confirm_try_mark_valid(void) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_floor_snapshot_t floor_snapshot;
    companion_s3_cota_decision_snapshot_t current;
    companion_s3_cota_decision_facts_t facts;
    companion_s3_cota_u5_snapshot_expected_t expected;
    const esp_partition_t *running;
    const esp_partition_t *boot;
    esp_app_desc_t description;
    esp_ota_img_states_t ota_state;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    uint8_t image_hash[32];
    bool peer_decision_proven;
    companion_joint_ota_event_t confirmed_event;
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);

    if (!joint_ota.initialized || joint_ota.faulted ||
        (joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM &&
         joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY) ||
        !cota_admission_revalidated ||
        cota_s3_confirmation_attempted_transaction == joint_ota.record.transaction_id ||
        !cota_u5_decision_peer_logged ||
        (cota_s3_confirmation_last_check_transaction == joint_ota.record.transaction_id &&
         (uint32_t)(now_ms - cota_s3_confirmation_last_check_ms) < 1000U) ||
        !joint_ota_nvs_ready || joint_ota_nvs.journal.faulted || !cota_file_store_ready ||
        !sd_storage_backend.mounted || !cota_decision_nvs_ready || !cota_u5_decision_owner_ready ||
        !cota_u5_snapshot_owner_ready || cota_u5_snapshot_owner.pending ||
        cota_u5_health_owner.pending ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        cota_decision_committed_transaction != joint_ota.record.transaction_id) {
        return;
    }
    cota_s3_confirmation_last_check_transaction = joint_ota.record.transaction_id;
    cota_s3_confirmation_last_check_ms = now_ms;
    if (!companion_cota_admission_status(&cota_admission, &admission) ||
        admission.transaction_id != joint_ota.record.transaction_id || !cota_floor_ready ||
        !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor_snapshot) ||
        floor_snapshot.record.floor != admission.rollback_floor[1] ||
        !cota_admission_body_from_record(&admission, body) ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend, &current) ||
        !companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest) ||
        memcmp(digest, cota_decision_committed_digest, sizeof(digest)) != 0 ||
        !cota_u5_snapshot_expected(&expected) ||
        expected.phase != COMPANION_S3_COTA_U5_EXPECT_CANDIDATE ||
        !cota_local_candidate_matches(now_ms)) {
        return;
    }
    running = esp_ota_get_running_partition();
    boot = esp_ota_get_boot_partition();
    if (running == NULL || boot == NULL || running->address != boot->address ||
        running->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
        running->subtype > ESP_PARTITION_SUBTYPE_APP_OTA_1 ||
        esp_ota_get_state_partition(running, &ota_state) != ESP_OK ||
        ota_state != ESP_OTA_IMG_PENDING_VERIFY ||
        esp_ota_get_partition_description(running, &description) != ESP_OK ||
        description.secure_version != admission.manifest.images[1].security_counter ||
        memchr(description.version, '\0', sizeof(description.version)) == NULL ||
        strcmp(description.version, admission.manifest.images[1].to_version) != 0) {
        return;
    }
    if (!cota_decision_target_facts(&facts)) {
        return;
    }
    peer_decision_proven = companion_s3_cota_u5_decision_owner_peer_proven(
        &cota_u5_decision_owner, body, digest, &cota_u5_snapshot_owner, &expected, facts.now_ms);
    if (!peer_decision_proven || !companion_s3_cota_local_confirmation_authorized(
                                     &joint_ota, body, &current, &facts, peer_decision_proven)) {
        return;
    }

    /* ESP-IDF boot metadata is an irreversible joint-commit boundary. Never
     * retry an uncertain write within this boot; restart enters restricted
     * CONFIRM_RECOVERY for exact pair and floor reconciliation. */
    cota_s3_confirmation_attempted_transaction = admission.transaction_id;
    const esp_err_t marked = esp_ota_mark_app_valid_cancel_rollback();
    cota_local_snapshot_cached = false;
    if (marked != ESP_OK || esp_ota_get_state_partition(running, &ota_state) != ESP_OK ||
        ota_state != ESP_OTA_IMG_VALID || !companion_s3_cota_measure_running_image() ||
        !companion_s3_cota_partition_identity(running, admission.manifest.images[1].bytes,
                                              image_hash, NULL) ||
        memcmp(image_hash, admission.manifest.images[1].sha256, sizeof(image_hash)) != 0) {
        ESP_LOGE(TAG, "COTA S3 confirmation result uncertain; restricted recovery required");
        return;
    }
    /* Use the pre-commit facts.now_ms already authorized above; the ~1.5 s
     * post-commit running-image re-measurement must not expire the health gap
     * check after esp_ota_mark_app_valid_cancel_rollback() has already run. */
    confirmed_event = (companion_joint_ota_event_t){
        .transaction_id = joint_ota.record.transaction_id,
        .sequence = joint_ota.record.sequence + 1U,
        .now_ms = facts.now_ms,
        .kind = COMPANION_JOINT_OTA_S3_CONFIRMED,
        .s3_confirmed = true,
        .exact_decision = true,
    };
    joint_ota_write_window = true;
    const bool coordinator_recorded = companion_joint_ota_step(&joint_ota, &confirmed_event);
    joint_ota_write_window = false;
    if (!coordinator_recorded) {
        ESP_LOGE(TAG, "COTA S3 confirmation is measured but coordinator readback failed");
        return;
    }
    ESP_LOGI(TAG, "COTA S3 image confirmed transaction=%lu; U5/floors still pending",
             (unsigned long)admission.transaction_id);
}

typedef struct {
    const companion_joint_ota_t *coordinator;
    const uint8_t *decision_body;
    const uint8_t *decision_sha256;
    const companion_s3_cota_pair_finalization_facts_t *facts;
} cota_pair_floor_authorize_context_t;

static bool cota_pair_floor_authorize(void *context,
                                      const companion_s3_cota_floor_record_t *current,
                                      const companion_s3_cota_floor_record_t *next) {
    const cota_pair_floor_authorize_context_t *authorization = context;
    return authorization != NULL &&
           companion_s3_cota_pair_finalization_floor_authorized(
               authorization->coordinator, authorization->decision_body,
               authorization->decision_sha256, authorization->facts, current, next);
}

static bool cota_pair_finalization_read_facts(
    uint32_t now_ms, const companion_cota_admission_record_t *admission,
    const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES], const uint8_t digest[32],
    companion_s3_cota_pair_finalization_facts_t *facts) {
    companion_s3_cota_u5_snapshot_expected_t snapshot_expected;
    companion_s3_cota_u5_health_expected_t health_expected;
    companion_s3_cota_snapshot_t u5_snapshot, local_snapshot;
    companion_s3_cota_u5_health_t u5_health;
    companion_s3_cota_floor_snapshot_t floor_snapshot;
    companion_s3_cota_decision_snapshot_t decision_state;
    companion_s3_ota_target_facts_t deployment = {0};
    const esp_partition_t *running;
    const esp_partition_t *boot;
    esp_app_desc_t description;
    esp_ota_img_states_t ota_state;
    uint8_t image_hash[32];
    uint8_t local_body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t local_digest[32];
    uint32_t snapshot_received_ms = 0U;
    uint32_t health_received_ms = 0U;

    if (admission == NULL || body == NULL || digest == NULL || facts == NULL ||
        joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY ||
        admission->transaction_id != joint_ota.record.transaction_id ||
        !cota_admission_body_from_record(admission, local_body) ||
        memcmp(local_body, body, sizeof(local_body)) != 0 ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend,
                                                 &decision_state) ||
        !decision_state.present ||
        !companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, local_digest) ||
        memcmp(local_digest, digest, sizeof(local_digest)) != 0 ||
        !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor_snapshot) ||
        !cota_u5_snapshot_expected(&snapshot_expected) ||
        snapshot_expected.phase != COMPANION_S3_COTA_U5_EXPECT_CONFIRMED ||
        !companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &snapshot_expected,
                                                   now_ms, &u5_snapshot, &snapshot_received_ms) ||
        !cota_u5_health_expected(&health_expected) ||
        health_expected.phase != COMPANION_S3_COTA_U5_EXPECT_CONFIRMED ||
        !companion_s3_cota_u5_health_owner_fresh(&cota_u5_health_owner, &health_expected, now_ms,
                                                 &u5_health, &health_received_ms) ||
        !companion_s3_cota_u5_health_matches_snapshot(&health_expected, &u5_health, &u5_snapshot)) {
        return false;
    }

    running = esp_ota_get_running_partition();
    boot = esp_ota_get_boot_partition();
    if (running == NULL || boot == NULL || running->address != boot->address ||
        esp_ota_get_state_partition(running, &ota_state) != ESP_OK ||
        ota_state != ESP_OTA_IMG_VALID ||
        esp_ota_get_partition_description(running, &description) != ESP_OK ||
        !companion_s3_cota_partition_identity(running, admission->manifest.images[1].bytes,
                                              image_hash, NULL) ||
        description.secure_version != admission->manifest.images[1].security_counter ||
        memchr(description.version, '\0', sizeof(description.version)) == NULL ||
        strcmp(description.version, admission->manifest.images[1].to_version) != 0 ||
        memcmp(image_hash, admission->manifest.images[1].sha256, sizeof(image_hash)) != 0 ||
        !cota_snapshot_produce(NULL, &local_snapshot) ||
        !companion_s3_cota_snapshot_validate(&local_snapshot) || local_snapshot.candidate_running ||
        (local_snapshot.flags & (COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                 COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT)) !=
            (COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
             COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) ||
        local_snapshot.active_transaction != admission->transaction_id ||
        local_snapshot.security_counter != admission->manifest.images[1].security_counter ||
        local_snapshot.rollback_floor != floor_snapshot.record.floor ||
        memcmp(local_snapshot.image_sha256, admission->manifest.images[1].sha256, 32U) != 0 ||
        memcmp(local_snapshot.durable_decision_sha256, digest, 32U) != 0) {
        return false;
    }

    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &snapshot_expected,
                                                   now_ms, &u5_snapshot, &snapshot_received_ms) ||
        !companion_s3_cota_u5_health_owner_fresh(&cota_u5_health_owner, &health_expected, now_ms,
                                                 &u5_health, &health_received_ms) ||
        !companion_s3_cota_u5_health_matches_snapshot(&health_expected, &u5_health, &u5_snapshot)) {
        return false;
    }

    (void)s3_ota_target_read_facts(NULL, &deployment);
    *facts = (companion_s3_cota_pair_finalization_facts_t){
        .now_ms = now_ms,
        .snapshot_received_ms = snapshot_received_ms,
        .health_received_ms = health_received_ms,
        .s3_observed_ms = (uint32_t)local_snapshot.observed_timestamp_ms,
        .s3_floor = floor_snapshot.record.floor,
        .s3_counter = description.secure_version,
        .trust_epoch = admission->policy_epoch,
        .decision_readback_verified = true,
        .snapshot_owner_verified = true,
        .s3_confirmed = true,
        .s3_healthy = cota_local_healthy(now_ms),
        .physical_binding_verified = deployment.physical_binding_released,
        .security_facts_verified =
            deployment.secure_boot_facts_verified && deployment.flash_encryption_facts_verified,
        .u5_snapshot = u5_snapshot,
        .u5_health = u5_health,
    };
    bool u5_healthy = false;
    if (!companion_s3_cota_u5_health_write_permissions(&u5_health, &facts->stable_power,
                                                       &facts->u5_safe, &u5_healthy) ||
        !u5_healthy) {
        return false;
    }
    memcpy(facts->s3_image_sha256, image_hash, sizeof(facts->s3_image_sha256));
    return true;
}

static bool cota_pair_floor_advance(uint32_t now_ms) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_pair_finalization_facts_t facts;
    companion_s3_cota_floor_snapshot_t current, advanced;
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    if (!cota_admission_revalidated || !cota_decision_nvs_ready || !cota_floor_ready ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        !cota_admission_body_from_record(&admission, body) ||
        !companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest) ||
        !cota_pair_finalization_read_facts(now_ms, &admission, body, digest, &facts) ||
        !companion_s3_cota_pair_finalization_proven(&joint_ota, body, digest, &facts, false) ||
        !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &current)) {
        return false;
    }
    const cota_pair_floor_authorize_context_t authorization = {
        .coordinator = &joint_ota,
        .decision_body = body,
        .decision_sha256 = digest,
        .facts = &facts,
    };
    if (!companion_s3_cota_floor_nvs_advance(
            &cota_floor_nvs, admission.rollback_floor[1],
            admission.manifest.images[1].security_counter, admission.transaction_id, digest,
            cota_pair_floor_authorize, (void *)&authorization, &advanced)) {
        return false;
    }
    cota_local_snapshot_cached = false;
    return companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &current) &&
           current.record.floor == advanced.record.floor &&
           current.record.transaction_id == admission.transaction_id &&
           memcmp(current.record.decision_sha256, digest, sizeof(digest)) == 0;
}

static void cota_pair_finalization_try_sample(uint32_t now_ms) {
    companion_cota_admission_record_t admission;
    companion_s3_cota_pair_finalization_facts_t facts;
    companion_joint_ota_event_t event = {
        .transaction_id = joint_ota.record.transaction_id,
        .sequence = joint_ota.record.sequence + 1U,
        .now_ms = now_ms,
        .kind = COMPANION_JOINT_OTA_HEALTH_SAMPLE,
    };
    uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t digest[32];
    bool proven = cota_admission_revalidated &&
                  companion_cota_admission_status(&cota_admission, &admission) &&
                  cota_admission_body_from_record(&admission, body) &&
                  companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs, body, digest) &&
                  cota_pair_finalization_read_facts(now_ms, &admission, body, digest, &facts);

    if (proven && facts.s3_floor == admission.rollback_floor[1] &&
        companion_s3_cota_pair_finalization_proven(&joint_ota, body, digest, &facts, false)) {
        (void)cota_pair_floor_advance(now_ms);
        now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        event.now_ms = now_ms;
        proven = cota_pair_finalization_read_facts(now_ms, &admission, body, digest, &facts);
    }
    if (proven) {
        proven =
            companion_s3_cota_pair_finalization_event(&joint_ota, body, digest, &facts, &event);
    }
    if (!proven) {
        event.new_pair_verified = false;
    }
    if (!companion_joint_ota_step(&joint_ota, &event)) {
        ESP_LOGW(TAG,
                 "COTA paired finalization sample rejected; restricted recovery remains active");
        return;
    }
    if (!proven || !joint_ota.health_active ||
        now_ms - joint_ota.healthy_since_ms < COMPANION_JOINT_OTA_HEALTH_MS ||
        joint_ota.record.sequence == UINT32_MAX) {
        return;
    }

    event.transaction_id = joint_ota.record.transaction_id;
    event.sequence = joint_ota.record.sequence + 1U;
    event.kind = COMPANION_JOINT_OTA_FINALIZE_ACK;
    joint_ota_write_window = true;
    const bool finalized = companion_joint_ota_step(&joint_ota, &event);
    joint_ota_write_window = false;
    if (finalized) {
        cota_local_snapshot_cached = false;
        ESP_LOGI(TAG, "COTA paired confirmation and protected floors reconciled");
    }
}

static bool open_joint_ota_owner(void) {
    if (joint_ota_nvs_ready) {
        return cota_open_decision_owner();
    }
    if (!companion_joint_ota_nvs_open(&joint_ota_nvs, joint_ota_write_allowed, NULL,
                                      &joint_ota_snapshot)) {
        ESP_LOGW(TAG, "joint OTA NVS journal unavailable; coordinator remains in recovery");
        return false;
    }
    joint_ota_nvs_ready = true;
    joint_ota_snapshot_restored = !joint_ota_snapshot.present;
    ESP_LOGI(TAG, "COTA joint journal present=%u transaction=%lu stage=%u sequence=%lu",
             (unsigned)joint_ota_snapshot.present,
             (unsigned long)joint_ota_snapshot.record.transaction_id,
             (unsigned)joint_ota_snapshot.record.stage,
             (unsigned long)joint_ota_snapshot.record.sequence);
    if (!companion_s3_ota_target_backend_init(&s3_ota_backend,
                                              &(const companion_s3_ota_target_facts_t){
                                                  .physical_binding_released = false,
                                                  .secure_boot_facts_verified = false,
                                                  .flash_encryption_facts_verified = false,
                                              },
                                              s3_ota_target_gate, s3_ota_target_read_facts, NULL)) {
        ESP_LOGW(TAG, "S3 OTA target backend unavailable; staging remains closed");
    } else {
        s3_ota_backend_ready = true;
    }
    return cota_open_decision_owner();
}

static bool restore_joint_ota_owner(void) {
    companion_cota_admission_record_t admission;
    bool restored;

    if (!joint_ota_nvs_ready || joint_ota_snapshot_restored || !cota_admission_revalidated) {
        return false;
    }
    if (!joint_ota_snapshot.present) {
        joint_ota_snapshot_restored = true;
        return false;
    }
    if (!cota_u5_durable_state_matches_journal()) {
        return false;
    }
    joint_ota_snapshot_restored = true;
    if (!companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        admission.transaction_id != joint_ota_snapshot.record.transaction_id ||
        memcmp(admission.manifest.manifest_sha256, joint_ota_snapshot.record.manifest_sha256,
               sizeof(admission.manifest.manifest_sha256)) != 0) {
        ESP_LOGW(TAG,
                 "joint OTA journal does not match the revalidated admission; recovery required");
        return false;
    }
    joint_ota_write_window = true;
    restored =
        companion_joint_ota_restore(&joint_ota, &joint_ota_snapshot.record,
                                    companion_joint_ota_journal_save, &joint_ota_nvs.journal);
    joint_ota_write_window = false;
    if (!restored) {
        ESP_LOGW(TAG, "joint OTA journal restore failed; maintenance state retained");
        return false;
    }
    ESP_LOGI(TAG, "joint OTA coordinator restored transaction=%lu stage=%u sequence=%lu",
             (unsigned long)joint_ota.record.transaction_id, (unsigned)joint_ota.record.stage,
             (unsigned long)joint_ota.record.sequence);
    return true;
}

static void cota_restore_installed_admission_binding(void) {
    uint8_t active_session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t binding[32];
    companion_cota_admission_record_t admission;
    if (!joint_ota.initialized || joint_ota.faulted || !cota_admission_revalidated ||
        cota_bytes_nonzero(cota_admission_binding, sizeof(cota_admission_binding)) ||
        !cota_u5_durable_state_matches_journal() || !cota_u5_durable_state_session_known ||
        !cota_session_owner.authenticated || cota_session_owner.legacy_session ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, active_session) ||
        memcmp(active_session, cota_u5_durable_state_session, sizeof(active_session)) != 0) {
        return;
    }
    const companion_joint_ota_stage_t stage = joint_ota.record.stage;
    if ((stage < COMPANION_JOINT_OTA_S3_TRIAL || stage > COMPANION_JOINT_OTA_REVERTED) &&
        stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY) {
        return;
    }
    /* Before S3_TRIAL the original INSTALL/ADMIT gates still require the
     * live verified reply. After that durable transition, reconstruct the
     * digest from the same validated admission. Peer operations still check
     * exact image, package and decision against their independent journals. */
    if (companion_cota_admission_status(&cota_admission, &admission) &&
        companion_cota_admission_matches(&cota_admission, &joint_ota) &&
        cota_admission_binding_digest(&admission, binding)) {
        memcpy(cota_admission_binding, binding, sizeof(binding));
        ESP_LOGI(TAG, "COTA durable admission binding restored transaction=%lu",
                 (unsigned long)joint_ota.record.transaction_id);
    }
}

static const char *cota_maintenance_local_refusal(bool trust_context, bool recover_bound) {
    companion_cota_admission_record_t admission;
    companion_joint_ota_journal_snapshot_t journal;
    const uint8_t stack_probe = 0U;
    const esp_partition_t *running;
    esp_app_desc_t description;
    esp_ota_img_states_t state;
    uint32_t floor;
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    /* This is the explicitly compiled USB-board qualification scope. It does
     * not turn deferred battery/actuator measurements into physical facts. U5
     * independently rechecks its own power/safety/idle gate on every CTS1. */
    if (!COMPANION_COTA_USB_BOARD_ONLY || !esp_ptr_internal(&stack_probe)) {
        return "bench-context";
    }
    if (!cota_maintenance_step_observed || now_ms - cota_runtime_step_observed_ms > 2000U) {
        return "runtime-observation";
    }
    if (!companion_s3_target_runtime_maintenance_idle(&target_runtime)) {
        return "runtime-not-idle";
    }
    if (!esp_secure_boot_enabled() || !esp_flash_encryption_enabled() ||
        esp_get_flash_encryption_mode() != ESP_FLASH_ENC_MODE_RELEASE) {
        return "native-security";
    }
    if (!cota_admission_ready || !joint_ota_nvs_ready || !joint_ota_snapshot_restored ||
        joint_ota_snapshot.present || joint_ota.initialized || joint_ota.faulted ||
        joint_ota_nvs.journal.faulted || !cota_decision_nvs_ready || !cota_decision_journal_empty) {
        return "protected-owner-state";
    }
    if (atomic_load(&cota_first_busy) || atomic_load(&cota_install_busy) ||
        cota_install_owner.active || cota_first_request_pending || cota_first_checking ||
        cota_first_persist_attempted || cota_admission.selection_checking ||
        cota_admission.selection_prepared || cota_admission_revalidated ||
        cota_admit_selection_ready) {
        return "transaction-owner-busy";
    }
    if (cota_read_service.state != COMPANION_COTA_READ_EMPTY || !s3_ota_backend_ready ||
        s3_ota_backend.state != COMPANION_S3_OTA_TARGET_IDLE || s3_ota_backend.active) {
        return "ota-io-owner";
    }
    if (!companion_cota_admission_status(&cota_admission, &admission) ||
        (admission.phase != COMPANION_COTA_ADMISSION_EMPTY &&
         !(trust_context && admission.phase == COMPANION_COTA_ADMISSION_ABANDONED) &&
         !(recover_bound && admission.phase == COMPANION_COTA_ADMISSION_BOUND))) {
        return "admission-record";
    }
    if (!companion_joint_ota_journal_load(&joint_ota_nvs.journal.backend, &journal) ||
        journal.present) {
        return "joint-journal";
    }
    if (!cota_first_floor_read(&floor)) {
        return "rollback-floor";
    }
    running = esp_ota_get_running_partition();
    if (running == NULL ||
        (running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
         running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1) ||
        esp_ota_get_partition_description(running, &description) != ESP_OK ||
        esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_VALID ||
        description.secure_version != floor || description.version[0] == '\0' ||
        memchr(description.version, '\0', sizeof(description.version)) == NULL ||
        strstr(description.version, "-dirty") != NULL) {
        return "running-image";
    }
    return NULL;
}

static bool cota_maintenance_local_ready(void) {
    return cota_maintenance_local_refusal(false, false) == NULL;
}

static const char *cota_trust_local_refusal(bool recover_bound) {
    if (companion_s3_pair_usb_busy()) {
        return "usb-pair-busy";
    }
    const char *refusal = cota_maintenance_local_refusal(true, recover_bound);
    if (refusal != NULL) {
        return refusal;
    }
    if (!cota_pair_record.ready || !cota_session_owner_ready || !cota_session_owner.authenticated ||
        cota_session_owner.legacy_session) {
        return "peer-session";
    }
    return NULL;
}

static bool cota_trust_orphan_peer_fresh(uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    return cota_trust_durable_refresh && cota_u5_durable_state_session_known &&
           cota_u5_durable_source_idle &&
           cota_u5_durable_reconciliation ==
               COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_EMPTY_MATCH &&
           now_ms - cota_u5_durable_source_observed_ms <= 2000U &&
           cota_session_owner.authenticated && !cota_session_owner.legacy_session &&
           companion_s3_cota_session_owner_get_session(&cota_session_owner, session) &&
           memcmp(session, cota_u5_durable_state_session, sizeof(session)) == 0;
}

static bool cota_trust_abandon_allowed(const companion_cota_admission_record_t *before,
                                       const companion_cota_admission_record_t *after) {
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    const companion_cota_trust_identity_t *identity = &cota_trust_coordinator.identity;
    return cota_trust_abandon_window && atomic_load(&cota_trust_busy) &&
           cota_trust_request_pending && !cota_trust_active &&
           cota_trust_coordinator.state == COMPANION_COTA_TRUST_COORD_PREPARE &&
           !cota_trust_coordinator.pending && before != NULL && after != NULL &&
           before->phase == COMPANION_COTA_ADMISSION_BOUND &&
           after->phase == COMPANION_COTA_ADMISSION_ABANDONED &&
           ((before->policy_epoch == identity->predecessor_epoch &&
             memcmp(before->policy_sha256, identity->predecessor_sha256, 32U) == 0) ||
            (before->policy_epoch == identity->target_epoch &&
             memcmp(before->policy_sha256, identity->target_sha256, 32U) == 0)) &&
           cota_admit_owner_ready && !cota_admit_owner.attempted &&
           (cota_admit_owner.state == COMPANION_S3_COTA_ADMIT_IDLE ||
            cota_admit_owner.state == COMPANION_S3_COTA_ADMIT_RECOVERY) &&
           cota_decision_nvs_ready && cota_decision_journal_empty &&
           !cota_decision_nvs.journal.faulted && !joint_ota.initialized && !joint_ota.faulted &&
           !atomic_load(&cota_first_busy) && !atomic_load(&cota_install_busy) &&
           companion_s3_cota_session_owner_state(&cota_session_owner) ==
               COMPANION_S3_COTA_SESSION_ESTABLISHED &&
           now_ms - cota_trust_request.queued_at_ms <= 30000U &&
           companion_s3_lan_http_server_authorize_session(&cota_trust_request.administrator,
                                                          true) &&
           cota_trust_orphan_peer_fresh(now_ms);
}

/* Return true while the current request owns one read-only proof attempt. */
static bool cota_trust_orphan_wait(uint32_t now_ms, bool *bound) {
    companion_cota_admission_record_t admission;
    *bound = companion_cota_admission_status(&cota_admission, &admission) &&
             admission.phase == COMPANION_COTA_ADMISSION_BOUND;
    if (!*bound || !cota_u5_durable_state_owner_ready) {
        return false;
    }
    if (!cota_trust_durable_refresh) {
        cota_trust_durable_refresh = true;
        cota_u5_durable_source_idle = false;
        cota_u5_durable_state_attempted = false;
        cota_u5_durable_state_retry_at_ms = now_ms;
        cota_u5_durable_state_try_start(now_ms);
    }
    return cota_u5_durable_state_owner.pending;
}

static void cota_trust_log_rejection(bool administrator_current, bool maintenance_ready,
                                     bool coordinator_ready, const char *local_refusal) {
    uint32_t source_floor = 0U;
    esp_app_desc_t description = {0};
    esp_ota_img_states_t image_state = ESP_OTA_IMG_UNDEFINED;
    const esp_partition_t *running = esp_ota_get_running_partition();
    const bool floor_read = cota_first_floor_read(&source_floor);
    const bool descriptor_read =
        running != NULL && esp_ota_get_partition_description(running, &description) == ESP_OK;
    const bool image_state_read =
        running != NULL && esp_ota_get_state_partition(running, &image_state) == ESP_OK;
    ESP_LOGW(
        TAG,
        "COTA Trust refusal admin=%u maintenance=%u coordinator=%u floor_read=%u floor=%lu "
        "descriptor_read=%u counter=%lu image_state_read=%u image_state=%u "
        "local_reason=%s runtime_state=%u runtime_reason=%u runtime_age=%lu",
        (unsigned)administrator_current, (unsigned)maintenance_ready, (unsigned)coordinator_ready,
        (unsigned)floor_read, (unsigned long)source_floor, (unsigned)descriptor_read,
        (unsigned long)description.secure_version, (unsigned)image_state_read,
        (unsigned)image_state, local_refusal != NULL ? local_refusal : "none",
        (unsigned)target_runtime.state, (unsigned)target_runtime.last_reason,
        (unsigned long)((uint32_t)(esp_timer_get_time() / 1000LL) - cota_runtime_step_observed_ms));
}

static bool cota_pair_usb_idle(void *context) {
    (void)context;
    return !atomic_load(&cota_trust_busy) && !cota_u5_snapshot_owner.pending &&
           !cota_u5_health_owner.pending && cota_maintenance_local_ready() &&
           (!cota_session_owner_ready ||
            companion_s3_cota_session_owner_state(&cota_session_owner) ==
                COMPANION_S3_COTA_SESSION_ESTABLISHED ||
            companion_s3_cota_session_owner_state(&cota_session_owner) ==
                COMPANION_S3_COTA_SESSION_RECOVERY ||
            companion_s3_cota_session_owner_state(&cota_session_owner) ==
                COMPANION_S3_COTA_SESSION_IDLE);
}

static void cota_pair_observe_stage(uint32_t stage) {
#if defined(CONFIG_COMPANION_COTA_PAIR_PROVISION) && CONFIG_COMPANION_COTA_PAIR_PROVISION
    static uint32_t previous_stage, next_ms;
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (previous_stage == stage && (int32_t)(now - next_ms) < 0)
        return;
    previous_stage = stage;
    next_ms = now + 500U;
    uint32_t gate = 0U;
#define OBSERVE(bit, predicate)                                                                    \
    do {                                                                                           \
        if (predicate)                                                                             \
            gate |= UINT32_C(1) << (bit);                                                          \
    } while (0)
    const uint8_t stack_probe = 0U;
    OBSERVE(0U, COMPANION_COTA_USB_BOARD_ONLY);
    OBSERVE(1U, esp_ptr_internal(&stack_probe));
    OBSERVE(2U, cota_maintenance_step_observed && now - cota_runtime_step_observed_ms <= 2000U &&
                    companion_s3_target_runtime_maintenance_idle(&target_runtime));
    OBSERVE(3U, cota_admission_ready);
    OBSERVE(4U, joint_ota_nvs_ready);
    OBSERVE(5U, joint_ota_snapshot_restored);
    OBSERVE(6U, !joint_ota_snapshot.present);
    OBSERVE(7U, !joint_ota.initialized && !joint_ota.faulted && !joint_ota_nvs.journal.faulted);
    OBSERVE(8U, cota_decision_nvs_ready && cota_decision_journal_empty);
    OBSERVE(9U, !atomic_load(&cota_first_busy) && !cota_first_request_pending &&
                    !cota_first_checking && !cota_first_persist_attempted);
    OBSERVE(10U, !atomic_load(&cota_install_busy) && !cota_install_owner.active);
    OBSERVE(11U, !cota_admission.selection_checking && !cota_admission.selection_prepared &&
                     !cota_admission_revalidated && !cota_admit_selection_ready);
    OBSERVE(12U, cota_read_service.state == COMPANION_COTA_READ_EMPTY);
    OBSERVE(13U, s3_ota_backend_ready && s3_ota_backend.state == COMPANION_S3_OTA_TARGET_IDLE &&
                     !s3_ota_backend.active);
    OBSERVE(14U, !cota_u5_snapshot_owner.pending && !cota_u5_health_owner.pending);
    OBSERVE(15U, !atomic_load(&cota_trust_busy));
    OBSERVE(16U, u5_uart_ready);
    OBSERVE(17U, !cota_session_owner_ready ||
                     companion_s3_cota_session_owner_state(&cota_session_owner) ==
                         COMPANION_S3_COTA_SESSION_ESTABLISHED ||
                     companion_s3_cota_session_owner_state(&cota_session_owner) ==
                         COMPANION_S3_COTA_SESSION_RECOVERY ||
                     companion_s3_cota_session_owner_state(&cota_session_owner) ==
                         COMPANION_S3_COTA_SESSION_IDLE);
    OBSERVE(18U, cota_maintenance_local_ready());
    OBSERVE(19U, cota_pair_usb_idle(NULL));
    OBSERVE(20U, esp_secure_boot_enabled() && esp_flash_encryption_enabled() &&
                     esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE);
    companion_cota_admission_record_t admission;
    OBSERVE(21U, cota_admission_ready &&
                     companion_cota_admission_status(&cota_admission, &admission) &&
                     admission.phase == COMPANION_COTA_ADMISSION_EMPTY);
    companion_joint_ota_journal_snapshot_t journal;
    OBSERVE(22U, joint_ota_nvs_ready &&
                     companion_joint_ota_journal_load(&joint_ota_nvs.journal.backend, &journal) &&
                     !journal.present);
    uint32_t floor = 0U;
    const bool floor_ready = cota_admission_ready && cota_first_floor_read(&floor);
    OBSERVE(23U, floor_ready);
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_app_desc_t description;
    esp_ota_img_states_t state;
    OBSERVE(24U, floor_ready && running != NULL &&
                     (running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
                      running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) &&
                     esp_ota_get_partition_description(running, &description) == ESP_OK &&
                     esp_ota_get_state_partition(running, &state) == ESP_OK &&
                     state == ESP_OTA_IMG_VALID && description.secure_version == floor &&
                     description.version[0] != '\0' &&
                     memchr(description.version, '\0', sizeof(description.version)) != NULL &&
                     strstr(description.version, "-dirty") == NULL);
    wifi_mode_t mode;
    int8_t power;
    OBSERVE(25U, esp_wifi_get_mode(&mode) == ESP_OK && mode != WIFI_MODE_NULL &&
                     esp_wifi_get_max_tx_power(&power) == ESP_OK);
#undef OBSERVE
    /* Public enum values only: distinguish offline admission from a genuine
     * runtime fault without another diagnostic firmware increment. */
    gate |= ((uint32_t)target_runtime.last_reason & UINT32_C(15)) << 26U;
    gate |= ((uint32_t)target_runtime.state & UINT32_C(3)) << 30U;
    companion_s3_pair_usb_observe(now, stage, gate);
#else
    (void)stage;
#endif
}

static bool cota_trust_coordinator_gate(void *context,
                                        const companion_cota_trust_identity_t *identity,
                                        companion_cota_trust_coordinator_state_t action,
                                        const companion_cota_trust_peer_t *peer) {
    uint8_t session[16], digest[32];
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    (void)context;
    cota_trust_gate_refusal = 0U;
    if (!cota_trust_active || !atomic_load(&cota_trust_busy) ||
        now_ms - cota_trust_request.queued_at_ms > 30000U ||
        identity != &cota_trust_coordinator.identity || peer != &cota_trust_coordinator.peer ||
        action != cota_trust_coordinator.state) {
        cota_trust_gate_refusal = 1U;
        return false;
    }
    if (cota_trust_local_refusal(false) != NULL) {
        cota_trust_gate_refusal = 2U;
        return false;
    }
    if (!companion_s3_lan_http_server_authorize_session(&cota_trust_request.administrator, true)) {
        cota_trust_gate_refusal = 3U;
        return false;
    }
    if (!companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        memcmp(session, cota_trust_coordinator.session, sizeof(session)) != 0) {
        cota_trust_gate_refusal = 4U;
        return false;
    }
    if (cota_trust_request.capsule_bytes != cota_trust_coordinator.capsule_bytes ||
        memcmp(cota_trust_request.capsule, cota_trust_coordinator.capsule,
               cota_trust_request.capsule_bytes) != 0 ||
        mbedtls_sha256(cota_trust_request.capsule, cota_trust_request.capsule_bytes, digest, 0) !=
            0 ||
        memcmp(digest, identity->capsule_sha256, sizeof(digest)) != 0) {
        cota_trust_gate_refusal = 5U;
        return false;
    }
    if (action == COMPANION_COTA_TRUST_COORD_PREPARE) {
        return true; /* Read-only request; no local durable effect. */
    }
    if (!peer->valid || now_ms - peer->received_at_ms > COMPANION_COTA_TRUST_PEER_FRESH_MS) {
        cota_trust_gate_refusal = 6U;
        return false;
    }
    const bool predecessor = peer->epoch == identity->predecessor_epoch &&
                             memcmp(peer->sha256, identity->predecessor_sha256, 32U) == 0;
    const bool target = peer->epoch == identity->target_epoch &&
                        memcmp(peer->sha256, identity->target_sha256, 32U) == 0;
    if (action == COMPANION_COTA_TRUST_COORD_INTENT ||
        action == COMPANION_COTA_TRUST_COORD_APPLY_PEER) {
        const bool allowed = (peer->phase == 1U && predecessor) || (peer->phase == 2U && target);
        if (!allowed)
            cota_trust_gate_refusal = 7U;
        return allowed;
    }
    const bool allowed =
        target && peer->phase == (action == COMPANION_COTA_TRUST_COORD_FINISH_LOCAL ? 3U : 2U) &&
        (action == COMPANION_COTA_TRUST_COORD_APPLY_LOCAL ||
         action == COMPANION_COTA_TRUST_COORD_FINISH_PEER ||
         action == COMPANION_COTA_TRUST_COORD_FINISH_LOCAL);
    if (!allowed)
        cota_trust_gate_refusal = 7U;
    return allowed;
}

static bool cota_trust_status_matches(const companion_cota_trust_status_t *status) {
    const companion_cota_trust_identity_t *identity = &cota_trust_coordinator.identity;
    if (status == NULL ||
        !((status->policy_epoch == identity->predecessor_epoch &&
           memcmp(status->policy_sha256, identity->predecessor_sha256, 32U) == 0) ||
          (status->policy_epoch == identity->target_epoch &&
           memcmp(status->policy_sha256, identity->target_sha256, 32U) == 0))) {
        return false;
    }
    return status->phase == COMPANION_COTA_TRUST_IDLE ||
           (status->target_epoch == identity->target_epoch &&
            memcmp(status->target_sha256, identity->target_sha256, 32U) == 0 &&
            memcmp(status->capsule_sha256, identity->capsule_sha256, 32U) == 0);
}

static bool cota_trust_gate(void *context, const companion_cota_trust_status_t *before,
                            const companion_cota_trust_status_t *after) {
    (void)context;
    const companion_cota_trust_coordinator_state_t action = cota_trust_coordinator.state;
    if (!cota_trust_write_window || !cota_trust_status_matches(before) ||
        !cota_trust_status_matches(after) ||
        !cota_trust_coordinator_gate(NULL, &cota_trust_coordinator.identity, action,
                                     &cota_trust_coordinator.peer)) {
        return false;
    }
    if (action == COMPANION_COTA_TRUST_COORD_INTENT) {
        return (after->phase == COMPANION_COTA_TRUST_PREPARED &&
                before->policy_epoch == after->policy_epoch &&
                memcmp(before->policy_sha256, after->policy_sha256, 32U) == 0) ||
               (before->phase == after->phase && before->policy_epoch == after->policy_epoch &&
                memcmp(before->policy_sha256, after->policy_sha256, 32U) == 0);
    }
    return after->policy_epoch == cota_trust_coordinator.identity.target_epoch &&
           ((action == COMPANION_COTA_TRUST_COORD_APPLY_LOCAL &&
             after->phase == COMPANION_COTA_TRUST_APPLIED &&
             (before->phase == COMPANION_COTA_TRUST_PREPARED ||
              before->phase == COMPANION_COTA_TRUST_APPLIED)) ||
            (action == COMPANION_COTA_TRUST_COORD_FINISH_LOCAL &&
             after->phase == COMPANION_COTA_TRUST_IDLE &&
             (before->phase == COMPANION_COTA_TRUST_APPLIED ||
              before->phase == COMPANION_COTA_TRUST_IDLE)));
}

static bool cota_trust_enqueue(void *context, const companion_s3_session_grant_t *administrator,
                               const uint8_t *capsule, size_t capsule_bytes) {
    cota_trust_request_t request = {0};
    bool expected = false;
    (void)context;
    if (companion_s3_pair_usb_busy() || cota_trust_queue == NULL || administrator == NULL ||
        administrator->role != COMPANION_ROLE_ADMINISTRATOR || administrator->session_id == 0U ||
        capsule == NULL || capsule_bytes == 0U || capsule_bytes > sizeof(request.capsule) ||
        atomic_load(&cota_first_busy) || atomic_load(&cota_install_busy) ||
        !atomic_compare_exchange_strong(&cota_trust_busy, &expected, true)) {
        return false;
    }
    request.administrator = *administrator;
    request.capsule_bytes = capsule_bytes;
    request.queued_at_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    memcpy(request.capsule, capsule, capsule_bytes);
    if (xQueueSend(cota_trust_queue, &request, 0U) != pdTRUE) {
        atomic_store(&cota_trust_busy, false);
        return false;
    }
    return true;
}

/* Returns true while Trust exclusively owns outgoing COTA scheduling. The
 * normal reconnect path still runs. No automatically inherited user intent. */
static bool cota_trust_request_poll(uint32_t now_ms) {
    if (cota_trust_queue == NULL || !atomic_load(&cota_trust_busy)) {
        return false;
    }
    if (!cota_trust_active) {
        if (!cota_trust_request_pending) {
            if (xQueueReceive(cota_trust_queue, &cota_trust_request, 0U) != pdTRUE) {
                return false; /* HTTP owner is publishing; no outgoing slot held. */
            }
            cota_trust_request_pending = true;
            cota_trust_attempts = 0U;
            cota_trust_retry_at_ms = now_ms;
            cota_trust_durable_refresh = false;
        }
        const bool current =
            now_ms - cota_trust_request.queued_at_ms <= 30000U &&
            companion_s3_lan_http_server_authorize_session(&cota_trust_request.administrator, true);
        if (current && ((int32_t)(now_ms - cota_trust_retry_at_ms) < 0 ||
                        companion_s3_cota_session_owner_state(&cota_session_owner) !=
                            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
                        cota_u5_snapshot_owner.pending || cota_u5_health_owner.pending)) {
            return false; /* Let the existing owner consume its current response. */
        }
        bool orphan = false;
        const char *local_refusal = current ? cota_trust_local_refusal(true) : "administrator";
        if (local_refusal == NULL) {
            if (cota_trust_orphan_wait(now_ms, &orphan)) {
                return false; /* The main loop drains the authenticated U5DS owner. */
            }
            if (orphan && !cota_trust_orphan_peer_fresh(now_ms)) {
                local_refusal = "orphan-peer-not-idle";
            }
        }
        const bool maintenance_ready = local_refusal == NULL;
        bool ready = maintenance_ready;
        if (ready && !cota_trust_nvs.ready) {
            /* Reconcile only this existing protected namespace after uncertainty.
             * The coordinator retains its exact capsule; no repair or erase. */
            companion_cota_trust_nvs_close(&cota_trust_nvs);
            cota_trust_ready =
                companion_cota_trust_nvs_open(&cota_trust_nvs, "release", cota_trust_gate, NULL);
            ready = cota_trust_ready;
        }
        if (ready && !cota_trust_coordinator.initialized) {
            ready = companion_cota_trust_coordinator_init(&cota_trust_coordinator, &cota_trust_nvs,
                                                          &cota_session_owner,
                                                          cota_trust_coordinator_gate, NULL, 1000U);
        }
        bool started = ready && companion_cota_trust_coordinator_start(
                                    &cota_trust_coordinator, cota_trust_request.capsule,
                                    cota_trust_request.capsule_bytes);
        if (started && orphan) {
            cota_trust_abandon_window = true;
            started = companion_cota_admission_abandon_unstarted(&cota_admission);
            cota_trust_abandon_window = false;
            if (!started) {
                cota_trust_coordinator.state = COMPANION_COTA_TRUST_COORD_RECOVERY;
                local_refusal = "orphan-retirement-refused";
            } else {
                ESP_LOGI(TAG, "COTA unstarted admission durably abandoned");
            }
        }
        if (!started) {
            cota_trust_log_rejection(current, maintenance_ready, ready, local_refusal);
            memset(&cota_trust_request, 0, sizeof(cota_trust_request));
            cota_trust_request_pending = false;
            atomic_store(&cota_trust_busy, false);
            ESP_LOGW(TAG,
                     "COTA Trust request rejected; current signed identity/idle/peer required");
            return false;
        }
        cota_trust_active = true;
        ++cota_trust_attempts;
    }
    /* Record the full validated response shape, not UART read chunk lengths.
     * No session bytes, keys, capsule contents or administrator tokens logged. */
    const unsigned state_before = (unsigned)cota_trust_coordinator.state;
    const unsigned session_before =
        (unsigned)companion_s3_cota_session_owner_state(&cota_session_owner);
    companion_s3_cota_frame_t response_shape = {0};
    const bool response_ready =
        session_before == COMPANION_S3_COTA_SESSION_RESPONSE_READY &&
        companion_s3_cota_decode(cota_session_owner.response, cota_session_owner.response_length,
                                 &response_shape);
    const unsigned response_phase =
        response_ready && response_shape.payload_length == 112U ? response_shape.payload[4] : 0U;
    const unsigned response_error =
        response_ready && response_shape.flags == 3U && response_shape.payload_length == 2U
            ? response_shape.payload[0]
            : 0U;
    cota_trust_gate_refusal = 0U;
    cota_trust_write_window = true;
    const bool progressed = companion_cota_trust_coordinator_poll(&cota_trust_coordinator, now_ms);
    cota_trust_write_window = false;
    if (!progressed) {
        ESP_LOGW(
            TAG,
            "COTA Trust stop state=%u session=%u gate=%lu nvs_ready=%u nvs_error=%ld peer_phase=%u "
            "reply=%u op=%u flags=%u bytes=%u phase=%u error=%u runtime_age=%lu",
            state_before, session_before, (unsigned long)cota_trust_gate_refusal,
            cota_trust_nvs.ready ? 1U : 0U, (long)cota_trust_nvs.last_sdk_error,
            (unsigned)cota_trust_coordinator.peer.phase, response_ready ? 1U : 0U,
            (unsigned)response_shape.operation, (unsigned)response_shape.flags,
            (unsigned)response_shape.payload_length, response_phase, response_error,
            (unsigned long)((uint32_t)(esp_timer_get_time() / 1000LL) -
                            cota_runtime_step_observed_ms));
    }
    if (!progressed && companion_s3_cota_session_owner_state(&cota_session_owner) !=
                           COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        /* A failed local read may leave a Trust response outstanding. Retire
         * that session before normal owners can consume an orphaned reply. */
        companion_s3_cota_session_owner_invalidate(&cota_session_owner);
    }
    if (!progressed && cota_trust_attempts < 3U &&
        now_ms - cota_trust_request.queued_at_ms <= 30000U &&
        companion_s3_lan_http_server_authorize_session(&cota_trust_request.administrator, true)) {
        /* Retain the identical capsule and grant. Reconcile protected storage
         * and the current link before PREPARE; never replay an uncertain effect. */
        cota_trust_active = false;
        cota_trust_retry_at_ms = now_ms + 100U;
        return false;
    }
    if (!progressed || cota_trust_coordinator.state == COMPANION_COTA_TRUST_COORD_COMPLETE) {
        ESP_LOGI(TAG, "COTA Trust result=%s transaction=%lu target_epoch=%lu",
                 progressed ? "synchronized" : "recovery-required",
                 (unsigned long)cota_trust_coordinator.identity.transaction,
                 (unsigned long)cota_trust_coordinator.identity.target_epoch);
        cota_trust_active = false;
        cota_local_snapshot_cached = false;
        cota_local_snapshot_valid = false;
        memset(&cota_trust_request, 0, sizeof(cota_trust_request));
        cota_trust_request_pending = false;
        atomic_store(&cota_trust_busy, false);
        return false;
    }
    return true;
}

static bool cota_first_administrator_current(void) {
    return cota_first_persist_attempted && cota_first_request.administrator.session_id != 0U &&
           companion_s3_lan_http_server_authorize_session(&cota_first_request.administrator, true);
}

static bool cota_idle_probe_allowed(bool selection_busy, bool selection_persist_attempted,
                                    bool selection_revalidated, bool joint_started,
                                    bool admit_active, bool successor_active) {
    /* An idle probe can keep the sole outbound slot through all of its retries.
     * Give selection and the pre-joint read grant that slot for their own
     * freshness queries. A canceled persisted selection has no active grant. */
    const bool selecting =
        selection_busy && !joint_started && (!selection_persist_attempted || selection_revalidated);
    return !selecting && !admit_active && !successor_active;
}

static bool cota_install_session_current(void) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    /* An in-flight authenticated UART operation keeps the same session.
     * Durable transitions and SDK writes retain their separate idle gates. */
    return cota_session_owner_ready && cota_session_owner.authenticated &&
           !cota_session_owner.legacy_session &&
           companion_s3_cota_session_owner_get_session(&cota_session_owner, session) &&
           memcmp(session, cota_read_service.session, sizeof(session)) == 0;
}

static bool cota_durable_admission_current(void) {
    return joint_ota.initialized && !joint_ota.faulted && joint_ota.record.transaction_id != 0U &&
           cota_joint_storage_ready() && cota_admit_selection_ready &&
           cota_read_service.state == COMPANION_COTA_READ_READY &&
           cota_read_service.transaction == joint_ota.record.transaction_id &&
           cota_u5_durable_state_matches_journal() && cota_u5_durable_state_session_known &&
           cota_install_session_current() &&
           memcmp(cota_read_service.session, cota_u5_durable_state_session,
                  sizeof(cota_read_service.session)) == 0;
}

static bool cota_trial_admission_current(void) {
    return cota_durable_admission_current() &&
           cota_u5_durable_preinstall_transaction == joint_ota.record.transaction_id;
}

static bool cota_install_read_facts(const companion_s3_session_grant_t *administrator,
                                    companion_s3_cota_install_facts_t *facts) {
    companion_cota_admission_record_t admission;
    companion_cota_trust_status_t trust;
    if (facts == NULL) {
        return false;
    }
    memset(facts, 0, sizeof(*facts));
    if (cota_successor_transfer_active) {
        return cota_successor_install_facts(administrator, facts);
    }
    if (companion_s3_pair_usb_busy() || atomic_load(&cota_trust_busy) || !cota_admission_ready ||
        !cota_trust_ready || !cota_admission_revalidated || !cota_admit_selection_ready ||
        !cota_file_store_ready || !sd_storage_backend.mounted || !joint_ota.initialized ||
        joint_ota.faulted ||
        (cota_session_owner_ready &&
         companion_s3_cota_session_owner_needs_recovery(&cota_session_owner)) ||
        cota_read_service.state != COMPANION_COTA_READ_READY ||
        cota_read_service.reader.file == NULL ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        !companion_cota_admission_matches(&cota_admission, &joint_ota) ||
        !cota_admission_binding_matches(&admission, cota_admission_binding) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        trust.phase != COMPANION_COTA_TRUST_IDLE || trust.policy_epoch != admission.policy_epoch ||
        memcmp(trust.policy_sha256, admission.policy_sha256, 32U) != 0 ||
        cota_read_service.package.bytes != admission.package.bytes ||
        memcmp(cota_read_service.package.sha256, admission.package.sha256, 32U) != 0) {
        return false;
    }
    facts->identity.transaction_id = admission.transaction_id;
    facts->identity.admission_generation = admission.generation;
    facts->identity.policy_epoch = admission.policy_epoch;
    facts->identity.package_bytes = admission.package.bytes;
    memcpy(facts->identity.package_sha256, admission.package.sha256, 32U);
    memcpy(facts->identity.manifest_sha256, admission.manifest.manifest_sha256, 32U);
    memcpy(facts->identity.admission_sha256, cota_admission_binding, 32U);
    memcpy(facts->identity.policy_sha256, admission.policy_sha256, 32U);
    facts->stage = joint_ota.record.stage;
    facts->same_staging_backend =
        s3_ota_backend_ready && s3_ota_backend.transaction_id == admission.transaction_id &&
        (companion_s3_ota_target_stage_in_progress(&s3_ota_backend) ||
         s3_ota_backend.state == COMPANION_S3_OTA_TARGET_READY) &&
        memcmp(s3_ota_backend.manifest_sha256, admission.manifest.manifest_sha256,
               sizeof(s3_ota_backend.manifest_sha256)) == 0;
    facts->admission_current = true;
    facts->administrator = companion_s3_lan_http_server_check_session(administrator, true);
    facts->session_established = cota_install_session_current();
    return true;
}

static bool cota_install_candidate_verification_facts(bool *s3_verified, bool *u5_verified) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    companion_cota_admission_record_t admission;
    companion_cota_trust_status_t trust;

    if (s3_verified == NULL || u5_verified == NULL) {
        return false;
    }
    *s3_verified = false;
    *u5_verified = false;

    if (!cota_admission_ready || !cota_trust_ready || !cota_admission_revalidated ||
        !cota_admit_selection_ready || !cota_file_store_ready || !sd_storage_backend.mounted ||
        !cota_session_owner_ready || !joint_ota.initialized || joint_ota.faulted ||
        (cota_session_owner_ready &&
         companion_s3_cota_session_owner_needs_recovery(&cota_session_owner)) ||
        cota_read_service.state != COMPANION_COTA_READ_READY ||
        cota_read_service.reader.file == NULL ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        memcmp(session, cota_read_service.session, sizeof(session)) != 0 ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        !companion_cota_admission_matches(&cota_admission, &joint_ota) ||
        !cota_admission_binding_matches(&admission, cota_admission_binding) ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        trust.phase != COMPANION_COTA_TRUST_IDLE || trust.policy_epoch != admission.policy_epoch ||
        memcmp(trust.policy_sha256, admission.policy_sha256, 32U) != 0 ||
        cota_read_service.transaction != admission.transaction_id ||
        cota_read_service.package.bytes != admission.package.bytes ||
        memcmp(cota_read_service.package.sha256, admission.package.sha256, 32U) != 0 ||
        cota_admit_selection.bytes != admission.package.bytes ||
        cota_admit_selection.epoch != admission.policy_epoch ||
        cota_admit_selection.transaction != admission.transaction_id) {
        return false;
    }

    if (memcmp(cota_admit_selection.package, admission.package.sha256, 32U) != 0 ||
        memcmp(cota_admit_selection.policy, admission.policy_sha256, 32U) != 0 ||
        !cota_bytes_nonzero(admission.manifest.manifest_sha256, 32U)) {
        return false;
    }
    for (size_t index = 0U; index < 2U; ++index) {
        const companion_cota_image_t *image = &admission.manifest.images[index];
        if (image->bytes == 0U || image->offset > admission.package.bytes ||
            image->bytes > admission.package.bytes - image->offset ||
            image->security_counter == 0U ||
            !cota_bytes_nonzero(image->sha256, sizeof(image->sha256)) ||
            memchr(image->hardware, '\0', sizeof(image->hardware)) == NULL ||
            image->hardware[0] == '\0' ||
            memchr(image->from_version, '\0', sizeof(image->from_version)) == NULL ||
            image->from_version[0] == '\0' ||
            memchr(image->to_version, '\0', sizeof(image->to_version)) == NULL ||
            image->to_version[0] == '\0') {
            return false;
        }
    }

    *s3_verified = true;
    *u5_verified = cota_admit_owner_ready &&
                   companion_s3_cota_admit_owner_state(&cota_admit_owner) ==
                       COMPANION_S3_COTA_ADMIT_VERIFIED &&
                   cota_admit_selection_matches(&cota_admit_owner.selection, &cota_admit_selection);
    return true;
}

static bool cota_install_authorized(uint32_t now_ms) {
    companion_s3_cota_install_facts_t facts;
    if (!cota_install_owner.active) {
        return false;
    }
    if (cota_install_read_facts(&cota_install_owner.request.administrator, &facts)) {
        now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        if (companion_s3_cota_install_current(&cota_install_owner, &facts, now_ms)) {
            return true;
        }
        if (cota_install_owner.active) {
            return false;
        }
    }
    companion_s3_cota_install_invalidate(&cota_install_owner);
    atomic_store(&cota_install_busy, false);
    ESP_LOGI(TAG, "COTA install request expired or invalidated; fresh authorization required");
    return false;
}

static bool cota_install_enqueue(void *context, const companion_s3_session_grant_t *administrator,
                                 const uint8_t package_sha256[32], uint32_t package_bytes) {
    companion_s3_cota_install_request_t request = {0};
    bool expected = false;
    (void)context;
    if (companion_s3_pair_usb_busy() || atomic_load(&cota_trust_busy) ||
        cota_install_queue == NULL || administrator == NULL ||
        administrator->role != COMPANION_ROLE_ADMINISTRATOR || administrator->session_id == 0U ||
        package_sha256 == NULL || package_bytes <= 8192U ||
        package_bytes > COMPANION_COTA_MAX_PACKAGE_BYTES ||
        !cota_bytes_nonzero(package_sha256, 32U) ||
        !atomic_compare_exchange_strong(&cota_install_busy, &expected, true)) {
        return false;
    }
    request.administrator = *administrator;
    request.package_bytes = package_bytes;
    request.submitted_at_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    memcpy(request.package_sha256, package_sha256, 32U);
    if (xQueueSend(cota_install_queue, &request, 0U) != pdTRUE) {
        atomic_store(&cota_install_busy, false);
        return false;
    }
    return true;
}

static bool cota_successor_install_request_is_new(uint32_t submitted_ms, uint32_t now_ms) {
    return cota_successor_install_ready &&
           (uint32_t)(now_ms - submitted_ms) < (uint32_t)(now_ms - cota_successor_install_ready_ms);
}

static void cota_install_request_poll(uint32_t now_ms) {
    companion_s3_cota_install_request_t request;
    companion_s3_cota_install_facts_t facts;
    if (cota_install_queue == NULL) {
        return;
    }
    if (cota_install_owner.active) {
        (void)cota_install_authorized(now_ms);
        return;
    }
    if (xQueuePeek(cota_install_queue, &request, 0U) != pdTRUE) {
        return;
    }
    const bool have_facts = cota_install_read_facts(&request.administrator, &facts);
    now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (have_facts && facts.administrator == COMPANION_S3_SESSION_CHECK_BUSY &&
        facts.session_established &&
        (uint32_t)(now_ms - request.submitted_at_ms) < COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS) {
        return;
    }
    /* The main loop is the sole queue consumer. Producers can only append. */
    if (xQueueReceive(cota_install_queue, &request, 0U) != pdTRUE) {
        return;
    }
    if (!have_facts ||
        (cota_successor_transfer_active &&
         (facts.same_staging_backend ||
          !cota_successor_install_request_is_new(request.submitted_at_ms, now_ms))) ||
        !companion_s3_cota_install_bind(&cota_install_owner, &request, &facts, now_ms)) {
        atomic_store(&cota_install_busy, false);
        ESP_LOGW(TAG, "COTA install request rejected; no current exact admission or administrator");
        return;
    }
    cota_install_block_reported = false;
    ESP_LOGI(TAG, "COTA explicit install request bound transaction=%lu; physical gates independent",
             (unsigned long)cota_install_owner.identity.transaction_id);
}

static bool cota_admission_gate(void *context, companion_cota_admission_action_t action,
                                const companion_cota_admission_record_t *before,
                                const companion_cota_admission_record_t *after) {
    (void)context;
    if (action == COMPANION_COTA_ADMIT_ABANDON_UNSTARTED) {
        return cota_trust_abandon_allowed(before, after);
    }
    /* Revalidation and the first joint journal record are allowed only after
     * the protected SD file and authenticated COTA session are present. */
    if (!cota_file_store_ready || !cota_session_owner_ready || !sd_storage_backend.mounted ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return false;
    }
    if (action == COMPANION_COTA_ADMIT_SELECT || action == COMPANION_COTA_ADMIT_REPLACE_UNSTARTED) {
        return before != NULL &&
               (action != COMPANION_COTA_ADMIT_REPLACE_UNSTARTED ||
                (!cota_first_resuming && before->phase == COMPANION_COTA_ADMISSION_BOUND)) &&
               cota_first_selection_gate(before, after);
    }
    return action == COMPANION_COTA_ADMIT_REVALIDATE ||
           (action == COMPANION_COTA_ADMIT_BEGIN && joint_ota_write_window &&
            cota_first_administrator_current());
}

static void cota_first_selection_cancel(const char *reason) {
    const bool had_work = atomic_load(&cota_first_busy);
    if (cota_successor_transfer_active) {
        if (cota_successor_staging.initialized &&
            !companion_s3_ota_target_abort(&cota_successor_staging).accepted) {
            ESP_LOGE(TAG, "COTA successor staging abort failed; reboot required");
        }
        if (cota_install_owner.active &&
            cota_install_owner.identity.transaction_id == cota_successor_anchor.transaction) {
            companion_s3_cota_install_invalidate(&cota_install_owner);
            atomic_store(&cota_install_busy, false);
        }
        companion_cota_read_service_reset(&cota_successor_read_service);
        companion_s3_cota_session_owner_invalidate(&cota_session_owner);
    }
    cota_successor_transfer_active = false;
    cota_successor_prepare_pending = false;
    cota_successor_health_active = false;
    cota_successor_install_ready = false;
    cota_successor_install_window = false;
    companion_s3_cota_u5_health_owner_invalidate(&cota_successor_health_owner);
    cota_successor_prepare_read_only = false;
    cota_successor_peer_prepared_window = false;
    cota_successor_offer_sent = false;
    cota_successor_reply_pending = false;
    if (cota_first_queue != NULL) {
        (void)xQueueReset(cota_first_queue);
    }
    if (cota_admission.selection_checking || cota_admission.selection_prepared) {
        companion_cota_admission_select_abort(&cota_admission);
    }
    companion_cota_package_verifier_abort(&cota_successor_verifier);
    memset(&cota_successor_anchor, 0, sizeof(cota_successor_anchor));
    memset(cota_successor_session, 0, sizeof(cota_successor_session));
    cota_successor_initial_refresh = false;
    cota_successor_final_refresh = false;
    cota_successor_checked = false;
    cota_successor_trial_predecessor = false;
    companion_cota_file_reader_close(&cota_first_reader);
    cota_first_checking = false;
    cota_first_resuming = false;
    cota_first_request_pending = false;
    cota_first_capture_attempted = false;
    cota_first_commit_window = false;
    memset(&cota_first_request, 0, sizeof(cota_first_request));
    memset(&cota_first_source, 0, sizeof(cota_first_source));
    memset(&cota_first_commit_s3_snapshot, 0, sizeof(cota_first_commit_s3_snapshot));
    if (!cota_first_persist_attempted) {
        atomic_store(&cota_first_busy, false);
    }
    if (had_work) {
        ESP_LOGW(TAG, "COTA first selection stopped: %s; durable binding %s", reason,
                 cota_first_persist_attempted ? "requires reconciliation" : "unchanged");
    }
}

static bool cota_first_selection_enqueue(void *context,
                                         const companion_s3_session_grant_t *administrator,
                                         const uint8_t package_sha256[32], uint32_t package_bytes) {
    cota_first_request_t request = {0};
    bool expected = false;
    (void)context;
    if (companion_s3_pair_usb_busy() || atomic_load(&cota_trust_busy) || cota_first_queue == NULL ||
        administrator == NULL || package_sha256 == NULL || package_bytes <= 8192U ||
        package_bytes > COMPANION_COTA_MAX_PACKAGE_BYTES ||
        !cota_bytes_nonzero(package_sha256, 32U) ||
        !atomic_compare_exchange_strong(&cota_first_busy, &expected, true)) {
        return false;
    }
    request.administrator = *administrator;
    request.package.bytes = package_bytes;
    memcpy(request.package.sha256, package_sha256, sizeof(request.package.sha256));
    if (xQueueSend(cota_first_queue, &request, 0U) != pdTRUE) {
        atomic_store(&cota_first_busy, false);
        return false;
    }
    return true;
}

static bool cota_successor_capture(uint32_t now_ms, companion_cota_successor_anchor_t *anchor,
                                   companion_s3_cota_first_source_t *source,
                                   companion_s3_cota_snapshot_t *source_snapshot) {
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_snapshot_t u5, s3;
    companion_s3_cota_floor_snapshot_t floor;
    companion_cota_trust_status_t trust;
    uint32_t received_at_ms;
    const s3_cota_pair_record_t *pair = &cota_pair_record.record;

    if (!cota_pair_record.ready || cota_session_owner.config.pair_record != pair ||
        !cota_session_owner.authenticated || cota_session_owner.legacy_session ||
        !cota_successor_snapshot_expected(&expected) || expected.transaction == UINT32_MAX ||
        !companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected, now_ms, &u5,
                                                   &received_at_ms) ||
        !cota_floor_ready || !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor) ||
        floor.record.transaction_id != expected.transaction ||
        memcmp(floor.record.decision_sha256, expected.decision_sha256, 32U) != 0 ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust) ||
        !cota_confirmed_local_source_snapshot(&trust, floor.record.floor, &s3) ||
        !companion_s3_cota_terminal_source_prepare(
            &u5, received_at_ms, &s3, cota_trust_nvs.environment, trust.policy_epoch,
            trust.policy_sha256, (uint64_t)esp_timer_get_time() / 1000ULL, expected.transaction,
            expected.package_sha256, expected.decision_sha256, source)) {
        return false;
    }
    *anchor = (companion_cota_successor_anchor_t){
        .predecessor_transaction = expected.transaction,
        .transaction = expected.transaction + 1U,
        .trust_epoch = trust.policy_epoch,
        .pair_generation = pair->generation,
        .rollback_floor = {u5.rollback_floor, floor.record.floor},
    };
    memcpy(anchor->u5_uid, pair->u5_uid, sizeof(anchor->u5_uid));
    memcpy(anchor->s3_mac, pair->s3_mac, sizeof(anchor->s3_mac));
    memcpy(anchor->pair_key_id, pair->key_id, sizeof(anchor->pair_key_id));
    memcpy(anchor->trust_sha256, trust.policy_sha256, 32U);
    memcpy(anchor->predecessor_package_sha256, expected.package_sha256, 32U);
    memcpy(anchor->predecessor_decision_sha256, expected.decision_sha256, 32U);
    memcpy(anchor->source_sha256, source->source_sha256, sizeof(anchor->source_sha256));
    if (source_snapshot != NULL) {
        *source_snapshot = s3;
    }
    return true;
}

static bool cota_successor_refresh(bool *requested, uint32_t now_ms) {
    if (*requested) {
        if (cota_u5_snapshot_owner.pending || !cota_u5_snapshot_owner.requested) {
            return false;
        }
        if (!cota_u5_snapshot_owner.valid) {
            /* A local trial measures two images at the U5 runtime's chunk
             * cadence. Retry within SELECT's overall deadline while it boots. */
            if (!cota_successor_trial_predecessor &&
                cota_u5_snapshot_owner.terminal_attempts >=
                    COMPANION_S3_COTA_U5_TERMINAL_MAX_ATTEMPTS) {
                if (!cota_successor_checked) {
                    /* Only the initial preflight can change source modes. */
                    cota_successor_trial_predecessor = true;
                    companion_s3_cota_u5_snapshot_owner_invalidate(&cota_u5_snapshot_owner);
                    cota_u5_snapshot_try_start(now_ms);
                    *requested = cota_u5_snapshot_owner.pending;
                } else {
                    cota_first_selection_cancel("successor U5 snapshot refresh exhausted");
                }
            }
            return false;
        }
        return true;
    }
    if (cota_u5_snapshot_owner.pending || cota_u5_health_owner.pending ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return false;
    }
    companion_s3_cota_u5_snapshot_owner_invalidate(&cota_u5_snapshot_owner);
    cota_u5_snapshot_try_start(now_ms);
    *requested = cota_u5_snapshot_owner.pending;
    return false;
}

static bool cota_successor_hash(const uint8_t *bytes, size_t length, uint8_t digest[32]) {
    return mbedtls_sha256(bytes, length, digest, 0) == 0;
}

static void cota_successor_preflight_poll(uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    companion_cota_successor_anchor_t anchor;
    companion_s3_cota_first_source_t source;

    if (!companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        (cota_successor_initial_refresh &&
         memcmp(session, cota_successor_session, sizeof(session)) != 0)) {
        cota_first_selection_cancel("successor session ended");
        return;
    }
    if (!cota_successor_initial_refresh) {
        memcpy(cota_successor_session, session, sizeof(session));
    }
    if (!cota_successor_checked && !cota_successor_verifier.active) {
        if (!cota_successor_refresh(&cota_successor_initial_refresh, now_ms)) {
            return;
        }
        if (!cota_successor_capture(now_ms, &cota_successor_anchor, &cota_first_source, NULL)) {
            cota_first_selection_cancel("successor source or protected floor unavailable");
            return;
        }
        if (!companion_cota_trust_nvs_bind(&cota_trust_nvs, &cota_first_source.policy) ||
            !companion_cota_file_reader_open(&cota_file_store, &cota_first_request.package,
                                             &cota_first_reader) ||
            companion_cota_successor_package_verifier_begin(
                &cota_successor_verifier, companion_cota_file_read, &cota_first_reader,
                cota_first_request.package.bytes, cota_first_request.package.sha256,
                &cota_first_source.policy, &cota_successor_anchor,
                &cota_admission_workspace) != COMPANION_COTA_OK) {
            cota_first_selection_cancel("successor signature or anchor rejected");
            return;
        }
    }
    if (!cota_successor_checked &&
        companion_cota_package_verifier_step(&cota_successor_verifier, &cota_successor_checked,
                                             &cota_successor_manifest) != COMPANION_COTA_OK) {
        cota_first_selection_cancel("successor package hashes rejected");
        return;
    }
    if (!cota_successor_checked || !cota_successor_refresh(&cota_successor_final_refresh, now_ms)) {
        return;
    }
    if (!cota_successor_capture(now_ms, &anchor, &source, &cota_successor_source_snapshot)) {
        cota_first_selection_cancel("successor final source or protected floor unavailable");
        return;
    }
    if (!companion_cota_successor_release_allowed(
            cota_successor_manifest.release_id, &anchor, source.policy.rollback_floor,
            cota_successor_manifest.images[0].sha256, cota_successor_manifest.images[1].sha256,
            cota_successor_hash) ||
        !companion_s3_cota_first_source_equal(&source, &cota_first_source) ||
        !companion_s3_lan_http_server_authorize_session(&cota_first_request.administrator, true)) {
        cota_first_selection_cancel("successor source or administrator changed");
        return;
    }
    if (cota_successor_trial_predecessor) {
        cota_successor_anchor = anchor;
        if (!companion_cota_read_service_adopt_verified(
                &cota_successor_read_service, &cota_first_reader, &cota_session_owner,
                anchor.transaction, &cota_first_request.package)) {
            cota_first_selection_cancel("successor read grant unavailable");
            return;
        }
        cota_successor_transfer_start_ms = now_ms;
        cota_successor_transfer_active = true;
        ESP_LOGI(TAG, "COTA successor authenticated read grant transaction=%lu; no admission",
                 (unsigned long)anchor.transaction);
        return;
    }
    ESP_LOGI(TAG, "COTA successor preflight complete transaction=%lu; requires U5 local trial",
             (unsigned long)anchor.transaction);
    cota_first_selection_cancel("successor preflight only; no trial");
}

static bool cota_successor_first_health_expired(uint32_t now_ms) {
    return cota_successor_health_active && !cota_successor_install_ready &&
           (uint32_t)(now_ms - cota_successor_health_started_ms) >=
               COTA_SUCCESSOR_FIRST_HEALTH_TIMEOUT_MS;
}

static companion_s3_session_check_t cota_successor_transfer_authority(uint32_t now_ms) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (!cota_successor_transfer_active || !cota_session_owner.authenticated ||
        cota_session_owner.legacy_session ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        memcmp(cota_successor_session, session, sizeof(session)) != 0 ||
        cota_successor_read_service.state != COMPANION_COTA_READ_READY ||
        (uint32_t)(now_ms - cota_successor_transfer_start_ms) >= 1500000U ||
        cota_successor_first_health_expired(now_ms) || companion_s3_pair_usb_busy() ||
        atomic_load(&cota_trust_busy)) {
        return COMPANION_S3_SESSION_CHECK_DENIED;
    }
    const companion_s3_session_check_t authority =
        companion_s3_lan_http_server_check_session(&cota_first_request.administrator, true);
    return authority == COMPANION_S3_SESSION_CHECK_CURRENT ||
                   authority == COMPANION_S3_SESSION_CHECK_BUSY
               ? authority
               : COMPANION_S3_SESSION_CHECK_DENIED;
}

static bool cota_successor_preparation_read(void *context, uint8_t *record, size_t length) {
    nvs_handle_t handle;
    size_t actual = length;
    (void)context;
    esp_err_t rc = nvs_open("cota_successor", NVS_READONLY, &handle);
    if (rc == ESP_OK) {
        rc = nvs_get_blob(handle, "prepare", record, &actual);
        nvs_close(handle);
    }
    if (rc == ESP_ERR_NVS_NOT_FOUND) {
        memset(record, UINT8_MAX, length);
        return true;
    }
    return rc == ESP_OK && actual == length;
}

static bool cota_successor_predecessor_current(const companion_cota_successor_anchor_t *anchor) {
    const uint8_t stack_probe = 0U;
    companion_s3_cota_u5_snapshot_expected_t expected;
    companion_s3_cota_floor_snapshot_t floor;
    companion_cota_trust_status_t trust;
    return esp_ptr_internal(&stack_probe) && cota_successor_snapshot_expected(&expected) &&
           expected.transaction == anchor->predecessor_transaction &&
           memcmp(expected.package_sha256, anchor->predecessor_package_sha256, 32U) == 0 &&
           memcmp(expected.decision_sha256, anchor->predecessor_decision_sha256, 32U) == 0 &&
           companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor) &&
           floor.record.floor == anchor->rollback_floor[1] &&
           floor.record.transaction_id == expected.transaction &&
           memcmp(floor.record.decision_sha256, expected.decision_sha256, 32U) == 0 &&
           companion_cota_trust_nvs_readback(&cota_trust_nvs, &trust) &&
           trust.phase == COMPANION_COTA_TRUST_IDLE && trust.policy_epoch == anchor->trust_epoch &&
           memcmp(trust.policy_sha256, anchor->trust_sha256, 32U) == 0;
}

static const esp_partition_t *cota_successor_other_slot(const esp_partition_t *partition) {
    if (partition == NULL || partition->type != ESP_PARTITION_TYPE_APP ||
        (partition->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
         partition->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1)) {
        return NULL;
    }
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    partition->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0
                                        ? ESP_PARTITION_SUBTYPE_APP_OTA_1
                                        : ESP_PARTITION_SUBTYPE_APP_OTA_0,
                                    NULL);
}

static bool cota_successor_boot_anchor(const companion_s3_cota_u5_snapshot_expected_t *predecessor,
                                       companion_cota_policy_t *policy) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    companion_s3_cota_floor_snapshot_t floor;
    companion_cota_trust_status_t trust;
    companion_s3_cota_snapshot_t s3;
    const s3_cota_pair_record_t *pair = &cota_pair_record.record;
    if (running == NULL || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        !cota_pair_record.ready || cota_session_owner.config.pair_record != pair ||
        !cota_floor_ready || !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor) ||
        !companion_cota_trust_nvs_readback(&cota_trust_nvs, &trust)) {
        return false;
    }
    const esp_partition_t *source =
        state == ESP_OTA_IMG_PENDING_VERIFY ? cota_successor_other_slot(running) : running;
    if (!cota_confirmed_partition_source_snapshot(source, &trust, floor.record.floor, &s3)) {
        return false;
    }
    cota_successor_boot.anchor = (companion_cota_successor_anchor_t){
        .predecessor_transaction = predecessor->transaction,
        .transaction = cota_successor_boot.hint.seed.transaction_id,
        .trust_epoch = predecessor->trust_epoch,
        .pair_generation = pair->generation,
        .rollback_floor = {predecessor->rollback_floor, floor.record.floor},
    };
    companion_cota_successor_anchor_t *anchor = &cota_successor_boot.anchor;
    memcpy(anchor->u5_uid, pair->u5_uid, sizeof(anchor->u5_uid));
    memcpy(anchor->s3_mac, pair->s3_mac, sizeof(anchor->s3_mac));
    memcpy(anchor->pair_key_id, pair->key_id, sizeof(anchor->pair_key_id));
    memcpy(anchor->trust_sha256, predecessor->trust_sha256, 32U);
    memcpy(anchor->predecessor_package_sha256, predecessor->package_sha256, 32U);
    memcpy(anchor->predecessor_decision_sha256, predecessor->decision_sha256, 32U);
    memcpy(anchor->source_sha256[0], predecessor->candidate_sha256, 32U);
    memcpy(anchor->source_sha256[1], s3.image_sha256, 32U);
    if (!cota_successor_predecessor_current(anchor)) {
        return false;
    }
    *policy = (companion_cota_policy_t){
        .rollback_floor = {anchor->rollback_floor[0], anchor->rollback_floor[1]}};
    memcpy(policy->hardware[0], predecessor->hardware, sizeof(predecessor->hardware));
    memcpy(policy->hardware[1], s3.hardware, sizeof(s3.hardware));
    memcpy(policy->current_version[0], predecessor->candidate_version,
           sizeof(predecessor->candidate_version));
    memcpy(policy->current_version[1], s3.version, sizeof(s3.version));
    memcpy(policy->environment, cota_trust_nvs.environment, sizeof(policy->environment));
    if (strcmp(policy->environment, "release") == 0) {
        memcpy(policy->channel, "stable", sizeof("stable"));
    } else {
        memcpy(policy->channel, "development", sizeof("development"));
    }
    cota_successor_boot.source = source;
    return companion_cota_trust_nvs_bind(&cota_trust_nvs, policy);
}

static companion_s3_successor_boot_state_t cota_successor_boot_measure(uint8_t *measured_boots) {
    const esp_partition_t *source = cota_successor_boot.source;
    const esp_partition_t *candidate = cota_successor_other_slot(source);
    const companion_cota_image_t *image = &cota_successor_boot.manifest.images[1];
    esp_app_desc_t description;
    esp_ota_img_states_t source_state, ota_state;
    uint8_t hash[32];
    if (candidate == NULL || esp_ota_get_state_partition(source, &source_state) != ESP_OK ||
        source_state != ESP_OTA_IMG_VALID ||
        esp_ota_get_partition_description(candidate, &description) != ESP_OK ||
        memchr(description.version, '\0', sizeof(description.version)) == NULL ||
        description.secure_version != image->security_counter ||
        strcmp(description.version, image->to_version) != 0 ||
        !companion_s3_cota_partition_identity(candidate, image->bytes, hash, NULL) ||
        memcmp(hash, image->sha256, sizeof(hash)) != 0) {
        return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    const esp_err_t state_result = esp_ota_get_state_partition(candidate, &ota_state);
    if (running == NULL || selected == NULL ||
        (running->address != source->address && running->address != candidate->address) ||
        (selected->address != source->address && selected->address != candidate->address) ||
        (state_result != ESP_OK && state_result != ESP_ERR_NOT_FOUND)) {
        return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    companion_s3_successor_ota_state_t ota = COMPANION_S3_SUCCESSOR_OTA_UNKNOWN;
    if (state_result == ESP_ERR_NOT_FOUND || ota_state == ESP_OTA_IMG_UNDEFINED ||
        ota_state == ESP_OTA_IMG_VALID) {
        // Inactive metadata can be left over from the previous image in this slot.
        if (running->address != candidate->address && selected->address != candidate->address) {
            ota = COMPANION_S3_SUCCESSOR_OTA_UNARMED;
        }
    } else if (ota_state == ESP_OTA_IMG_NEW) {
        ota = COMPANION_S3_SUCCESSOR_OTA_NEW;
    } else if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        ota = COMPANION_S3_SUCCESSOR_OTA_PENDING;
    } else if (ota_state == ESP_OTA_IMG_ABORTED || ota_state == ESP_OTA_IMG_INVALID) {
        ota = COMPANION_S3_SUCCESSOR_OTA_FAILED;
    }
    companion_s3_cota_candidate_boot_nvs_t journal = {0};
    companion_s3_cota_candidate_boot_snapshot_t measured;
    if (!companion_s3_cota_candidate_boot_nvs_open(&journal)) {
        return COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    }
    const bool loaded =
        companion_s3_cota_candidate_boot_journal_load(&journal.journal.backend, &measured);
    companion_s3_cota_candidate_boot_nvs_close(&journal);
    return loaded ? companion_s3_successor_boot_classify(
                        &cota_successor_boot.trial.record, &cota_successor_boot.hint, image->sha256,
                        &measured, running->address == candidate->address,
                        selected->address == candidate->address, ota, measured_boots)
                  : COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
}

static bool cota_successor_boot_record_allowed(void *context) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    (void)context;
    return cota_successor_boot.record_window && cota_joint_storage_ready() &&
           companion_s3_cota_session_owner_state(&cota_session_owner) ==
               COMPANION_S3_COTA_SESSION_ESTABLISHED &&
           companion_s3_cota_session_owner_get_session(&cota_session_owner, session) &&
           memcmp(session, cota_successor_boot.session, sizeof(session)) == 0 &&
           cota_successor_predecessor_current(&cota_successor_boot.anchor);
}

static bool cota_successor_boot_record(uint8_t measured_boots) {
    const companion_s3_successor_boot_hint_t *hint = &cota_successor_boot.hint;
    const companion_joint_ota_journal_snapshot_t *trial = &cota_successor_boot.trial;
    const uint8_t committed_boots = trial->record.s3_boots;
    companion_joint_ota_event_t event;
    if (trial->record.stage != COMPANION_JOINT_OTA_S3_TRIAL) {
        return false;
    }
    /* Keep the same goal on retries after a commit with unknown outcome. */
    if (cota_successor_boot.pending_boot_goal == 0U) {
        cota_successor_boot.pending_boot_goal = (uint8_t)(committed_boots + 1U);
    }
    const uint8_t goal = cota_successor_boot.pending_boot_goal;
    if (goal > COMPANION_JOINT_OTA_MAX_BOOTS || measured_boots > goal ||
        (measured_boots != goal && measured_boots + 1U != goal)) {
        return false;
    }
    cota_successor_boot.record_window = true;
    bool recorded = false;
    if (!companion_joint_ota_nvs_restore_successor_trial(
            &cota_successor_joint_nvs, &cota_successor_joint, &hint->seed, trial->generation,
            cota_successor_boot_record_allowed, NULL)) {
        cota_successor_boot.record_window = false;
        return false;
    }
    /* Persist the measured boot first. A reset between journals leaves one
     * observation to consume, with the same package and native image. */
    if (measured_boots < goal && measured_boots == committed_boots) {
        companion_s3_cota_candidate_boot_nvs_t journal = {0};
        companion_s3_cota_candidate_boot_identity_t boot = {
            .transaction_id = hint->seed.transaction_id,
        };
        memcpy(boot.package_sha256, hint->package_sha256, 32U);
        memcpy(boot.image_sha256, cota_successor_boot.manifest.images[1].sha256, 32U);
        const bool saved =
            companion_s3_cota_candidate_boot_nvs_open_guarded(
                &journal, cota_successor_boot_record_allowed, NULL) &&
            companion_s3_cota_candidate_boot_nvs_record(&journal, &boot, &measured_boots);
        companion_s3_cota_candidate_boot_nvs_close(&journal);
        if (!saved) {
            goto done;
        }
    }
    recorded = measured_boots == goal && cota_successor_boot_record_allowed(NULL) &&
               (committed_boots == goal ||
                (companion_s3_successor_boot_event(&cota_successor_joint, measured_boots, &event) &&
                 companion_joint_ota_step(&cota_successor_joint, &event)));
done:
    cota_successor_boot.record_window = false;
    if (!recorded) {
        companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
        cota_successor_joint = (companion_joint_ota_t){0};
    }
    return recorded;
}

static bool cota_successor_boot_begin_rollback(uint8_t measured_boots) {
    const companion_joint_ota_journal_snapshot_t *trial = &cota_successor_boot.trial;
    const uint8_t committed_boots = trial->record.s3_boots;
    if (measured_boots < committed_boots || measured_boots > committed_boots + 1U ||
        cota_successor_joint.initialized || cota_successor_joint_nvs.initialized) {
        return false;
    }
    cota_successor_boot.record_window = true;
    bool saved = false;
    if (companion_joint_ota_nvs_restore_successor_trial(
            &cota_successor_joint_nvs, &cota_successor_joint, &cota_successor_boot.hint.seed,
            trial->generation, cota_successor_boot_record_allowed, NULL)) {
        companion_joint_ota_event_t event;
        /* Consume an observation already persisted before the cut. Never
         * create a measured boot from the inactive slot's OTA metadata. */
        const bool caught_up =
            measured_boots == committed_boots ||
            (companion_s3_successor_boot_event(&cota_successor_joint, measured_boots, &event) &&
             companion_joint_ota_step(&cota_successor_joint, &event));
        if (caught_up) {
            event = (companion_joint_ota_event_t){
                .transaction_id = cota_successor_joint.record.transaction_id,
                .sequence = cota_successor_joint.record.sequence + 1U,
                .kind = COMPANION_JOINT_OTA_FAIL,
            };
            saved = companion_joint_ota_step(&cota_successor_joint, &event);
        }
    }
    cota_successor_boot.record_window = false;
    companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
    cota_successor_joint = (companion_joint_ota_t){0};
    return saved;
}

static bool cota_successor_baseline_healthy(const companion_cota_successor_anchor_t *anchor,
                                            uint32_t now_ms) {
    companion_s3_cota_health_identity_t predecessor;
    if (!cota_health_nvs_ready || !cota_health_identity(&predecessor) ||
        predecessor.transaction != anchor->predecessor_transaction ||
        memcmp(predecessor.package_sha256, anchor->predecessor_package_sha256, 32U) != 0 ||
        !companion_s3_cota_runtime_health_bound(&cota_health_nvs.owner, &predecessor)) {
        return false;
    }
    /* Caller already checked current storage and authenticated successor link. */
    companion_s3_cota_runtime_health_t observed = cota_health_nvs.owner;
    const uint32_t link = COMPANION_S3_COTA_LOCAL_HEALTH_LINK;
    observed.healthy_mask |= link | COMPANION_S3_COTA_LOCAL_HEALTH_STORAGE;
    return companion_s3_cota_runtime_health_healthy(&observed, &predecessor, now_ms) &&
           cota_local_health_events_fresh(now_ms, observed.baseline.required_mask & ~link);
}

static bool cota_successor_boot_pending_selected(void) {
    const esp_partition_t *candidate = cota_successor_other_slot(cota_successor_boot.source);
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    esp_ota_img_states_t state;
    return candidate != NULL && running != NULL && selected != NULL &&
           running->address == candidate->address && selected->address == candidate->address &&
           esp_ota_get_state_partition(candidate, &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

static bool cota_successor_boot_decision_facts(companion_s3_cota_decision_facts_t *facts) {
    companion_s3_ota_target_facts_t deployment;
    companion_s3_cota_u5_health_t health;
    uint32_t received_at;
    uint8_t probe;
    const uint32_t observed_at = (uint32_t)(esp_timer_get_time() / 1000LL);
    *facts = (companion_s3_cota_decision_facts_t){.now_ms = observed_at};
    /* The reader is the one that passed verification, never a reopened path.
     * The boot scan measured both native partitions before binding HEALTH. */
    if (cota_successor_boot.verified_boots == 0U || !cota_session_owner.authenticated ||
        cota_session_owner.legacy_session || !cota_joint_storage_ready() ||
        !cota_successor_predecessor_current(&cota_successor_boot.anchor) ||
        !cota_successor_boot_pending_selected() || !s3_ota_target_read_facts(NULL, &deployment) ||
        !deployment.physical_binding_released || !deployment.secure_boot_facts_verified ||
        !deployment.flash_encryption_facts_verified ||
        !companion_cota_file_read(&cota_successor_boot.reader, 0U, &probe, sizeof(probe))) {
        return false;
    }
    facts->now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!companion_s3_cota_u5_health_owner_fresh(&cota_successor_boot.health,
                                                 &cota_successor_boot.health_expected,
                                                 facts->now_ms, &health, &received_at) ||
        !companion_s3_cota_u5_health_write_permissions(&health, &facts->stable_power,
                                                       &facts->u5_safe, &facts->u5_healthy) ||
        !facts->stable_power || !facts->u5_safe || !facts->u5_healthy ||
        !cota_successor_baseline_healthy(&cota_successor_boot.anchor, facts->now_ms)) {
        return false;
    }
    const companion_cota_image_t *s3 = &cota_successor_boot.manifest.images[1];
    facts->admission_revalidated = true;
    facts->session_established = true;
    facts->physical_binding_verified = true;
    facts->security_facts_verified = true;
    facts->new_pair_verified = true;
    facts->s3_candidate_running = true;
    facts->u5_candidate_running = true;
    facts->s3_healthy = true;
    facts->link_healthy = (health.healthy_mask & COMPANION_S3_COTA_U5_HEALTH_LINK_MASK) != 0U;
    facts->local_observed_at_ms = observed_at;
    facts->peer_observed_at_ms = received_at;
    facts->s3_security_counter = s3->security_counter;
    facts->u5_security_counter = health.security_counter;
    memcpy(facts->s3_image_sha256, s3->sha256, 32U);
    memcpy(facts->u5_image_sha256, health.image_sha256, 32U);
    return true;
}

static bool cota_successor_boot_pair_write_allowed(void *context) {
    if (!cota_session_owner.authenticated || cota_session_owner.legacy_session ||
        !cota_successor_boot_record_allowed(context) || !cota_successor_boot_pending_selected()) {
        return false;
    }
    return companion_s3_cota_u5_health_owner_fresh(
        &cota_successor_boot.health, &cota_successor_boot.health_expected,
        (uint32_t)(esp_timer_get_time() / 1000LL), NULL, NULL);
}

static bool cota_successor_boot_pair_ready(void) {
    const companion_s3_successor_boot_hint_t *hint = &cota_successor_boot.hint;
    companion_joint_ota_journal_snapshot_t trial;
    companion_s3_cota_decision_facts_t facts;
    if (cota_successor_joint.initialized || cota_successor_joint_nvs.initialized ||
        !cota_successor_boot_decision_facts(&facts) || !facts.link_healthy ||
        !companion_joint_ota_nvs_read_successor_trial(&hint->seed, &trial) ||
        trial.record.s3_boots != cota_successor_boot.verified_boots ||
        (trial.record.stage != COMPANION_JOINT_OTA_S3_TRIAL &&
         trial.record.stage != COMPANION_JOINT_OTA_HEALTH &&
         trial.record.stage != COMPANION_JOINT_OTA_CONFIRM)) {
        return false;
    }
    /* HEALTH records an observation at the guarded write, not lasting
     * authority. An uncertain write is reconciled by exact readback and
     * fresh health; neither path grants INSTALL or native confirmation. */
    memcpy(cota_successor_boot.session, cota_successor_boot.health.session,
           sizeof(cota_successor_boot.session));
    cota_successor_boot.record_window = true;
    bool saved = cota_successor_boot_pair_write_allowed(NULL);
    if (saved && trial.record.stage == COMPANION_JOINT_OTA_S3_TRIAL) {
        const companion_joint_ota_event_t event = {
            .transaction_id = trial.record.transaction_id,
            .sequence = trial.record.sequence + 1U,
            .kind = COMPANION_JOINT_OTA_SUCCESSOR_PAIR_READY,
            .s3_candidate_verified = true,
            .u5_candidate_verified = true,
            .new_pair_verified = true,
            .s3_healthy = true,
            .u5_healthy = facts.u5_healthy,
            .link_healthy = true,
            .stable_power = facts.stable_power,
            .u5_safe = facts.u5_safe,
        };
        saved = companion_joint_ota_nvs_restore_successor_trial(
                    &cota_successor_joint_nvs, &cota_successor_joint, &hint->seed, trial.generation,
                    cota_successor_boot_pair_write_allowed, NULL) &&
                companion_joint_ota_step(&cota_successor_joint, &event);
        companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
        cota_successor_joint = (companion_joint_ota_t){0};
    }
    if (saved) {
        saved = companion_joint_ota_nvs_read_successor_trial(&hint->seed, &trial) &&
                trial.record.s3_boots == cota_successor_boot.verified_boots;
    }
    if (saved && trial.record.stage == COMPANION_JOINT_OTA_HEALTH) {
        saved = companion_joint_ota_nvs_restore_successor_trial(
            &cota_successor_health_nvs, &cota_successor_health_joint, &hint->seed, trial.generation,
            cota_successor_boot_pair_write_allowed, NULL);
    } else if (saved && trial.record.stage == COMPANION_JOINT_OTA_CONFIRM) {
        saved = companion_joint_ota_nvs_rebind_successor_confirm(
            &cota_successor_health_nvs, &cota_successor_health_joint, &hint->seed, trial.generation,
            cota_successor_boot_pair_write_allowed, NULL);
    } else {
        saved = false;
    }
    cota_successor_boot.record_window = false;
    return saved;
}

static bool
cota_successor_decision_authorize(void *context,
                                  const uint8_t body[COMPANION_S3_COTA_DECISION_BODY_BYTES],
                                  const companion_s3_cota_decision_snapshot_t *current) {
    companion_s3_cota_decision_facts_t facts;
    return cota_successor_boot.decision_window && cota_successor_boot_pair_write_allowed(context) &&
           cota_successor_boot_decision_facts(&facts) &&
           companion_s3_cota_decision_authorized(&cota_successor_health_joint,
                                                 cota_successor_boot.decision_body, body, current,
                                                 &facts);
}

static bool cota_successor_decision_write_allowed(void *context) {
    const companion_s3_cota_decision_snapshot_t empty = {0};
    return cota_successor_decision_authorize(context, cota_successor_boot.decision_body, &empty);
}

static void cota_successor_boot_decision_commit(void) {
    companion_s3_cota_decision_nvs_t journal = {0};
    companion_s3_cota_decision_snapshot_t current;
    companion_joint_ota_journal_snapshot_t confirm;
    const uint8_t *body = cota_successor_boot.decision_body;
    if (!companion_joint_ota_nvs_read_successor_trial(&cota_successor_boot.hint.seed, &confirm) ||
        confirm.record.stage != COMPANION_JOINT_OTA_CONFIRM ||
        confirm.record.s3_boots != cota_successor_boot.verified_boots ||
        !companion_s3_cota_decision_nvs_open_successor(&journal, cota_successor_decision_authorize,
                                                       cota_successor_decision_write_allowed,
                                                       NULL)) {
        return;
    }
    cota_successor_boot.decision_window = true;
    const bool saved =
        companion_s3_cota_decision_journal_load(&journal.journal.backend, &current) &&
        cota_successor_decision_authorize(NULL, body, &current) &&
        (current.present || companion_s3_cota_decision_nvs_save(&journal, body)) &&
        companion_s3_cota_decision_nvs_read_matching(&journal, body,
                                                     cota_successor_boot.decision_digest);
    cota_successor_boot.decision_window = false;
    companion_s3_cota_decision_nvs_close(&journal);
    if (saved) {
        cota_successor_boot.decision_ready = true;
        ESP_LOGI(TAG, "COTA successor exact joint decision recorded transaction=%lu",
                 (unsigned long)cota_successor_health_joint.record.transaction_id);
    }
}

static void cota_successor_boot_health_sample(void) {
    companion_joint_ota_t *joint = &cota_successor_health_joint;
    const companion_s3_cota_u5_health_owner_t *owner = &cota_successor_boot.health;
    companion_s3_cota_decision_facts_t facts;
    companion_joint_ota_event_t event;
    if (!joint->initialized || joint->faulted) {
        return;
    }
    if (memcmp(cota_successor_boot.session, owner->session, sizeof(owner->session)) != 0) {
        joint->health_active = false;
        cota_successor_boot.last_health_sequence = 0U;
        memcpy(cota_successor_boot.session, owner->session, sizeof(owner->session));
    }
    if (!owner->valid) {
        joint->health_active = false;
        return;
    }
    const uint32_t last_sequence = cota_successor_boot.last_health_sequence;
    if (owner->sequence == last_sequence) {
        return;
    }
    if (last_sequence != 0U &&
        (uint32_t)(owner->received_at_ms - cota_successor_boot.last_health_received_ms) >
            COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS) {
        joint->health_active = false;
    }
    cota_successor_boot.last_health_sequence = owner->sequence;
    cota_successor_boot.last_health_received_ms = owner->received_at_ms;
    cota_successor_boot.record_window = true;
    (void)cota_successor_boot_decision_facts(&facts);
    if (companion_s3_cota_health_sample_event(joint, cota_successor_boot.decision_body, &facts,
                                              &event) &&
        companion_joint_ota_step(joint, &event) &&
        (joint->record.stage == COMPANION_JOINT_OTA_CONFIRM ||
         joint->record.stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY) &&
        joint->health_active &&
        (uint32_t)(event.now_ms - joint->healthy_since_ms) >= COMPANION_JOINT_OTA_HEALTH_MS &&
        !cota_successor_boot.decision_ready) {
        cota_successor_boot_decision_commit();
    }
    cota_successor_boot.record_window = false;
}

static void cota_successor_boot_rescan(void) {
    companion_cota_file_reader_close(&cota_successor_boot.reader);
    companion_s3_cota_u5_health_owner_invalidate(&cota_successor_boot.health);
    if (cota_successor_boot.decision.pending || cota_successor_boot.decision_snapshot.pending) {
        companion_s3_cota_session_owner_invalidate(&cota_session_owner);
    }
    companion_s3_cota_u5_decision_owner_invalidate(&cota_successor_boot.decision);
    companion_s3_cota_u5_snapshot_owner_invalidate(&cota_successor_boot.decision_snapshot);
    cota_successor_boot.health.initialized = false;
    companion_joint_ota_nvs_close(&cota_successor_health_nvs);
    cota_successor_health_joint = (companion_joint_ota_t){0};
    cota_successor_boot.health_logged = false;
    cota_successor_boot.decision_ready = false;
    cota_successor_boot.decision_peer_logged = false;
    cota_successor_boot.last_health_sequence = 0U;
    cota_successor_boot.scan_attempts = 0U;
    cota_successor_boot.finished = false;
}

static bool cota_successor_snapshot_produce(uint32_t transaction,
                                            companion_s3_cota_snapshot_t *snapshot) {
    const companion_s3_successor_boot_hint_t *hint = &cota_successor_boot.hint;
    const companion_cota_successor_anchor_t *anchor = &cota_successor_boot.anchor;
    const companion_cota_image_t *image = &cota_successor_boot.manifest.images[1];
    const esp_partition_t *candidate = cota_successor_other_slot(cota_successor_boot.source);
    companion_s3_ota_target_facts_t deployment;
    uint8_t probe;
    if (!cota_successor_boot.finished || cota_successor_boot.verified_boots == 0U ||
        transaction != hint->seed.transaction_id || candidate == NULL ||
        !cota_session_owner.authenticated || cota_session_owner.legacy_session ||
        !cota_joint_storage_ready() || !cota_successor_predecessor_current(anchor) ||
        !cota_successor_boot_pending_selected() || !s3_ota_target_read_facts(NULL, &deployment) ||
        !deployment.physical_binding_released || !deployment.secure_boot_facts_verified ||
        !deployment.flash_encryption_facts_verified ||
        !companion_cota_file_read(&cota_successor_boot.reader, 0U, &probe, sizeof(probe))) {
        return false;
    }
    companion_s3_cota_trusted_facts_t facts = {
        .secure_boot_enabled = true,
        .flash_encryption_enabled = true,
        .flash_encryption_release = true,
        .boot_slot = (uint8_t)(candidate->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0),
        .trial_attempts = cota_successor_boot.verified_boots,
        .security_counter = image->security_counter,
        .rollback_floor = anchor->rollback_floor[1],
        .trust_epoch = anchor->trust_epoch,
        .active_transaction = transaction,
        .observed_timestamp_ms = (uint64_t)esp_timer_get_time() / 1000ULL,
        .hardware = image->hardware,
        .version = image->to_version,
        .decision_present = cota_successor_boot.decision_ready,
        .active = true,
        .candidate_running = true,
    };
    memcpy(facts.image_sha256, image->sha256, 32U);
    memcpy(facts.trust_sha256, anchor->trust_sha256, 32U);
    memcpy(facts.active_package_sha256, hint->package_sha256, 32U);
    if (facts.decision_present) {
        memcpy(facts.durable_decision_sha256, cota_successor_boot.decision_digest, 32U);
    }
    return companion_s3_cota_trusted_facts_build(&facts, snapshot);
}

static void cota_successor_boot_health_bind(const uint8_t digest[32]) {
    const companion_cota_image_t *image = &cota_successor_boot.manifest.images[0];
    companion_s3_cota_u5_health_expected_t *expected = &cota_successor_boot.health_expected;
    *expected = (companion_s3_cota_u5_health_expected_t){
        .transaction = cota_successor_boot.hint.seed.transaction_id,
        .security_counter = image->security_counter,
        .rollback_floor = cota_successor_boot.anchor.rollback_floor[0],
        .phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE,
    };
    memcpy(expected->package_sha256, cota_successor_boot.hint.package_sha256, 32U);
    memcpy(expected->image_sha256, image->sha256, 32U);
    memcpy(expected->preparation_sha256, digest, 32U);
    (void)companion_s3_cota_u5_health_owner_init(&cota_successor_boot.health, &cota_session_owner,
                                                 COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
    (void)companion_s3_cota_u5_decision_owner_init(
        &cota_successor_boot.decision, &cota_session_owner, COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
    (void)companion_s3_cota_u5_snapshot_owner_init(&cota_successor_boot.decision_snapshot,
                                                   &cota_session_owner,
                                                   COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
}

static bool cota_successor_boot_decision_poll(bool start_allowed, uint32_t now_ms) {
    companion_s3_cota_u5_decision_owner_t *decision = &cota_successor_boot.decision;
    companion_s3_cota_u5_snapshot_owner_t *snapshot = &cota_successor_boot.decision_snapshot;
    const companion_cota_image_t *image = &cota_successor_boot.manifest.images[0];
    const companion_cota_successor_anchor_t *anchor = &cota_successor_boot.anchor;
    const uint8_t *body = cota_successor_boot.decision_body;
    const uint8_t *digest = cota_successor_boot.decision_digest;
    if (!cota_successor_boot.decision_ready || !decision->initialized || !snapshot->initialized) {
        return false;
    }
    const bool was_pending = decision->pending;
    if (!companion_s3_cota_u5_decision_owner_poll(decision, now_ms)) {
        return false;
    }
    if (was_pending) {
        return true;
    }
    if (companion_s3_cota_u5_decision_owner_response_verified(decision, body, digest)) {
        companion_s3_cota_u5_snapshot_expected_t expected = {
            .transaction = decision->transaction,
            .trust_epoch = anchor->trust_epoch,
            .rollback_floor = anchor->rollback_floor[0],
            .source_counter = anchor->rollback_floor[0],
            .candidate_counter = image->security_counter,
            .phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE,
            .require_decision = true,
        };
        if (strlen(image->hardware) >= sizeof(expected.hardware) ||
            strlen(image->from_version) >= sizeof(expected.source_version) ||
            strlen(image->to_version) >= sizeof(expected.candidate_version)) {
            return false;
        }
        strcpy(expected.hardware, image->hardware);
        strcpy(expected.source_version, image->from_version);
        strcpy(expected.candidate_version, image->to_version);
        memcpy(expected.package_sha256, cota_successor_boot.hint.package_sha256, 32U);
        memcpy(expected.trust_sha256, anchor->trust_sha256, 32U);
        memcpy(expected.source_sha256, anchor->source_sha256[0], 32U);
        memcpy(expected.candidate_sha256, image->sha256, 32U);
        memcpy(expected.decision_sha256, digest, 32U);
        const bool snapshot_pending = snapshot->pending;
        if (!companion_s3_cota_u5_snapshot_owner_poll(snapshot, &expected, now_ms)) {
            return false;
        }
        if (companion_s3_cota_u5_decision_owner_peer_proven(decision, body, digest, snapshot,
                                                            &expected, now_ms)) {
            if (!cota_successor_boot.decision_peer_logged) {
                cota_successor_boot.decision_peer_logged = true;
                ESP_LOGI(TAG, "COTA successor U5 durable DECIDE verified transaction=%lu",
                         (unsigned long)expected.transaction);
            }
            return false;
        }
        return snapshot_pending || (start_allowed && companion_s3_cota_u5_snapshot_owner_start(
                                                         snapshot, &expected, now_ms));
    }
    if (!start_allowed || decision->acknowledged ||
        companion_s3_cota_session_owner_state(&cota_session_owner) !=
            COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        (decision->requested &&
         now_ms - decision->requested_at_ms < COMPANION_S3_COTA_U5_DECISION_RETRY_MS)) {
        return false;
    }
    companion_s3_cota_decision_nvs_t journal = {0};
    companion_s3_cota_decision_snapshot_t current;
    uint8_t readback[32];
    if (!companion_s3_cota_decision_nvs_open_successor(&journal, cota_successor_decision_authorize,
                                                       cota_successor_decision_write_allowed,
                                                       NULL)) {
        return false;
    }
    companion_s3_cota_decision_facts_t facts;
    const bool authorized =
        companion_s3_cota_decision_journal_load(&journal.journal.backend, &current) &&
        current.present && companion_s3_cota_decision_nvs_read_matching(&journal, body, readback) &&
        memcmp(readback, digest, sizeof(readback)) == 0 &&
        cota_successor_boot_decision_facts(&facts) &&
        companion_s3_cota_decision_authorized(&cota_successor_health_joint, body, body, &current,
                                              &facts);
    companion_s3_cota_decision_nvs_close(&journal);
    return authorized &&
           companion_s3_cota_u5_decision_owner_start(decision, body, digest, facts.now_ms);
}

static void cota_successor_boot_health_poll(bool start_allowed, uint32_t now_ms) {
    companion_s3_cota_u5_health_owner_t *owner = &cota_successor_boot.health;
    const companion_s3_cota_u5_health_expected_t *expected = &cota_successor_boot.health_expected;
    if (!sd_storage_backend.mounted) {
        if (owner->initialized) {
            companion_cota_file_reader_close(&cota_successor_boot.reader);
        }
        start_allowed = false;
    }
    if (!owner->initialized ||
        !companion_s3_cota_u5_health_owner_poll(owner, start_allowed ? expected : NULL, now_ms)) {
        cota_successor_health_joint.health_active = false;
        if (!owner->initialized || cota_successor_boot.reader.file != NULL) {
            return;
        }
    }
    if (cota_successor_boot.reader.file == NULL && !owner->pending) {
        cota_successor_boot_rescan();
        return;
    }
    if (!start_allowed || !cota_pair_record.ready ||
        cota_pair_record.record.generation != cota_successor_boot.anchor.pair_generation ||
        memcmp(cota_pair_record.record.key_id, cota_successor_boot.anchor.pair_key_id,
               sizeof(cota_successor_boot.anchor.pair_key_id)) != 0) {
        cota_successor_health_joint.health_active = false;
        return;
    }
    if (owner->pending || !cota_joint_storage_ready()) {
        /* A request in flight is not a failed sample. The coordinator bounds
         * the gap; a session change above still discards the whole window. */
        return;
    }
    if (!cota_successor_boot.health_logged &&
        (int32_t)(now_ms - cota_successor_boot.retry_at_ms) >= 0 &&
        companion_s3_cota_u5_health_owner_fresh(owner, expected, now_ms, NULL, NULL)) {
        cota_successor_boot.retry_at_ms = now_ms + COMPANION_S3_SUCCESSOR_BOOT_RETRY_MS;
        if (cota_successor_boot_pair_ready()) {
            cota_successor_boot.health_logged = true;
            ESP_LOGI(TAG, "COTA successor paired HEALTH recorded transaction=%lu",
                     (unsigned long)expected->transaction);
        }
    }
    if (cota_successor_boot.health_logged) {
        cota_successor_boot_health_sample();
        if (cota_successor_health_joint.faulted) {
            cota_successor_boot_rescan();
            return;
        }
    }
    if (cota_successor_boot_decision_poll(start_allowed, now_ms)) {
        return;
    }
    (void)companion_s3_cota_u5_health_owner_start(owner, expected, now_ms);
}

static void cota_successor_boot_poll(void) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint8_t raw[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    if (cota_successor_boot.finished) {
        return;
    }
    if (!cota_successor_boot.verifier.active && !cota_successor_boot.package_verified) {
        companion_s3_cota_u5_snapshot_expected_t predecessor;
        const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        if (!companion_s3_successor_boot_scan_due(cota_successor_boot.scan_attempts,
                                                  cota_successor_boot.retry_at_ms, now_ms) ||
            !cota_file_store_ready || !sd_storage_backend.mounted || !cota_pair_record.ready ||
            !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
            companion_s3_cota_session_owner_state(&cota_session_owner) !=
                COMPANION_S3_COTA_SESSION_ESTABLISHED ||
            !cota_u5_snapshot_build_expected(&predecessor, true)) {
            return;
        }
        ++cota_successor_boot.scan_attempts;
        cota_successor_boot.retry_at_ms = now_ms + COMPANION_S3_SUCCESSOR_BOOT_RETRY_MS;
        if (!cota_successor_preparation_read(NULL, raw, sizeof(raw))) {
            return;
        }
        if (!companion_s3_successor_boot_hint(raw, cota_successor_hash,
                                              &cota_successor_boot.hint) ||
            predecessor.transaction == UINT32_MAX ||
            cota_successor_boot.hint.seed.transaction_id != predecessor.transaction + 1U) {
            cota_successor_boot.finished = true;
            return;
        }
        if (!companion_joint_ota_nvs_read_successor_trial(&cota_successor_boot.hint.seed,
                                                          &cota_successor_boot.trial)) {
            return;
        }
        companion_cota_policy_t policy;
        companion_cota_file_id_t package = {.bytes = cota_successor_boot.hint.package_bytes};
        memcpy(package.sha256, cota_successor_boot.hint.package_sha256, 32U);
        if (!cota_successor_boot_anchor(&predecessor, &policy) ||
            !companion_cota_file_reader_open(&cota_file_store, &package,
                                             &cota_successor_boot.reader) ||
            companion_cota_successor_package_verifier_begin(
                &cota_successor_boot.verifier, companion_cota_file_read,
                &cota_successor_boot.reader, package.bytes, package.sha256, &policy,
                &cota_successor_boot.anchor, &cota_successor_boot.workspace) != COMPANION_COTA_OK) {
            companion_cota_file_reader_close(&cota_successor_boot.reader);
            ESP_LOGW(TAG, "COTA successor trial: signed package or predecessor unavailable");
            return;
        }
        memcpy(cota_successor_boot.session, session, sizeof(session));
        return;
    }
    if (!sd_storage_backend.mounted ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        memcmp(session, cota_successor_boot.session, sizeof(session)) != 0) {
        companion_cota_package_verifier_abort(&cota_successor_boot.verifier);
        companion_cota_file_reader_close(&cota_successor_boot.reader);
        cota_successor_boot.package_verified = false;
        cota_successor_boot.retry_at_ms =
            (uint32_t)(esp_timer_get_time() / 1000LL) + COMPANION_S3_SUCCESSOR_BOOT_RETRY_MS;
        return;
    }
    if (!cota_successor_boot.package_verified) {
        const companion_cota_result_t verified = companion_cota_package_verifier_step(
            &cota_successor_boot.verifier, &cota_successor_boot.package_verified,
            &cota_successor_boot.manifest);
        if (verified != COMPANION_COTA_OK) {
            companion_cota_package_verifier_abort(&cota_successor_boot.verifier);
            companion_cota_file_reader_close(&cota_successor_boot.reader);
            cota_successor_boot.retry_at_ms =
                (uint32_t)(esp_timer_get_time() / 1000LL) + COMPANION_S3_SUCCESSOR_BOOT_RETRY_MS;
            ESP_LOGW(TAG, "COTA successor trial: signed package scan failed result=%u",
                     (unsigned)verified);
            return;
        }
        if (!cota_successor_boot.package_verified) {
            return;
        }
    }
    if (!cota_joint_storage_ready()) {
        return;
    }
    cota_successor_boot.package_verified = false;
    companion_joint_ota_journal_snapshot_t trial;
    companion_s3_successor_boot_state_t state = COMPANION_S3_SUCCESSOR_BOOT_REFUSED;
    uint8_t measured_boots = 0U;
    if (cota_successor_predecessor_current(&cota_successor_boot.anchor) &&
        cota_successor_preparation_read(NULL, raw, sizeof(raw)) &&
        companion_s3_successor_boot_preparation_matches(
            raw, &cota_successor_boot.hint, &cota_successor_boot.anchor,
            &cota_successor_boot.manifest, cota_successor_hash) &&
        companion_joint_ota_nvs_read_successor_trial(&cota_successor_boot.hint.seed, &trial) &&
        trial.generation == cota_successor_boot.trial.generation) {
        state = cota_successor_boot_measure(&measured_boots);
    }
    cota_successor_boot.retry_at_ms =
        (uint32_t)(esp_timer_get_time() / 1000LL) + COMPANION_S3_SUCCESSOR_BOOT_RETRY_MS;
    bool recorded = false;
    if (companion_s3_successor_boot_source_settled(state) &&
        trial.record.stage == COMPANION_JOINT_OTA_CONFIRM) {
        /* Native and peer decision readback must reconcile a cold CONFIRM.
         * The old health window cannot authorize either confirmation. */
        cota_successor_boot.finished = true;
        companion_cota_file_reader_close(&cota_successor_boot.reader);
        ESP_LOGW(TAG, "COTA successor cold CONFIRM needs reconciliation tx=%lu boot_state=%u",
                 (unsigned long)cota_successor_boot.hint.seed.transaction_id, (unsigned)state);
        return;
    }
    if (state == COMPANION_S3_SUCCESSOR_BOOT_PENDING) {
        const bool paired = trial.record.stage == COMPANION_JOINT_OTA_HEALTH ||
                            trial.record.stage == COMPANION_JOINT_OTA_CONFIRM;
        recorded = paired || cota_successor_boot_record(measured_boots);
        if (recorded) {
            cota_successor_boot.verified_boots =
                paired ? measured_boots : cota_successor_joint.record.s3_boots;
            companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
            cota_successor_joint = (companion_joint_ota_t){0};
            memcpy(cota_successor_boot.decision_body,
                   raw + COMPANION_COTA_SUCCESSOR_PREPARE_BODY_OFFSET,
                   sizeof(cota_successor_boot.decision_body));
            cota_successor_boot_health_bind(raw + COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET);
        }
    } else if (companion_s3_successor_boot_source_settled(state)) {
        recorded = trial.record.stage == COMPANION_JOINT_OTA_ROLLBACK ||
                   cota_successor_boot_begin_rollback(measured_boots);
    }
    if (!recorded || state != COMPANION_S3_SUCCESSOR_BOOT_PENDING) {
        companion_cota_file_reader_close(&cota_successor_boot.reader);
    }
    /* A cold scan must not restart a selected slot or recreate INSTALL. */
    cota_successor_boot.finished = recorded || state == COMPANION_S3_SUCCESSOR_BOOT_SOURCE_SELECTED;
    ESP_LOGI(TAG, "COTA successor trial readback transaction=%lu boot_state=%u recorded=%u",
             (unsigned long)cota_successor_boot.hint.seed.transaction_id, (unsigned)state,
             (unsigned)recorded);
}

static bool cota_successor_install_facts(const companion_s3_session_grant_t *administrator,
                                         companion_s3_cota_install_facts_t *facts) {
    const companion_joint_ota_record_t *record = &cota_successor_joint.record;
    const companion_cota_read_service_t *reader = &cota_successor_read_service;
    const companion_cota_file_id_t *package = &cota_first_request.package;
    const companion_s3_session_check_t selected =
        cota_successor_transfer_authority((uint32_t)(esp_timer_get_time() / 1000LL));
    if ((selected != COMPANION_S3_SESSION_CHECK_CURRENT &&
         selected != COMPANION_S3_SESSION_CHECK_BUSY) ||
        !cota_successor_install_ready || !cota_successor_joint.initialized ||
        cota_successor_joint.faulted || !cota_successor_staging.initialized ||
        cota_successor_staging.state == COMPANION_S3_OTA_TARGET_FAULT ||
        !sd_storage_backend.mounted || reader->reader.file == NULL ||
        reader->transaction != record->transaction_id ||
        record->transaction_id != cota_successor_anchor.transaction ||
        reader->package.bytes != package->bytes ||
        memcmp(reader->package.sha256, package->sha256, 32U) != 0 ||
        memcmp(reader->session, cota_successor_session, sizeof(reader->session)) != 0 ||
        memcmp(record->manifest_sha256, cota_successor_manifest.manifest_sha256, 32U) != 0) {
        return false;
    }
    facts->identity.transaction_id = record->transaction_id;
    /* A successor preparation is immutable for this anchor and digest. */
    facts->identity.admission_generation = 1U;
    facts->identity.policy_epoch = cota_successor_anchor.trust_epoch;
    facts->identity.package_bytes = package->bytes;
    memcpy(facts->identity.package_sha256, package->sha256, 32U);
    memcpy(facts->identity.manifest_sha256, record->manifest_sha256, 32U);
    memcpy(facts->identity.admission_sha256, cota_successor_prepare_digest, 32U);
    memcpy(facts->identity.policy_sha256, cota_successor_anchor.trust_sha256, 32U);
    facts->stage = record->stage;
    facts->same_staging_backend =
        cota_successor_staging.transaction_id == record->transaction_id &&
        memcmp(cota_successor_staging.manifest_sha256, record->manifest_sha256, 32U) == 0 &&
        (companion_s3_ota_target_stage_in_progress(&cota_successor_staging) ||
         cota_successor_staging.state == COMPANION_S3_OTA_TARGET_READY ||
         cota_successor_staging.state == COMPANION_S3_OTA_TARGET_ACTIVATED);
    facts->successor_activation =
        record->s3_boots == 0U &&
        (cota_successor_staging.state == COMPANION_S3_OTA_TARGET_READY ||
         cota_successor_staging.state == COMPANION_S3_OTA_TARGET_ACTIVATED);
    facts->admission_current = true;
    facts->session_established = true;
    facts->administrator = selected == COMPANION_S3_SESSION_CHECK_BUSY
                               ? selected
                               : companion_s3_lan_http_server_check_session(administrator, true);
    return true;
}

static bool cota_successor_preparation_write(void *context, const uint8_t *record, size_t length) {
    nvs_handle_t handle;
    if (!cota_successor_predecessor_current(context) ||
        cota_successor_transfer_authority((uint32_t)(esp_timer_get_time() / 1000LL)) !=
            COMPANION_S3_SESSION_CHECK_CURRENT ||
        nvs_open("cota_successor", NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    const bool ok =
        nvs_set_blob(handle, "prepare", record, length) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}

static bool cota_successor_encode_preparation(uint8_t *record) {
    const companion_cota_manifest_t *manifest = &cota_successor_manifest;
    const companion_cota_image_t *u5 = &manifest->images[0];
    const companion_cota_image_t *s3 = &manifest->images[1];
    return companion_cota_successor_preparation_encode(
        &cota_successor_anchor, manifest->release_id, cota_first_request.package.bytes,
        cota_first_request.package.sha256, manifest->manifest_sha256, u5->sha256, s3->sha256,
        u5->bytes, s3->bytes, u5->security_counter, s3->security_counter, cota_successor_hash,
        record);
}

static companion_joint_ota_record_t cota_successor_joint_candidate(void) {
    companion_joint_ota_record_t candidate = {.transaction_id = cota_successor_anchor.transaction,
                                              .stage = COMPANION_JOINT_OTA_VERIFIED};
    memcpy(candidate.manifest_sha256, cota_successor_manifest.manifest_sha256,
           sizeof(candidate.manifest_sha256));
    return candidate;
}

static bool cota_successor_prepare_local(bool read_only) {
    uint8_t record[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    /* The current predecessor requires opened, encrypted admission/trust stores. */
    if (!cota_successor_predecessor_current(&cota_successor_anchor) ||
        !cota_successor_encode_preparation(record) ||
        !companion_cota_successor_preparation_ensure(
            record, cota_successor_hash, cota_successor_preparation_read,
            read_only ? NULL : cota_successor_preparation_write, &cota_successor_anchor)) {
        return false;
    }
    memcpy(cota_successor_prepare_digest, record + COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET,
           sizeof(cota_successor_prepare_digest));
    return true;
}

static companion_s3_ota_target_gate_t cota_successor_write_gate(void *context, bool activating);

static bool cota_successor_joint_write_allowed(void *context) {
    const uint8_t stack_probe = 0U;
    if (cota_successor_install_window) {
        return esp_ptr_internal(&stack_probe) &&
               cota_successor_predecessor_current(&cota_successor_anchor) &&
               cota_successor_write_gate(context, false) == COMPANION_S3_OTA_GATE_ALLOWED;
    }
    return cota_successor_peer_prepared_window && esp_ptr_internal(&stack_probe) &&
           cota_successor_predecessor_current(&cota_successor_anchor) &&
           cota_successor_transfer_authority((uint32_t)(esp_timer_get_time() / 1000LL)) ==
               COMPANION_S3_SESSION_CHECK_CURRENT;
}

static companion_joint_ota_successor_seed_t cota_successor_seed_joint(void) {
    uint8_t expected[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    uint8_t stored[COMPANION_COTA_SUCCESSOR_PREPARE_RECORD_BYTES];
    if ((cota_successor_joint.initialized &&
         cota_successor_joint.record.stage != COMPANION_JOINT_OTA_VERIFIED &&
         cota_successor_joint.record.stage != COMPANION_JOINT_OTA_WAIT_POWER) ||
        !cota_successor_encode_preparation(expected) ||
        memcmp(expected + COMPANION_COTA_SUCCESSOR_PREPARE_DIGEST_OFFSET,
               cota_successor_prepare_digest, sizeof(cota_successor_prepare_digest)) != 0 ||
        !cota_successor_preparation_read(NULL, stored, sizeof(stored)) ||
        memcmp(expected, stored, sizeof(expected)) != 0) {
        return COMPANION_JOINT_OTA_SUCCESSOR_REFUSED;
    }
    const companion_joint_ota_record_t candidate = cota_successor_joint_candidate();
    companion_joint_ota_nvs_close(&cota_successor_joint_nvs);
    cota_successor_joint = (companion_joint_ota_t){0};
    cota_successor_peer_prepared_window = true;
    const companion_joint_ota_successor_seed_t result = companion_joint_ota_nvs_seed_successor(
        &cota_successor_joint_nvs, &cota_successor_joint, &candidate,
        cota_successor_prepare_read_only, cota_successor_joint_write_allowed, NULL);
    cota_successor_peer_prepared_window = false;
    return result;
}

static companion_s3_cota_u5_health_expected_t cota_successor_health_expected(void) {
    const companion_cota_image_t *image = &cota_successor_manifest.images[0];
    companion_s3_cota_u5_health_expected_t expected = {
        .transaction = cota_successor_anchor.transaction,
        .security_counter = image->security_counter,
        .rollback_floor = cota_successor_anchor.rollback_floor[0],
        .phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE,
    };
    memcpy(expected.package_sha256, cota_first_request.package.sha256, 32U);
    memcpy(expected.image_sha256, image->sha256, 32U);
    memcpy(expected.preparation_sha256, cota_successor_prepare_digest, 32U);
    return expected;
}

static companion_s3_ota_target_gate_t cota_successor_peer_gate(uint32_t now_ms) {
    const companion_s3_cota_u5_health_expected_t expected = cota_successor_health_expected();
    companion_s3_cota_u5_health_t health;
    bool power, safe, healthy;
    if (!companion_s3_cota_u5_health_owner_fresh(&cota_successor_health_owner, &expected, now_ms,
                                                 &health, NULL)) {
        return COMPANION_S3_OTA_GATE_WAIT_PEER;
    }
    if (companion_s3_cota_u5_health_write_permissions(&health, &power, &safe, &healthy) && power &&
        safe && healthy) {
        return COMPANION_S3_OTA_GATE_ALLOWED;
    }
    if (COMPANION_COTA_USB_BOARD_ONLY &&
        health.valid_mask == COMPANION_S3_COTA_U5_HEALTH_FACT_MASK &&
        health.healthy_mask ==
            (COMPANION_S3_COTA_U5_HEALTH_FACT_MASK & ~COMPANION_S3_COTA_U5_HEALTH_SCHEDULER_MASK)) {
        return COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER;
    }
    return COMPANION_S3_OTA_GATE_PEER_UNSAFE;
}

static bool cota_successor_local_healthy(void) {
    const companion_cota_read_service_t *service = &cota_successor_read_service;
    const companion_cota_file_id_t *package = &cota_first_request.package;
    uint8_t probe;
    if (!sd_storage_backend.mounted || service->transaction != cota_successor_anchor.transaction ||
        service->package.bytes != package->bytes ||
        memcmp(service->package.sha256, package->sha256, 32U) != 0 ||
        memcmp(service->session, cota_successor_session, sizeof(service->session)) != 0 ||
        !cota_image_sender_read(&cota_successor_read_service, 0U, &probe, sizeof(probe))) {
        return false;
    }
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (cota_successor_transfer_authority(now_ms) != COMPANION_S3_SESSION_CHECK_CURRENT ||
        cota_successor_peer_gate(now_ms) != COMPANION_S3_OTA_GATE_ALLOWED) {
        return false;
    }
    return cota_successor_baseline_healthy(&cota_successor_anchor, now_ms);
}

static companion_s3_ota_target_gate_t cota_successor_write_gate(void *context, bool activating) {
    companion_s3_ota_target_facts_t deployment;
    (void)context;
    const companion_joint_ota_stage_t stage = cota_successor_joint.record.stage;
    if (!cota_successor_health_active || cota_successor_joint.faulted ||
        (activating
             ? (stage != COMPANION_JOINT_OTA_S3_TRIAL || cota_successor_joint.record.s3_boots != 0U)
             : (stage != COMPANION_JOINT_OTA_WAIT_POWER &&
                !(cota_successor_install_window && stage == COMPANION_JOINT_OTA_VERIFIED)))) {
        return COMPANION_S3_OTA_GATE_STATE_REJECTED;
    }
    if (!s3_ota_target_read_facts(NULL, &deployment) || !deployment.physical_binding_released ||
        !deployment.secure_boot_facts_verified || !deployment.flash_encryption_facts_verified) {
        return COMPANION_S3_OTA_GATE_DEPLOYMENT_REJECTED;
    }
    if (!cota_install_authorized((uint32_t)(esp_timer_get_time() / 1000LL))) {
        return cota_install_owner.active ? COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION
                                         : COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED;
    }
    if (activating && (!cota_successor_predecessor_current(&cota_successor_anchor) ||
                       !cota_successor_local_healthy())) {
        return COMPANION_S3_OTA_GATE_WAIT_PEER;
    }
    return cota_successor_peer_gate((uint32_t)(esp_timer_get_time() / 1000LL));
}

static void cota_successor_power_ready(void) {
    if (!cota_successor_local_healthy()) {
        return;
    }
    cota_successor_install_window = true;
    const bool allowed = cota_successor_joint_write_allowed(NULL);
    const companion_s3_cota_coordinator_facts_t facts = {
        .transaction_id = cota_successor_anchor.transaction,
        .now_ms = (uint32_t)(esp_timer_get_time() / 1000LL),
        .authorized = allowed,
        .u5_safe = allowed,
        .stable_power = allowed,
        .old_pair_verified = allowed,
        .s3_candidate_verified = true,
        .u5_candidate_verified = true,
    };
    companion_joint_ota_event_t event;
    const bool commit = companion_s3_cota_power_ready_event(&cota_successor_joint, &facts, &event);
    const bool saved = !commit || companion_joint_ota_step(&cota_successor_joint, &event);
    cota_successor_install_window = false;
    if (!saved) {
        cota_first_selection_cancel("successor POWER_READY commit failed");
    }
}

static void cota_successor_activation_poll(void) {
    if (cota_successor_write_gate(NULL, true) != COMPANION_S3_OTA_GATE_ALLOWED) {
        return;
    }
    if (cota_successor_staging.state == COMPANION_S3_OTA_TARGET_READY) {
        const companion_s3_ota_target_result_t selected =
            companion_s3_ota_target_activate(&cota_successor_staging, &cota_successor_joint);
        if (!selected.accepted && selected.reason != COMPANION_S3_OTA_TARGET_WAIT_GATE &&
            selected.gate_reason != COMPANION_S3_OTA_GATE_PEER_UNSAFE) {
            cota_first_selection_cancel("successor boot slot selection failed");
        }
        return;
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    esp_ota_img_states_t state;
    if (cota_successor_staging.state != COMPANION_S3_OTA_TARGET_ACTIVATED || running == NULL ||
        selected == NULL || cota_successor_staging.partition == NULL ||
        selected->address != cota_successor_staging.partition->address ||
        selected->address == running->address ||
        esp_ota_get_state_partition(selected, &state) != ESP_OK || state != ESP_OTA_IMG_NEW ||
        cota_successor_write_gate(NULL, true) != COMPANION_S3_OTA_GATE_ALLOWED) {
        return;
    }
    /* Native PENDING_VERIFY, not selection or restart, records S3_BOOT. */
    ESP_LOGI(TAG, "COTA successor restarting into measured candidate tx=%lu",
             (unsigned long)cota_successor_joint.record.transaction_id);
    esp_restart();
}

static void cota_successor_staging_poll(void) {
    if (companion_s3_cota_session_owner_state(&cota_session_owner) !=
        COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return;
    }
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!cota_install_authorized(now_ms)) {
        if (!cota_install_owner.active &&
            companion_s3_ota_target_stage_in_progress(&cota_successor_staging)) {
            cota_first_selection_cancel("successor install grant lost during staging");
        }
        return;
    }
    if (cota_successor_joint.record.stage == COMPANION_JOINT_OTA_VERIFIED) {
        if (!cota_successor_predecessor_current(&cota_successor_anchor)) {
            cota_first_selection_cancel("successor predecessor changed before install");
            return;
        }
        cota_successor_install_window = true;
        const bool allowed =
            cota_successor_write_gate(NULL, false) == COMPANION_S3_OTA_GATE_ALLOWED;
        const companion_s3_cota_coordinator_facts_t facts = {
            .transaction_id = cota_successor_anchor.transaction,
            .now_ms = (uint32_t)(esp_timer_get_time() / 1000LL),
            .authorized = allowed,
            .stable_power = allowed,
            .u5_safe = allowed,
            .old_pair_verified =
                true, /* Measured at selection; protected lineage rechecked above. */
            .s3_candidate_verified = true,
            .u5_candidate_verified = true,
        };
        companion_joint_ota_event_t event;
        const bool commit = companion_s3_cota_install_event(&cota_successor_joint, &facts, &event);
        const bool saved = !commit || companion_joint_ota_step(&cota_successor_joint, &event);
        cota_successor_install_window = false;
        if (!saved) {
            cota_first_selection_cancel("successor install coordinator commit failed");
        }
        return;
    }
    if (cota_successor_joint.record.stage == COMPANION_JOINT_OTA_S3_TRIAL) {
        cota_successor_activation_poll();
        return;
    }
    if (cota_successor_joint.record.stage == COMPANION_JOINT_OTA_WAIT_POWER &&
        cota_successor_staging.state == COMPANION_S3_OTA_TARGET_READY) {
        cota_successor_power_ready();
        return;
    }
    companion_s3_ota_target_result_t result;
    if (cota_successor_staging.state == COMPANION_S3_OTA_TARGET_IDLE) {
        if (!cota_successor_predecessor_current(&cota_successor_anchor)) {
            cota_first_selection_cancel("successor predecessor changed before staging");
            return;
        }
        const companion_cota_file_id_t *package = &cota_first_request.package;
        result = companion_s3_ota_target_stage_begin_successor(
            &cota_successor_staging, &cota_successor_joint, cota_image_sender_read,
            &cota_successor_read_service, package->bytes, package->sha256,
            &cota_first_source.policy, &cota_successor_anchor, &cota_admission_workspace);
        if (result.gate_reason == COMPANION_S3_OTA_GATE_PEER_UNSAFE) {
            return; /* No Flash operation has started; wait for a passing sample. */
        }
    } else if (companion_s3_ota_target_stage_in_progress(&cota_successor_staging)) {
        result = companion_s3_ota_target_stage_step(&cota_successor_staging, &cota_successor_joint);
        if (result.accepted && cota_successor_staging.state == COMPANION_S3_OTA_TARGET_READY) {
            ESP_LOGI(TAG,
                     "COTA successor inactive S3 image verified transaction=%lu; not activated",
                     (unsigned long)cota_successor_anchor.transaction);
        }
    } else {
        return;
    }
    if (!result.accepted && result.reason != COMPANION_S3_OTA_TARGET_WAIT_GATE) {
        ESP_LOGW(TAG, "COTA successor staging rejected reason=%u package=%u gate=%u",
                 (unsigned)result.reason, (unsigned)result.package_reason,
                 (unsigned)result.gate_reason);
        cota_first_selection_cancel("successor staging rejected");
    }
}

static void cota_successor_health_poll(uint32_t now_ms) {
    const companion_s3_cota_u5_health_expected_t expected = cota_successor_health_expected();
    if (cota_successor_first_health_expired(now_ms) ||
        !companion_s3_cota_u5_health_owner_poll(&cota_successor_health_owner, &expected, now_ms)) {
        cota_first_selection_cancel("successor trial HEALTH unavailable");
        return;
    }
    if (!cota_successor_install_ready &&
        cota_successor_peer_gate(now_ms) == COMPANION_S3_OTA_GATE_ALLOWED) {
        cota_successor_install_ready = true;
        cota_successor_install_ready_ms = now_ms;
        ESP_LOGI(TAG, "COTA successor trial HEALTH matched transaction=%lu; waiting for INSTALL",
                 (unsigned long)expected.transaction);
    }
    if (cota_successor_install_ready) {
        cota_successor_staging_poll();
    }
    if (cota_successor_health_active) {
        (void)companion_s3_cota_u5_health_owner_start(&cota_successor_health_owner, &expected,
                                                      (uint32_t)(esp_timer_get_time() / 1000LL));
    }
}

static void cota_successor_transfer_poll(uint32_t now_ms) {
    const uint32_t transaction = cota_successor_anchor.transaction;
    const companion_cota_file_id_t *package = &cota_first_request.package;
    const companion_s3_session_check_t admin = cota_successor_transfer_authority(now_ms);
    if (admin != COMPANION_S3_SESSION_CHECK_CURRENT) {
        if (admin != COMPANION_S3_SESSION_CHECK_BUSY) {
            cota_first_selection_cancel("successor transfer expired or authority lost");
        }
        return;
    }
    if (cota_successor_health_active) {
        cota_successor_health_poll(now_ms);
        return;
    }
    const companion_s3_cota_session_state_t state =
        companion_s3_cota_session_owner_state(&cota_session_owner);
    if (cota_successor_reply_pending) {
        if (state != COMPANION_S3_COTA_SESSION_RESPONSE_READY) {
            return;
        }
        companion_s3_cota_frame_t reply;
        size_t length;
        if (!companion_s3_cota_session_owner_take_response(&cota_session_owner, cota_successor_wire,
                                                           sizeof(cota_successor_wire), &length) ||
            !companion_s3_cota_decode(cota_successor_wire, length, &reply) ||
            reply.operation != COMPANION_S3_COTA_OP_SNAPSHOT || reply.transaction != transaction ||
            reply.flags != 1U) {
            cota_first_selection_cancel("U5 successor request rejected");
            return;
        }
        cota_successor_reply_pending = false;
        if (cota_successor_prepare_pending) {
            if (reply.payload_length != COMPANION_COTA_SUCCESSOR_PREPARE_WIRE_BYTES ||
                memcmp(reply.payload, COMPANION_COTA_SUCCESSOR_PREPARED, 4U) != 0 ||
                memcmp(reply.payload + 4U, cota_successor_prepare_digest, 32U) != 0) {
                cota_first_selection_cancel("U5 successor preparation readback rejected");
                return;
            }
            const companion_joint_ota_successor_seed_t seeded = cota_successor_seed_joint();
            if (seeded == COMPANION_JOINT_OTA_SUCCESSOR_REFUSED) {
                cota_first_selection_cancel("successor coordinator seed rejected");
                return;
            }
            ESP_LOGI(TAG,
                     "COTA successor coordinator %s transaction=%lu stage=%u; no install grant",
                     seeded == COMPANION_JOINT_OTA_SUCCESSOR_CREATED ? "created" : "restored",
                     (unsigned long)transaction, (unsigned)cota_successor_joint.record.stage);
            if ((!cota_successor_staging.initialized &&
                 !companion_s3_ota_target_backend_init(
                     &cota_successor_staging, &(const companion_s3_ota_target_facts_t){0},
                     cota_successor_write_gate, s3_ota_target_read_facts, NULL)) ||
                cota_successor_staging.state != COMPANION_S3_OTA_TARGET_IDLE ||
                !companion_s3_cota_u5_health_owner_init(&cota_successor_health_owner,
                                                        &cota_session_owner,
                                                        COMPANION_S3_COTA_HELLO_TIMEOUT_MS)) {
                cota_first_selection_cancel("successor health owner unavailable");
                return;
            }
            cota_successor_prepare_pending = false;
            cota_successor_health_active = true;
            cota_successor_health_started_ms = now_ms;
            return;
        }
        if (reply.payload_length != COMPANION_COTA_SUCCESSOR_RESULT_BYTES ||
            memcmp(reply.payload, COMPANION_COTA_SUCCESSOR_RESULT, 4U) != 0) {
            cota_first_selection_cancel("U5 successor verification reply rejected");
            return;
        }
        const uint8_t checking[4] = {COMPANION_COTA_SUCCESSOR_CHECKING, 0U, 0U, 0U};
        const uint8_t verified[4] = {COMPANION_COTA_SUCCESSOR_VERIFIED, 0U, 0U, 0U};
        if (memcmp(reply.payload + 4U, checking, sizeof(checking)) == 0) {
            return;
        }
        uint8_t bytes_le[4];
        cota_put_le32(bytes_le, package->bytes);
        if (memcmp(reply.payload + 4U, verified, sizeof(verified)) != 0 ||
            memcmp(reply.payload + 8U, bytes_le, sizeof(bytes_le)) != 0 ||
            memcmp(reply.payload + 12U, cota_successor_manifest.manifest_sha256, 32U) != 0) {
            cota_first_selection_cancel("U5 successor package or running image rejected");
            return;
        }
        const companion_joint_ota_record_t candidate = cota_successor_joint_candidate();
        bool exists;
        if (!companion_joint_ota_nvs_probe_successor(&candidate, &exists) ||
            (cota_successor_joint.initialized &&
             (!exists || (cota_successor_joint.record.stage != COMPANION_JOINT_OTA_VERIFIED &&
                          cota_successor_joint.record.stage != COMPANION_JOINT_OTA_WAIT_POWER)))) {
            cota_first_selection_cancel("successor coordinator probe rejected");
            return;
        }
        cota_successor_prepare_read_only = exists;
        if (!cota_successor_prepare_local(exists)) {
            cota_first_selection_cancel("S3 successor preparation readback unavailable");
            return;
        }
        uint8_t prepare[COMPANION_COTA_SUCCESSOR_PREPARE_WIRE_BYTES];
        memcpy(prepare,
               exists ? COMPANION_COTA_SUCCESSOR_PREPARE_RECHECK : COMPANION_COTA_SUCCESSOR_PREPARE,
               4U);
        memcpy(prepare + 4U, cota_successor_prepare_digest, 32U);
        if (cota_successor_transfer_authority((uint32_t)(esp_timer_get_time() / 1000LL)) !=
                COMPANION_S3_SESSION_CHECK_CURRENT ||
            !companion_s3_cota_session_owner_request(&cota_session_owner,
                                                     COMPANION_S3_COTA_OP_SNAPSHOT, transaction,
                                                     prepare, sizeof(prepare), 1000U)) {
            cota_first_selection_cancel("U5 successor preparation send failed");
            return;
        }
        cota_successor_prepare_pending = true;
        cota_successor_reply_pending = true;
        return;
    }
    if (state != COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        (cota_successor_offer_sent && (uint32_t)(now_ms - cota_successor_query_ms) < 1000U)) {
        return;
    }
    uint8_t payload[COMPANION_COTA_SUCCESSOR_OFFER_PREFIX + COMPANION_S3_COTA_SNAPSHOT_BYTES];
    size_t length = COMPANION_COTA_SUCCESSOR_QUERY_BYTES;
    if (!cota_successor_offer_sent) {
        size_t encoded;
        memcpy(payload, COMPANION_COTA_SUCCESSOR_OFFER, 4U);
        cota_put_le32(payload + 4U, cota_successor_anchor.predecessor_transaction);
        cota_put_le32(payload + 8U, package->bytes);
        memcpy(payload + 12U, package->sha256, 32U);
        if (!companion_s3_cota_snapshot_encode(
                &cota_successor_source_snapshot, payload + COMPANION_COTA_SUCCESSOR_OFFER_PREFIX,
                sizeof(payload) - COMPANION_COTA_SUCCESSOR_OFFER_PREFIX, &encoded)) {
            cota_first_selection_cancel("successor source encoding failed");
            return;
        }
        length = COMPANION_COTA_SUCCESSOR_OFFER_PREFIX + encoded;
    } else {
        memcpy(payload, COMPANION_COTA_SUCCESSOR_QUERY, 4U);
        memcpy(payload + 4U, package->sha256, 32U);
    }
    if (!companion_s3_cota_session_owner_request(&cota_session_owner, COMPANION_S3_COTA_OP_SNAPSHOT,
                                                 transaction, payload, length, 1000U)) {
        cota_first_selection_cancel("successor verification send failed");
        return;
    }
    cota_successor_offer_sent = true;
    cota_successor_reply_pending = true;
    cota_successor_query_ms = now_ms;
}

static void cota_first_selection_poll(void) {
    companion_s3_cota_first_source_t current;
    companion_cota_admission_facts_t facts;
    companion_cota_admission_record_t record;
    bool complete = false;
    uint32_t next_transaction;
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (cota_successor_transfer_active) {
        cota_successor_transfer_poll(now_ms);
        return;
    }
    if (companion_s3_pair_usb_busy() || atomic_load(&cota_trust_busy) || cota_first_queue == NULL ||
        !cota_admission_ready || cota_admission.revalidation_checking) {
        return;
    }
    if (!cota_first_checking) {
        companion_s3_cota_u5_snapshot_expected_t expected;
        if (!cota_first_request_pending) {
            if (xQueueReceive(cota_first_queue, &cota_first_request, 0U) != pdTRUE) {
                return;
            }
            cota_first_request_pending = true;
            cota_first_started_ms = now_ms;
        }
        if ((uint32_t)(now_ms - cota_first_started_ms) > 120000U) {
            cota_first_selection_cancel("selection verification deadline reached");
            return;
        }
        if (!companion_s3_lan_http_server_authorize_session(&cota_first_request.administrator,
                                                            true)) {
            cota_first_selection_cancel("administrator expired before preflight");
            return;
        }
        if (joint_ota.initialized && joint_ota.record.stage == COMPANION_JOINT_OTA_COMPLETED) {
            cota_successor_preflight_poll(now_ms);
            return;
        }
        if (!cota_u5_selection_expected(&expected) ||
            !companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected, now_ms,
                                                       NULL, NULL)) {
            return;
        }
        if (cota_first_capture_attempted &&
            (uint32_t)(now_ms - cota_first_last_capture_ms) < 1000U) {
            return;
        }
        cota_first_capture_attempted = true;
        cota_first_last_capture_ms = now_ms;
        if (!cota_first_source_capture(&cota_first_source, NULL)) {
            return;
        }
        if (!companion_cota_admission_status(&cota_admission, &record) ||
            (next_transaction = companion_cota_admission_next_first(&record)) == 0U) {
            cota_first_selection_cancel("no next admission transaction");
            return;
        }
        cota_first_resuming = expected.transaction != 0U;
        if (cota_first_resuming &&
            (expected.transaction != next_transaction ||
             memcmp(record.source_sha256, cota_first_source.source_sha256,
                    sizeof(record.source_sha256)) != 0 ||
             memcmp(record.source_counter, cota_first_source.source_counter,
                    sizeof(record.source_counter)) != 0 ||
             memcmp(record.rollback_floor, cota_first_source.policy.rollback_floor,
                    sizeof(record.rollback_floor)) != 0)) {
            cota_first_selection_cancel("resume source changed");
            return;
        }
        if (!companion_cota_file_reader_open(&cota_file_store, &cota_first_request.package,
                                             &cota_first_reader)) {
            cota_first_selection_cancel("completed package reader unavailable");
            return;
        }
        memset(&facts, 0, sizeof(facts));
        facts.policy = cota_first_source.policy;
        memcpy(facts.source_sha256, cota_first_source.source_sha256, sizeof(facts.source_sha256));
        memcpy(facts.source_counter, cota_first_source.source_counter,
               sizeof(facts.source_counter));
        /* The target owns the ID; only a proven abandoned record can advance
         * the first paired transaction. The client never supplies it. */
        if (!companion_cota_admission_select_begin(
                &cota_admission, next_transaction, &cota_first_request.package, &facts,
                companion_cota_file_read, &cota_first_reader, &cota_admission_workspace)) {
            cota_first_selection_cancel("signed package or protected trust rejected");
            return;
        }
        cota_first_checking = true;
        cota_first_request_pending = false;
        ESP_LOGI(TAG, "COTA first package verification started transaction=%lu bytes=%lu",
                 (unsigned long)next_transaction, (unsigned long)cota_first_request.package.bytes);
    }
    uint8_t current_session[COMPANION_S3_COTA_SESSION_BYTES];
    if (!companion_s3_cota_session_owner_get_session(&cota_session_owner, current_session) ||
        (uint32_t)(now_ms - cota_first_started_ms) > 120000U) {
        cota_first_selection_cancel("session lost or verification deadline reached");
        return;
    }
    /* A normal SNAPSHOT/HEALTH request owns this same authenticated session.
     * Let its owner consume the reply before advancing verification or commit;
     * the original selection deadline continues while waiting. */
    if (companion_s3_cota_session_owner_state(&cota_session_owner) !=
        COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return;
    }
    if (cota_admission.selection_checking) {
        const companion_cota_result_t checked =
            companion_cota_admission_select_step(&cota_admission, &complete);
        if (checked != COMPANION_COTA_OK) {
            ESP_LOGW(TAG, "COTA bounded package verification rejected reason=%u",
                     (unsigned)checked);
            cota_first_selection_cancel("package verification failed");
            return;
        }
        if (!complete) {
            return;
        }
    }
    if (!cota_admission.selection_prepared) {
        cota_first_selection_cancel("verified manifest was not prepared");
        return;
    }
    /* A preflight may be between refreshes after a long hash pass. Keep the
     * signed result volatile until a fresh U5 observation and freshly measured
     * local boot image are simultaneously available, or the deadline expires. */
    companion_s3_cota_u5_snapshot_expected_t expected;
    const uint32_t fresh_now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
    if (!cota_u5_selection_expected(&expected) ||
        (expected.transaction != 0U) != cota_first_resuming ||
        !companion_s3_cota_u5_snapshot_owner_fresh(&cota_u5_snapshot_owner, &expected, fresh_now_ms,
                                                   NULL, NULL) ||
        (cota_first_capture_attempted &&
         (uint32_t)(fresh_now_ms - cota_first_last_capture_ms) < 1000U)) {
        return;
    }
    cota_first_capture_attempted = true;
    cota_first_last_capture_ms = fresh_now_ms;
    if (!cota_first_source_capture(&current, &cota_first_commit_s3_snapshot)) {
        return;
    }
    if (!companion_s3_cota_first_source_equal(&current, &cota_first_source) ||
        !companion_s3_lan_http_server_authorize_session(&cota_first_request.administrator, true)) {
        cota_first_selection_cancel("administrator or measured source changed");
        return;
    }
    if (!companion_cota_admission_status(&cota_admission, &record) ||
        (next_transaction = companion_cota_admission_next_first(&record)) == 0U) {
        cota_first_selection_cancel("admission transaction changed");
        return;
    }
    cota_first_persist_attempted = true;
    cota_first_commit_window = true;
    const bool persisted = companion_cota_admission_select_commit(&cota_admission);
    cota_first_commit_window = false;
    if (!persisted || !companion_cota_admission_status(&cota_admission, &record) ||
        record.phase != COMPANION_COTA_ADMISSION_BOUND ||
        record.transaction_id != next_transaction ||
        record.package.bytes != cota_first_request.package.bytes ||
        memcmp(record.package.sha256, cota_first_request.package.sha256, 32U) != 0) {
        cota_first_selection_cancel("durable SELECT failed or readback mismatched");
        return;
    }
    companion_cota_file_reader_close(&cota_first_reader);
    if (!companion_cota_read_service_select(&cota_read_service, &cota_file_store,
                                            &cota_session_owner, record.transaction_id,
                                            &record.package)) {
        cota_first_selection_cancel("durable SELECT has no immutable read grant");
        return;
    }
    memcpy(cota_admit_selection.package, record.package.sha256,
           sizeof(cota_admit_selection.package));
    memcpy(cota_admit_selection.policy, record.policy_sha256, sizeof(cota_admit_selection.policy));
    cota_admit_selection.bytes = record.package.bytes;
    cota_admit_selection.epoch = record.policy_epoch;
    cota_admit_selection.transaction = record.transaction_id;
    cota_admission_revalidated = true;
    cota_first_checking = false;
    cota_first_resuming = false;
    ESP_LOGI(TAG, "COTA first package durably selected; read grant checking transaction=%lu",
             (unsigned long)record.transaction_id);
}

static bool cota_open_admission(void) {
    if (!cota_file_store_ready || cota_trust_ready || cota_admission_ready) {
        return cota_admission_ready;
    }
    if (!cota_floor_ready) {
        cota_floor_ready = companion_s3_cota_floor_nvs_open(&cota_floor_nvs);
        if (!cota_floor_ready) {
            return false;
        }
    }
    /* The deployed environment is selected by protected provisioning. Trying
     * both legal names does not create or repair either trust namespace. */
    cota_trust_ready =
        companion_cota_trust_nvs_open(&cota_trust_nvs, "development", cota_trust_gate, NULL);
    if (!cota_trust_ready) {
        cota_trust_ready =
            companion_cota_trust_nvs_open(&cota_trust_nvs, "release", cota_trust_gate, NULL);
    }
    if (!cota_trust_ready || !companion_cota_admission_open(&cota_admission, &cota_trust_nvs,
                                                            cota_admission_gate, NULL)) {
        if (cota_trust_ready) {
            companion_cota_trust_nvs_close(&cota_trust_nvs);
            cota_trust_ready = false;
        }
        return false;
    }
    cota_admission_ready = true;
    return true;
}

static bool cota_successor_selection_available(void) {
    companion_s3_cota_floor_snapshot_t floor;
    return cota_pair_record.ready && joint_ota_snapshot.present &&
           joint_ota_snapshot.record.stage == COMPANION_JOINT_OTA_COMPLETED && cota_floor_ready &&
           companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor) &&
           floor.record.generation > 1U &&
           floor.record.transaction_id == joint_ota_snapshot.record.transaction_id;
}

static void cota_revalidation_abort(void) {
    companion_cota_admission_revalidate_abort(&cota_admission);
    companion_cota_file_reader_close(&cota_revalidation_reader);
}

static bool cota_revalidate_admission(void) {
    companion_cota_admission_record_t record;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    bool complete = false;

    if (!cota_admission_ready || cota_admission_revalidated ||
        (!joint_ota_snapshot.present && !joint_ota.initialized) ||
        cota_read_service.state != COMPANION_COTA_READ_EMPTY ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, session) ||
        (cota_admission.revalidation_checking &&
         memcmp(session, cota_revalidation_session, sizeof(session)) != 0)) {
        cota_revalidation_abort();
        return false;
    }
    /* Leave the authenticated UART owner running between verification chunks. */
    if (companion_s3_cota_session_owner_state(&cota_session_owner) !=
        COMPANION_S3_COTA_SESSION_ESTABLISHED) {
        return false;
    }
    if (!cota_admission.revalidation_checking) {
        if (!companion_cota_admission_status(&cota_admission, &record) ||
            record.phase != COMPANION_COTA_ADMISSION_BOUND ||
            !companion_cota_file_reader_open(&cota_file_store, &record.package,
                                             &cota_revalidation_reader)) {
            return false;
        }
        if (!companion_cota_admission_revalidate_begin(&cota_admission, companion_cota_file_read,
                                                       &cota_revalidation_reader,
                                                       &cota_admission_workspace)) {
            cota_revalidation_abort();
            return false;
        }
        memcpy(cota_revalidation_session, session, sizeof(session));
        return false;
    }
    if (companion_cota_admission_revalidate_step(&cota_admission, &complete) != COMPANION_COTA_OK) {
        cota_revalidation_abort();
        return false;
    }
    if (!complete) {
        return false;
    }
    companion_cota_file_reader_close(&cota_revalidation_reader);
    if (!companion_cota_admission_status(&cota_admission, &record) ||
        !companion_cota_read_service_select(&cota_read_service, &cota_file_store,
                                            &cota_session_owner, record.transaction_id,
                                            &record.package)) {
        return false;
    }
    memcpy(cota_admit_selection.package, record.package.sha256,
           sizeof(cota_admit_selection.package));
    memcpy(cota_admit_selection.policy, record.policy_sha256, sizeof(cota_admit_selection.policy));
    cota_admit_selection.bytes = record.package.bytes;
    cota_admit_selection.epoch = record.policy_epoch;
    cota_admit_selection.transaction = record.transaction_id;
    cota_admission_revalidated = true;
    ESP_LOGI(TAG, "COTA persisted package revalidation started; read grant is checking");
    return true;
}

static bool cota_admit_select(void *context, companion_s3_cota_admit_selection_t *selection) {
    (void)context;
    /* Upload/status alone never authorizes ADMIT. A resumed orphan binding
     * may restore read-only access, but cannot restart first ADMIT without a
     * current administrator grant from this boot. */
    if (selection == NULL || !cota_admit_selection_ready ||
        cota_read_service.state != COMPANION_COTA_READ_READY ||
        (!joint_ota.initialized && !cota_first_administrator_current())) {
        return false;
    }
    *selection = cota_admit_selection;
    return true;
}

static bool cota_admit_can_restart_durable(void) {
    uint8_t active_session[COMPANION_S3_COTA_SESSION_BYTES];
    companion_cota_admission_record_t admission;
    if (!joint_ota.initialized || joint_ota.faulted ||
        (joint_ota.record.stage != COMPANION_JOINT_OTA_VERIFIED &&
         joint_ota.record.stage != COMPANION_JOINT_OTA_WAIT_POWER) ||
        !cota_admission_revalidated || !cota_admit_selection_ready ||
        cota_read_service.state != COMPANION_COTA_READ_READY ||
        !cota_u5_durable_state_matches_journal() || !cota_u5_durable_state_session_known ||
        cota_u5_durable_preinstall_transaction != joint_ota.record.transaction_id ||
        !companion_s3_cota_session_owner_get_session(&cota_session_owner, active_session) ||
        memcmp(active_session, cota_u5_durable_state_session, sizeof(active_session)) != 0 ||
        memcmp(active_session, cota_read_service.session, sizeof(active_session)) != 0 ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        !companion_cota_admission_matches(&cota_admission, &joint_ota)) {
        return false;
    }
    /* A different running release cannot resume the original package. The
     * install path still measures and verifies the exact signed source hash. */
    const esp_app_desc_t *running = esp_app_get_description();
    return running != NULL && strncmp(running->version, admission.manifest.images[1].from_version,
                                      sizeof(running->version)) == 0;
}

static bool cota_admit_result(void *context, const companion_s3_cota_admit_selection_t *selection,
                              const uint8_t manifest[32], const uint8_t binding[32],
                              uint32_t checked, uint8_t state) {
    companion_cota_admission_record_t record;

    (void)context;
    if (!cota_admission_revalidated || !cota_admit_selection_ready ||
        !cota_admit_selection_matches(selection, &cota_admit_selection)) {
        ESP_LOGW(TAG, "COTA U5 admission result has no matching local selection");
        return false;
    }
    if (state == 1U && checked <= selection->bytes && manifest != NULL && binding != NULL &&
        !cota_bytes_nonzero(manifest, 32U) && !cota_bytes_nonzero(binding, 32U)) {
        ESP_LOGI(TAG, "COTA U5 admission checking bytes=%lu/%lu", (unsigned long)checked,
                 (unsigned long)selection->bytes);
        return true;
    }
    if (state != 2U || checked != selection->bytes || manifest == NULL || binding == NULL ||
        !companion_cota_admission_status(&cota_admission, &record) ||
        record.phase != COMPANION_COTA_ADMISSION_BOUND ||
        record.transaction_id != selection->transaction ||
        record.package.bytes != selection->bytes ||
        memcmp(record.package.sha256, selection->package, sizeof(selection->package)) != 0 ||
        memcmp(record.policy_sha256, selection->policy, sizeof(selection->policy)) != 0 ||
        memcmp(record.manifest.manifest_sha256, manifest, 32U) != 0 ||
        !cota_admission_binding_matches(&record, binding)) {
        ESP_LOGW(TAG, "COTA U5 VERIFIED result failed CJD1/binding validation");
        return false;
    }
    if (!joint_ota_nvs_ready || !cota_decision_nvs_ready ||
        (joint_ota.initialized && !companion_cota_admission_matches(&cota_admission, &joint_ota))) {
        ESP_LOGW(TAG, "COTA U5 VERIFIED result has no matching durable joint owner");
        return false;
    }
    if (!joint_ota.initialized) {
        bool started;
        joint_ota_write_window = true;
        started = companion_cota_admission_begin(
            &cota_admission, &joint_ota, companion_joint_ota_journal_save, &joint_ota_nvs.journal);
        joint_ota_write_window = false;
        if (!started) {
            ESP_LOGW(TAG, "COTA U5 VERIFIED result could not create durable joint transaction");
            return false;
        }
        ESP_LOGI(TAG, "joint OTA transaction admitted transaction=%lu manifest=%02x%02x%02x%02x",
                 (unsigned long)record.transaction_id, record.manifest.manifest_sha256[0],
                 record.manifest.manifest_sha256[1], record.manifest.manifest_sha256[2],
                 record.manifest.manifest_sha256[3]);
    }
    memcpy(cota_admission_binding, binding, sizeof(cota_admission_binding));
    return true;
}

static void cota_admit_abort(void *context) {
    (void)context;
    if (cota_admit_owner.rejection_reason != 0U) {
        ESP_LOGW(TAG, "COTA U5 admission stopped action=%u checked=%lu state=3 reason=%u tx=%lu",
                 (unsigned)cota_admit_owner.action, (unsigned long)cota_admit_owner.checked,
                 (unsigned)cota_admit_owner.rejection_reason,
                 (unsigned long)cota_admit_owner.selection.transaction);
    } else if (cota_admit_owner.attempted) {
        ESP_LOGW(TAG, "COTA U5 admission stopped action=%u checked=%lu; reconciliation required",
                 (unsigned)cota_admit_owner.action, (unsigned long)cota_admit_owner.checked);
    }
    if (s3_ota_backend_ready &&
        (companion_s3_ota_target_stage_in_progress(&s3_ota_backend) || s3_ota_backend.active) &&
        !companion_s3_ota_target_abort(&s3_ota_backend).accepted) {
        cota_admission_revalidated = false;
        cota_admit_selection_ready = false;
        return;
    }
    companion_cota_read_service_reset(&cota_read_service);
    cota_admission_revalidated = false;
    cota_admit_selection_ready = false;
    memset(&cota_admit_selection, 0, sizeof(cota_admit_selection));
    memset(cota_admission_binding, 0, sizeof(cota_admission_binding));
    if (cota_image_sender_ready) {
        companion_s3_cota_image_sender_invalidate(&cota_image_sender);
    }
    if (cota_admit_owner.rejection_reason != 0U && !joint_ota.initialized &&
        cota_session_owner.authenticated && !cota_session_owner.legacy_session) {
        /* A fresh session retires the rejected volatile worker on U5. Only
         * its subsequent durable-state response can release the S3 owner. */
        companion_s3_cota_session_owner_invalidate(&cota_session_owner);
    }
}

static bool
cota_prejournal_source_grant_matches(const companion_cota_admission_record_t *admission) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    return admission != NULL && !joint_ota.initialized && !joint_ota.faulted &&
           joint_ota_nvs_ready && joint_ota_snapshot_restored && !joint_ota_snapshot.present &&
           !joint_ota_nvs.journal.faulted && cota_admit_selection_ready &&
           cota_read_service.state == COMPANION_COTA_READ_READY &&
           cota_read_service.reader.file != NULL && cota_session_owner_ready &&
           companion_s3_cota_session_owner_get_session(&cota_session_owner, session) &&
           memcmp(session, cota_read_service.session, sizeof(session)) == 0 &&
           cota_read_service.transaction == admission->transaction_id &&
           cota_read_service.package.bytes == admission->package.bytes &&
           memcmp(cota_read_service.package.sha256, admission->package.sha256, 32U) == 0 &&
           cota_admit_selection.transaction == admission->transaction_id &&
           cota_admit_selection.bytes == admission->package.bytes &&
           cota_admit_selection.epoch == admission->policy_epoch &&
           memcmp(cota_admit_selection.package, admission->package.sha256, 32U) == 0 &&
           memcmp(cota_admit_selection.policy, admission->policy_sha256, 32U) == 0;
}

static bool cota_candidate_snapshot_stage_allowed(companion_joint_ota_stage_t stage) {
    return (stage >= COMPANION_JOINT_OTA_S3_TRIAL && stage <= COMPANION_JOINT_OTA_CONFIRM) ||
           stage == COMPANION_JOINT_OTA_ROLLBACK || stage == COMPANION_JOINT_OTA_CONFIRM_RECOVERY;
}

static bool cota_snapshot_produce(void *context, companion_s3_cota_snapshot_t *snapshot) {
    companion_cota_trust_status_t trust_status;
    companion_cota_admission_record_t admission;
    companion_s3_cota_floor_snapshot_t floor_snapshot;
    companion_s3_cota_decision_snapshot_t decision_state;
    const esp_partition_t *running;
    esp_app_desc_t description;
    esp_ota_img_states_t ota_state;
    companion_s3_cota_trusted_facts_t facts;
    uint8_t image_hash[32];
    uint32_t image_bytes = 0U;
    uint8_t decision_body[COMPANION_S3_COTA_DECISION_BODY_BYTES];
    uint8_t decision_digest[32];
    uint8_t boot_slot;
    uint8_t trial_attempts = 0U;
    bool decision_present;
    bool candidate_running;
    bool source_running;
    bool floor_baseline;
    bool active;
    const bool provisional = !joint_ota.initialized;
    (void)context;

    /* Every input below is read from immutable ESP-IDF metadata or the
     * already-authenticated local COTA owners. No client payload is admitted. */
    if (snapshot == NULL || !cota_trust_ready || !cota_admission_ready ||
        !cota_admission_revalidated ||
        !companion_cota_trust_nvs_status(&cota_trust_nvs, &trust_status) ||
        !companion_cota_admission_status(&cota_admission, &admission) ||
        admission.phase != COMPANION_COTA_ADMISSION_BOUND ||
        trust_status.phase != COMPANION_COTA_TRUST_IDLE ||
        trust_status.policy_epoch != admission.policy_epoch ||
        memcmp(trust_status.policy_sha256, admission.policy_sha256, 32U) != 0) {
        return false;
    }
    /* The admission binds the pre-commit floor, but it is not the counter
     * store. Never advertise a stale floor while that transaction is active.
     * Post-confirm advancement needs separate exact-pair reconciliation. */
    if (!cota_floor_ready ||
        !companion_s3_cota_floor_nvs_snapshot(&cota_floor_nvs, &floor_snapshot)) {
        return false;
    }
    floor_baseline = floor_snapshot.record.floor == admission.rollback_floor[1];
    if (provisional
            ? !cota_prejournal_source_grant_matches(&admission)
            : joint_ota.faulted || admission.transaction_id != joint_ota.record.transaction_id ||
                  memcmp(admission.manifest.manifest_sha256, joint_ota.record.manifest_sha256,
                         32U) != 0) {
        return false;
    }
    running = esp_ota_get_running_partition();
    if (running == NULL || running->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
        running->subtype > ESP_PARTITION_SUBTYPE_APP_OTA_15 ||
        esp_ota_get_partition_description(running, &description) != ESP_OK ||
        !companion_s3_cota_partition_identity(running, 0U, image_hash, &image_bytes) ||
        esp_ota_get_state_partition(running, &ota_state) != ESP_OK ||
        memchr(description.version, 0, sizeof(description.version)) == NULL) {
        return false;
    }
    boot_slot = (uint8_t)(running->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0);
    if (boot_slot > 1U || description.secure_version == 0U ||
        trust_status.phase != COMPANION_COTA_TRUST_IDLE ||
        esp_get_flash_encryption_mode() != ESP_FLASH_ENC_MODE_RELEASE ||
        !esp_secure_boot_enabled() || !esp_flash_encryption_enabled() ||
        !cota_admission_body_from_record(&admission, decision_body)) {
        return false;
    }
    candidate_running = ota_state == ESP_OTA_IMG_PENDING_VERIFY;
    active = provisional || (joint_ota.record.stage != COMPANION_JOINT_OTA_COMPLETED &&
                             joint_ota.record.stage != COMPANION_JOINT_OTA_REVERTED);
    if (!cota_decision_nvs_ready || cota_decision_nvs.journal.faulted ||
        !companion_s3_cota_decision_journal_load(&cota_decision_nvs.journal.backend,
                                                 &decision_state)) {
        return false;
    }
    if (provisional && decision_state.present) {
        return false;
    }
    decision_present = decision_state.present &&
                       companion_s3_cota_decision_nvs_read_matching(&cota_decision_nvs,
                                                                    decision_body, decision_digest);
    if (decision_state.present && !decision_present) {
        return false;
    }
    if (!floor_baseline && (joint_ota.record.stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY &&
                            joint_ota.record.stage != COMPANION_JOINT_OTA_COMPLETED)) {
        return false;
    }
    if (!floor_baseline &&
        (ota_state != ESP_OTA_IMG_VALID || !decision_present ||
         floor_snapshot.record.floor != admission.manifest.images[1].security_counter ||
         floor_snapshot.record.previous_floor != admission.rollback_floor[1] ||
         floor_snapshot.record.transaction_id != admission.transaction_id ||
         memcmp(floor_snapshot.record.decision_sha256, decision_digest, 32U) != 0)) {
        return false;
    }
    source_running = ota_state == ESP_OTA_IMG_VALID && !decision_state.present &&
                     (provisional || joint_ota.record.stage == COMPANION_JOINT_OTA_VERIFIED ||
                      joint_ota.record.stage == COMPANION_JOINT_OTA_WAIT_POWER ||
                      joint_ota.record.stage == COMPANION_JOINT_OTA_S3_TRIAL ||
                      joint_ota.record.stage == COMPANION_JOINT_OTA_ROLLBACK ||
                      joint_ota.record.stage == COMPANION_JOINT_OTA_REVERTED) &&
                     memcmp(image_hash, admission.source_sha256[1], sizeof(image_hash)) == 0 &&
                     description.secure_version == admission.source_counter[1] &&
                     strcmp(description.version, admission.manifest.images[1].from_version) == 0;
    if (provisional && (!source_running || candidate_running || decision_present)) {
        return false;
    }
    if (!source_running &&
        (image_bytes != admission.manifest.images[1].bytes ||
         memcmp(image_hash, admission.manifest.images[1].sha256, sizeof(image_hash)) != 0 ||
         description.secure_version != admission.manifest.images[1].security_counter)) {
        return false;
    }
    if (candidate_running) {
        companion_s3_cota_candidate_boot_identity_t identity = {0};
        if (!active || !cota_candidate_snapshot_stage_allowed(joint_ota.record.stage) ||
            memchr(admission.manifest.images[1].to_version, '\0',
                   sizeof(admission.manifest.images[1].to_version)) == NULL ||
            strcmp(description.version, admission.manifest.images[1].to_version) != 0) {
            return false;
        }
        identity.transaction_id = admission.transaction_id;
        memcpy(identity.package_sha256, admission.package.sha256, sizeof(identity.package_sha256));
        memcpy(identity.image_sha256, image_hash, sizeof(identity.image_sha256));
        if (!cota_candidate_boot_checked_this_boot) {
            cota_candidate_boot_checked_this_boot = true;
            if (!companion_s3_cota_candidate_boot_nvs_open(&cota_candidate_boot_nvs) ||
                !companion_s3_cota_candidate_boot_nvs_record(&cota_candidate_boot_nvs, &identity,
                                                             &cota_candidate_boot_attempts)) {
                ESP_LOGW(TAG, "COTA measured candidate boot not durable; SNAPSHOT unavailable");
                return false;
            }
            cota_candidate_boot_identity = identity;
        }
        if (cota_candidate_boot_identity.transaction_id != identity.transaction_id ||
            memcmp(cota_candidate_boot_identity.package_sha256, identity.package_sha256,
                   sizeof(identity.package_sha256)) != 0 ||
            memcmp(cota_candidate_boot_identity.image_sha256, identity.image_sha256,
                   sizeof(identity.image_sha256)) != 0 ||
            cota_candidate_boot_attempts == 0U ||
            cota_candidate_boot_attempts > COMPANION_S3_COTA_CANDIDATE_BOOT_MAX_ATTEMPTS) {
            return false;
        }
        trial_attempts = cota_candidate_boot_attempts;
    }
    if (active && !candidate_running && !decision_present && !source_running) {
        return false;
    }
    facts = (companion_s3_cota_trusted_facts_t){
        .secure_boot_enabled = true,
        .flash_encryption_enabled = true,
        .flash_encryption_release = true,
        .boot_slot = boot_slot,
        .trial_attempts = trial_attempts,
        .security_counter = description.secure_version,
        .rollback_floor = floor_snapshot.record.floor,
        .trust_epoch = trust_status.policy_epoch,
        .active_transaction = !active ? 0U : admission.transaction_id,
        .observed_timestamp_ms = (uint64_t)esp_timer_get_time() / 1000ULL,
        .hardware = "ESP32-S3-N16R8",
        .version = description.version,
        .decision_present = decision_present,
        .active = active,
        .confirmed = ota_state == ESP_OTA_IMG_VALID,
        .candidate_running = candidate_running,
    };
    memcpy(facts.image_sha256, image_hash, sizeof(facts.image_sha256));
    memcpy(facts.trust_sha256, trust_status.policy_sha256, sizeof(facts.trust_sha256));
    if (decision_present) {
        memcpy(facts.durable_decision_sha256, decision_digest,
               sizeof(facts.durable_decision_sha256));
    }
    if (facts.active) {
        memcpy(facts.active_package_sha256, admission.package.sha256,
               sizeof(facts.active_package_sha256));
    }
    return companion_s3_cota_trusted_facts_build(&facts, snapshot);
}

static uint32_t target_monotonic_ms(void *context) {
    (void)context;
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static bool target_ble_random(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    if (bytes == NULL || length == 0U) {
        return false;
    }
    for (size_t offset = 0U; offset < length; offset += sizeof(uint32_t)) {
        const uint32_t value = esp_random();
        const size_t remaining = length - offset;
        const size_t copy_length = remaining < sizeof(value) ? remaining : sizeof(value);

        (void)memcpy(&bytes[offset], &value, copy_length);
    }
    return true;
}

static bool ble_gatt_provider_ready(void *context) {
    const bool *ready = context;

    return ready != NULL && *ready;
}

static bool ble_gatt_verify_pop(void *context, uint32_t peer_id, const uint8_t *challenge,
                                size_t challenge_length, const uint8_t *tag, size_t tag_length) {
    /* No verified mobile/secure-storage PoP provider is bound for this board
     * profile yet.  Keep the callback explicit and fail closed; never treat a
     * BLE body, LAN session, or random challenge as a secret. */
    (void)context;
    (void)peer_id;
    (void)challenge;
    (void)challenge_length;
    (void)tag;
    (void)tag_length;
    return false;
}

static bool ble_gatt_handoff(void *context, uint32_t peer_id, uint32_t received_at_ms,
                             const uint8_t *body, size_t body_length) {
    /* The authenticated handoff remains deliberately unbound until the
     * target-owned BLE provisioning/session source is available.  This keeps
     * the transport useful as a bounded ingress without granting it NVS,
     * Wi-Fi, UART, GPIO, Agent, or U5 authority. */
    (void)context;
    (void)peer_id;
    (void)received_at_ms;
    (void)body;
    (void)body_length;
    return false;
}

typedef struct {
    companion_s3_session_bootstrap_biometric_adapter_t *biometric;
    companion_s3_session_id_source_t *session_ids;
} session_bootstrap_context_t;

static session_bootstrap_context_t session_bootstrap_context;

static bool acquire_session_facts(void *context, companion_role_t requested_role,
                                  companion_biometric_auth_request_t *biometric,
                                  bool *mobile_administrator_grant) {
    session_bootstrap_context_t *state = context;

    return state != NULL && state->biometric != NULL &&
           companion_s3_session_bootstrap_biometric_adapter_acquire(
               state->biometric, requested_role, biometric, mobile_administrator_grant);
}

static bool next_session_id(void *context, uint32_t *session_id) {
    session_bootstrap_context_t *state = context;

    return state != NULL && state->session_ids != NULL &&
           companion_s3_session_id_source_next(state->session_ids, session_id);
}

static bool next_administrator_pairing_session_id(void *context, uint32_t *session_id) {
    return companion_s3_session_id_source_next(context, session_id);
}

typedef struct {
    bool pending;
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t frame_length;
    uint32_t request_id;
} offline_deferred_intent_t;

/* ESP-SR callbacks may only stage a bounded frame. The application task
 * submits it after offline semantic validation through the common U5 path. */
static offline_deferred_intent_t offline_deferred_intent;

#define COMPANION_S3_U5_HEARTBEAT_PERIOD_MS (500U)
#define COMPANION_S3_ONLINE_AI_INTENT_QUEUE_CAPACITY 2U

typedef struct {
    uint8_t frame[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t frame_length;
    uint32_t request_id;
} companion_s3_online_ai_intent_t;

static QueueHandle_t online_ai_intent_queue;
static StaticQueue_t online_ai_intent_queue_control;
static uint8_t online_ai_intent_queue_storage[COMPANION_S3_ONLINE_AI_INTENT_QUEUE_CAPACITY *
                                              sizeof(companion_s3_online_ai_intent_t)];

typedef struct {
    companion_s3_i2s_audio_backend_t *audio;
    companion_s3_esp_sr_voice_model_backend_t *model;
    companion_s3_u5_uart_backend_t *uart;
    companion_s3_offline_voice_target_backend_t *offline_backend;
    companion_s3_xiaozhi_target_t *xiaozhi;
    uint32_t now_ms;
    bool network_online;
} voice_context_t;

static voice_context_t voice_context = {
    .audio = &i2s_audio_backend,
    .model = &esp_sr_voice_model,
    .uart = &u5_uart_backend,
    .offline_backend = &offline_voice_backend,
    .xiaozhi = &xiaozhi_target,
};

static bool voice_read_pcm(void *context, int16_t *pcm, size_t requested_samples,
                           size_t *received_samples) {
    voice_context_t *voice = context;
    const bool ok = voice != NULL && voice->audio != NULL &&
                    companion_s3_i2s_audio_backend_read_pcm(voice->audio, pcm, requested_samples,
                                                            received_samples);
    static uint32_t next_pcm_health_report_ms;

    if (!ok) {
        ESP_LOGW(TAG, "ESP-SR PCM bridge rejected context=%p audio=%p requested=%u received=%u",
                 context, voice == NULL ? NULL : (void *)voice->audio, (unsigned)requested_samples,
                 received_samples == NULL ? 0U : (unsigned)*received_samples);
    } else if ((int32_t)(esp_log_timestamp() - next_pcm_health_report_ms) >= 0) {
        int32_t peak = 0;
        size_t nonzero = 0U;

        for (size_t index = 0U; index < *received_samples; ++index) {
            const int32_t sample = pcm[index];
            const int32_t magnitude = sample < 0 ? -sample : sample;
            if (magnitude > peak) {
                peak = magnitude;
            }
            if (sample != 0) {
                ++nonzero;
            }
        }
        ESP_LOGI(TAG, "ESP-SR PCM health samples=%u peak=%ld nonzero=%u",
                 (unsigned)*received_samples, (long)peak, (unsigned)nonzero);
        next_pcm_health_report_ms = esp_log_timestamp() + 1000U;
    }
    return ok;
}

static void queue_offline_voice_feedback(offline_voice_feedback_kind_t kind) {
    if (kind != OFFLINE_VOICE_FEEDBACK_NONE &&
        offline_voice_feedback_pending == OFFLINE_VOICE_FEEDBACK_NONE) {
        offline_voice_feedback_pending = kind;
    }
}

static void cancel_xiaozhi_wake_start(void) {
    xiaozhi_autonomous_start_requested = false;
    companion_s3_xiaozhi_interaction_owner_cancel_autonomous_start(&xiaozhi_interaction_owner);
    if (xiaozhi_opus_audio_uplink_target.wake_phase != XIAOZHI_WAKE_IDLE &&
        xiaozhi_target.connected) {
        companion_s3_xiaozhi_target_close(&xiaozhi_target);
    }
    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
}

static bool voice_detect_wake(void *context, const int16_t *pcm, size_t samples,
                              companion_s3_esp_sr_voice_event_t *event) {
    voice_context_t *voice = context;
    if (voice == NULL ||
        !companion_s3_esp_sr_voice_model_backend_detect_wake(voice->model, pcm, samples, event)) {
        return false;
    }
    if (event != NULL && event->kind == COMPANION_S3_ESP_SR_VOICE_EVENT_WAKE) {
        if (voice->xiaozhi != NULL && voice->xiaozhi->configured && voice->network_online) {
            if (companion_s3_xiaozhi_wake_request_raise(&xiaozhi_wake_request, voice->now_ms)) {
                ESP_LOGI(TAG, "ESP-SR wake queued for official Xiaozhi listen/start sequence");
            }
        } else {
            queue_offline_voice_feedback(OFFLINE_VOICE_FEEDBACK_WAKE);
        }
    }
    return true;
}

static bool voice_detect_command(void *context, const int16_t *pcm, size_t samples,
                                 companion_s3_esp_sr_voice_event_t *event) {
    voice_context_t *voice = context;

    /* A pending cloud connection does not own I2S yet; keep local recognition
     * available until the authenticated session actually starts listening. */
    if (voice != NULL && voice->xiaozhi != NULL && event != NULL &&
        (voice->xiaozhi->listening ||
         voice->xiaozhi->session.state == COMPANION_S3_XIAOZHI_SESSION_SPEAKING)) {
        *event = (companion_s3_esp_sr_voice_event_t){
            .kind = COMPANION_S3_ESP_SR_VOICE_EVENT_NONE,
            .intent = COMPANION_INTENT_COUNT,
            .confidence_milli = 0U,
        };
        return true;
    }
    return voice != NULL && companion_s3_esp_sr_voice_model_backend_detect_command(
                                voice->model, pcm, samples, event);
}

static bool offline_voice_on_command_event(void *context,
                                           const companion_s3_esp_sr_voice_event_t *event,
                                           uint32_t request_id, uint32_t now_ms,
                                           uint32_t audio_duration_ms) {
    voice_context_t *voice = context;
    const bool accepted = voice != NULL && voice->offline_backend != NULL &&
                          companion_s3_offline_voice_target_backend_accept_event(
                              voice->offline_backend, event, request_id, now_ms, audio_duration_ms);

    if (accepted && companion_s3_xiaozhi_wake_request_cancel(&xiaozhi_wake_request)) {
        cancel_xiaozhi_wake_start();
    }
    return accepted;
}

typedef struct {
    uint32_t now_ms;
    companion_s3_i2s_audio_backend_t *audio;
    const companion_s3_offline_dialogue_semantic_t *semantic;
    const companion_s3_u5_affect_context_t *affect_context;
    const companion_s3_pwa_source_facts_t *telemetry_facts;
} offline_context_t;

static bool offline_read_semantic(void *context,
                                  companion_s3_offline_dialogue_semantic_t *semantic) {
    return companion_s3_offline_voice_target_backend_take_semantic(
        (companion_s3_offline_voice_target_backend_t *)context, semantic);
}

static bool offline_query_context(void *context,
                                  companion_s3_offline_dialogue_projection_t *projection) {
    offline_context_t *state = context;

    if (state == NULL || projection == NULL ||
        state->now_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        return false;
    }
    *projection = (companion_s3_offline_dialogue_projection_t){
        .valid = true,
        .timestamp_ms = state->now_ms,
        .ttl_ms = 1000U,
        /* No U5 context means no inferred emotional state. LISTENING is an
         * interaction mode only, and NEUTRAL does not claim a relationship. */
        .affect = COMPANION_S3_DIALOGUE_AFFECT_LISTENING,
        .style = COMPANION_S3_DIALOGUE_STYLE_NEUTRAL,
        .environment_valid = false,
        .action_allowed = state->semantic != NULL &&
                          state->semantic->requested_intent != COMPANION_INTENT_STATUS_REQUEST,
        .action_intent = COMPANION_INTENT_STOP,
    };
    if (state->telemetry_facts != NULL && state->telemetry_facts->u5_telemetry_observed &&
        (uint32_t)(state->now_ms - state->telemetry_facts->u5_telemetry_received_ms) <=
            COMPANION_S3_PWA_ENVIRONMENT_MAX_AGE_MS &&
        (state->telemetry_facts->u5_telemetry.valid_flags &
         COMPANION_UART_U5_TELEMETRY_ENVIRONMENT_VALID) != 0U) {
        projection->environment_valid = true;
        projection->temperature_deci_c =
            (int16_t)(state->telemetry_facts->u5_telemetry.temperature_centi_c / 10);
        projection->humidity_percent =
            (uint8_t)(state->telemetry_facts->u5_telemetry.humidity_centipercent / 100U);
    }
    if (state->semantic != NULL) {
        projection->action_intent = state->semantic->requested_intent;
    }
    if (state->affect_context != NULL) {
        companion_s3_offline_dialogue_projection_t affect_projection;

        if (companion_s3_u5_affect_context_project(state->affect_context, state->now_ms,
                                                   &affect_projection)) {
            projection->timestamp_ms = affect_projection.timestamp_ms;
            projection->ttl_ms = affect_projection.ttl_ms;
            projection->affect = affect_projection.affect;
            projection->style = affect_projection.style;
        }
    }
    return true;
}

static void offline_tts_release(void) {
    if (offline_tts != NULL) {
        esp_tts_destroy(offline_tts);
        offline_tts = NULL;
    }
    if (offline_tts_voice != NULL) {
        esp_tts_voice_set_free(offline_tts_voice);
        offline_tts_voice = NULL;
    }
    heap_caps_free(offline_tts_voice_data);
    offline_tts_voice_data = NULL;
}

static bool offline_tts_asset_init(uint32_t now_ms) {
    static const char asset_path[] = COMPANION_S3_OFFLINE_TTS_ASSET_PATH;
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    enum {
        XIAOLE_VOICE_DATA_RETRY_INTERVAL_MS = 5000U,
    };
    uint8_t digest[COMPANION_S3_STORAGE_SHA256_BYTES];
    size_t bytes_read = 0U;
    uint8_t *voice_data;
    esp_tts_voice_t *voice;
    esp_tts_handle_t tts;
    bool read_ok;

    if (offline_tts != NULL && offline_tts_voice != NULL) {
        return true;
    }
    if (!sd_storage_backend.mounted || (offline_tts_asset_retry_scheduled &&
                                        (int32_t)(now_ms - offline_tts_asset_retry_at_ms) < 0)) {
        return false;
    }
    voice_data = heap_caps_malloc(COMPANION_S3_OFFLINE_TTS_ASSET_BYTES, caps);
    if (voice_data == NULL) {
        ESP_LOGW(TAG, "Xiaole voice asset allocation failed bytes=%u psram_free=%u largest=%u",
                 (unsigned)COMPANION_S3_OFFLINE_TTS_ASSET_BYTES,
                 (unsigned)heap_caps_get_free_size(caps),
                 (unsigned)heap_caps_get_largest_free_block(caps));
        offline_tts_asset_retry_scheduled = true;
        offline_tts_asset_retry_at_ms = now_ms + XIAOLE_VOICE_DATA_RETRY_INTERVAL_MS;
        return false;
    }
    read_ok = companion_s3_sd_storage_backend_read_committed(
        &sd_storage_backend, asset_path, sizeof(asset_path), voice_data,
        COMPANION_S3_OFFLINE_TTS_ASSET_BYTES, &bytes_read);
    if (!read_ok) {
        heap_caps_free(voice_data);
        offline_tts_asset_retry_scheduled = true;
        offline_tts_asset_retry_at_ms = now_ms + XIAOLE_VOICE_DATA_RETRY_INTERVAL_MS;
        ESP_LOGW(TAG, "Xiaole voice asset read failed; retry scheduled");
        return false;
    }
    if (bytes_read != COMPANION_S3_OFFLINE_TTS_ASSET_BYTES ||
        mbedtls_sha256(voice_data, bytes_read, digest, 0) != 0 ||
        memcmp(digest, k_offline_tts_manifest.sha256, sizeof(digest)) != 0) {
        offline_tts_asset_retry_scheduled = true;
        offline_tts_asset_retry_at_ms = now_ms + XIAOLE_VOICE_DATA_RETRY_INTERVAL_MS;
        ESP_LOGW(TAG, "Xiaole voice asset rejected bytes=%u expected=%u", (unsigned)bytes_read,
                 (unsigned)COMPANION_S3_OFFLINE_TTS_ASSET_BYTES);
        heap_caps_free(voice_data);
        return false;
    }

    voice = esp_tts_voice_set_init(&esp_tts_voice_xiaole, voice_data);
    if (voice == NULL) {
        heap_caps_free(voice_data);
        offline_tts_asset_retry_scheduled = true;
        offline_tts_asset_retry_at_ms = now_ms + XIAOLE_VOICE_DATA_RETRY_INTERVAL_MS;
        ESP_LOGW(TAG, "Xiaole voice-set initialization failed");
        return false;
    }
    tts = esp_tts_create(voice);
    if (tts == NULL) {
        esp_tts_voice_set_free(voice);
        heap_caps_free(voice_data);
        offline_tts_asset_retry_scheduled = true;
        offline_tts_asset_retry_at_ms = now_ms + XIAOLE_VOICE_DATA_RETRY_INTERVAL_MS;
        ESP_LOGW(TAG, "Xiaole TTS instance creation failed");
        return false;
    }
    offline_tts_voice_data = voice_data;
    offline_tts_voice = voice;
    offline_tts = tts;
    offline_tts_asset_verified = true;
    offline_tts_asset_retry_scheduled = false;
    ESP_LOGI(TAG, "Xiaole TTS asset verified bytes=%u psram_free=%u largest=%u",
             (unsigned)bytes_read, (unsigned)heap_caps_get_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps));
    return true;
}

static bool offline_submit_tts(void *context, const companion_s3_offline_dialogue_reply_t *reply) {
    offline_context_t *state = context;
    companion_s3_i2s_audio_backend_t *audio = state == NULL ? NULL : state->audio;
    int length;
    size_t written_samples = 0U;
    bool played = false;

    if (audio == NULL || reply == NULL || !reply->accepted || !reply->requires_tts ||
        reply->text_bytes == 0U || state == NULL ||
        offline_voice_runtime.state != COMPANION_S3_LOCAL_VOICE_RUNTIME_ACTIVE ||
        !offline_tts_asset_init(state->now_ms)) {
        return false;
    }
    if (esp_tts_parse_chinese(offline_tts, reply->text) == 0) {
        goto cleanup;
    }
    for (;;) {
        short *samples = esp_tts_stream_play(offline_tts, &length, 3U);
        if (length < 0 || (length > 0 && samples == NULL)) {
            goto cleanup;
        }
        if (length == 0) {
            played = written_samples != 0U;
            break;
        }
        for (size_t offset = 0U; offset < (size_t)length;) {
            const size_t remaining = (size_t)length - offset;
            const size_t chunk_samples = remaining < COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES
                                             ? remaining
                                             : COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES;
            if (!companion_s3_i2s_audio_backend_write_pcm(audio, &samples[offset], chunk_samples)) {
                goto cleanup;
            }
            written_samples += chunk_samples;
            offset += chunk_samples;
        }
    }
cleanup:
    offline_tts_release();
    ESP_LOGI(TAG, "offline TTS playback completed=%u written_samples=%u", played ? 1U : 0U,
             (unsigned)written_samples);
    return played;
}

static bool offline_play_feedback(const char *text, uint32_t now_ms) {
    size_t text_bytes;
    uint32_t request_id;
    companion_local_voice_request_t request;
    companion_s3_local_voice_runtime_result_t admission;
    companion_s3_offline_dialogue_reply_t reply;
    offline_context_t context = {
        .now_ms = now_ms,
        .audio = &i2s_audio_backend,
        .semantic = NULL,
        .affect_context = &u5_affect_context,
    };

    if (text == NULL || (text_bytes = strnlen(text, sizeof(reply.text))) == 0U ||
        text_bytes >= sizeof(reply.text)) {
        return false;
    }
    ++offline_voice_feedback_next_request_id;
    if (offline_voice_feedback_next_request_id == 0U) {
        ++offline_voice_feedback_next_request_id;
    }
    request_id = offline_voice_feedback_next_request_id;
    request = (companion_local_voice_request_t){
        .request_id = request_id,
        .actor_role = COMPANION_LOCAL_VOICE_ACTOR_USER,
        .monotonic_timestamp_ms = now_ms,
        .model_loaded = esp_sr_voice_ready,
        .mode = COMPANION_LOCAL_VOICE_MODE_OFFLINE,
        .intent = COMPANION_LOCAL_VOICE_INTENT_LOCAL_FEEDBACK,
        .physical_privacy = COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
        .logical_privacy = COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
        .audio_duration_ms = 0U,
        .transcript_bytes = 0U,
        .response_capacity_bytes = (uint32_t)text_bytes,
        .turn_count = 1U,
    };
    admission = companion_s3_local_voice_runtime_adapter_start(&offline_voice_runtime, &scheduler,
                                                               &local_voice_provider, &request);
    if (!admission.accepted) {
        ESP_LOGW(TAG, "offline voice feedback admission rejected reason=%u",
                 (unsigned)admission.reason);
        return false;
    }
    reply = (companion_s3_offline_dialogue_reply_t){
        .accepted = true,
        .reason = COMPANION_S3_DIALOGUE_OK,
        .act = COMPANION_S3_DIALOGUE_UNKNOWN,
        .intent = COMPANION_INTENT_STATUS_REQUEST,
        .requires_tts = true,
        .text_bytes = (uint16_t)text_bytes,
    };
    (void)memcpy(reply.text, text, text_bytes + 1U);
    const bool played = offline_submit_tts(&context, &reply);
    if (!companion_s3_local_voice_runtime_adapter_stop(&offline_voice_runtime, &scheduler,
                                                       &local_voice_provider)) {
        ESP_LOGW(TAG, "offline voice feedback reservation release failed");
        return false;
    }
    return played;
}

static struct {
    companion_s3_alarm_item_t item;
    short *samples;
    size_t sample_count;
    size_t offset;
    bool active;
    bool completed;
} alarm_playback;

static void finish_alarm_playback(bool played) {
    offline_tts_release();
    const bool released = companion_s3_local_voice_runtime_adapter_stop(
        &offline_voice_runtime, &scheduler, &local_voice_provider);
    ESP_LOGI(TAG, "alarm playback id=%lu played=%u released=%u",
             (unsigned long)alarm_playback.item.id, played ? 1U : 0U, released ? 1U : 0U);
    alarm_playback.completed = played;
    alarm_playback.active = played;
    alarm_playback.samples = NULL;
    alarm_playback.sample_count = 0U;
    alarm_playback.offset = 0U;
}

static void process_alarm_playback(uint32_t now_ms) {
    if (companion_s3_pair_usb_busy() || atomic_load(&cota_install_busy) ||
        atomic_load(&cota_first_busy) || atomic_load(&cota_trust_busy)) {
        if (alarm_playback.active && !alarm_playback.completed) {
            finish_alarm_playback(false);
        }
        return;
    }
    if (alarm_playback.active) {
        companion_s3_alarm_service_t *service = companion_s3_alarm_target_lock();
        if (service == NULL) {
            return;
        }
        bool current = false;
        for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
            if (service->state.items[i].id == alarm_playback.item.id &&
                service->pending_day[i] == alarm_playback.item.claimed_day &&
                service->state.items[i].enabled) {
                current = true;
            }
        }
        if (alarm_playback.completed) {
            companion_s3_alarm_complete(service, alarm_playback.item.id,
                                        alarm_playback.item.claimed_day);
        }
        companion_s3_alarm_target_unlock();
        if (alarm_playback.completed) {
            alarm_playback.active = false;
            return;
        }
        if (!current) {
            finish_alarm_playback(false);
            return;
        }
        if (alarm_playback.offset == alarm_playback.sample_count) {
            int length = 0;
            alarm_playback.samples = esp_tts_stream_play(offline_tts, &length, 3U);
            if (length < 0 || (length > 0 && alarm_playback.samples == NULL)) {
                finish_alarm_playback(false);
                return;
            }
            if (length == 0) {
                finish_alarm_playback(alarm_playback.sample_count != 0U);
                return;
            }
            alarm_playback.sample_count = (size_t)length;
            alarm_playback.offset = 0U;
        }
        const size_t remaining = alarm_playback.sample_count - alarm_playback.offset;
        const size_t chunk = remaining < COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES
                                 ? remaining
                                 : COMPANION_S3_AUDIO_PLAYBACK_MAX_SAMPLES;
        if (!companion_s3_i2s_audio_backend_write_pcm(
                &i2s_audio_backend, &alarm_playback.samples[alarm_playback.offset], chunk)) {
            finish_alarm_playback(false);
            return;
        }
        alarm_playback.offset += chunk;
        return;
    }
    if (!offline_voice_runtime_ready || scheduler.active_service != COMPANION_S3_SERVICE_NONE ||
        companion_s3_xiaozhi_interaction_owner_is_active(&xiaozhi_interaction_owner) ||
        xiaozhi_interaction_owner.start_pending ||
        xiaozhi_interaction_owner.autonomous_start_pending ||
        companion_s3_xiaozhi_wake_request_pending(&xiaozhi_wake_request) ||
        !offline_tts_asset_verified) {
        return;
    }
    companion_s3_alarm_service_t *service = companion_s3_alarm_target_lock();
    if (service == NULL) {
        return;
    }
    const bool due = companion_s3_alarm_take_due(service, (uint64_t)esp_timer_get_time() / 1000U,
                                                 &alarm_playback.item);
    companion_s3_alarm_target_unlock();
    if (!due) {
        return;
    }
    ++offline_voice_feedback_next_request_id;
    if (offline_voice_feedback_next_request_id == 0U) {
        ++offline_voice_feedback_next_request_id;
    }
    const companion_local_voice_request_t request = {
        .request_id = offline_voice_feedback_next_request_id,
        .actor_role = COMPANION_LOCAL_VOICE_ACTOR_USER,
        .monotonic_timestamp_ms = now_ms,
        .model_loaded = offline_tts_asset_verified,
        .mode = COMPANION_LOCAL_VOICE_MODE_OFFLINE,
        .intent = COMPANION_LOCAL_VOICE_INTENT_LOCAL_FEEDBACK,
        .physical_privacy = COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
        .logical_privacy = COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED,
        .response_capacity_bytes = (uint32_t)strlen(alarm_playback.item.label),
        .turn_count = 1U,
    };
    if (!companion_s3_local_voice_runtime_adapter_start(&offline_voice_runtime, &scheduler,
                                                        &local_voice_provider, &request)
             .accepted) {
        return;
    }
    alarm_playback.active = true;
    alarm_playback.completed = false;
    if (!offline_tts_asset_init(now_ms) ||
        esp_tts_parse_chinese(offline_tts, alarm_playback.item.label) == 0) {
        finish_alarm_playback(false);
    }
}

static void process_offline_voice_feedback(uint32_t now_ms) {
    const char *text;

    if (!offline_voice_runtime_ready ||
        offline_voice_feedback_pending == OFFLINE_VOICE_FEEDBACK_NONE) {
        return;
    }
    switch (offline_voice_feedback_pending) {
    case OFFLINE_VOICE_FEEDBACK_WAKE:
        text = "我在呢。";
        break;
    case OFFLINE_VOICE_FEEDBACK_TIMEOUT:
        text = "我没听清，请再说一次。";
        break;
    case OFFLINE_VOICE_FEEDBACK_CLOUD_UNAVAILABLE:
        text = "网络暂不可用，我会继续听本地指令。";
        break;
    case OFFLINE_VOICE_FEEDBACK_NONE:
    default:
        offline_voice_feedback_pending = OFFLINE_VOICE_FEEDBACK_NONE;
        return;
    }
    if (!offline_play_feedback(text, now_ms)) {
        ESP_LOGW(TAG, "offline voice feedback playback failed kind=%u",
                 (unsigned)offline_voice_feedback_pending);
    }
    offline_voice_feedback_pending = OFFLINE_VOICE_FEEDBACK_NONE;
}

static void process_offline_u5_decision(uint32_t now_ms) {
    companion_s3_offline_voice_u5_decision_t decision;
    const char *text;

    if (!offline_voice_runtime_ready || !companion_s3_offline_voice_target_backend_take_u5_decision(
                                            &offline_voice_backend, &decision)) {
        return;
    }
    text = decision.accepted ? "安全系统已确认。" : "为了安全，我不能执行这个请求。";
    if (!offline_play_feedback(text, now_ms)) {
        ESP_LOGW(TAG, "offline U5 decision TTS failed request=%lu accepted=%s",
                 (unsigned long)decision.request_id, decision.accepted ? "true" : "false");
        return;
    }
    if (!companion_s3_offline_voice_target_backend_complete_u5_decision(&offline_voice_backend,
                                                                        decision.request_id)) {
        ESP_LOGW(TAG, "offline U5 decision acknowledgement failed request=%lu",
                 (unsigned long)decision.request_id);
    }
}

static void process_offline_voice(uint32_t now_ms) {
    companion_s3_offline_dialogue_semantic_t semantic;
    companion_local_voice_request_t request;
    companion_s3_local_voice_runtime_result_t admission;
    companion_s3_offline_dialogue_reply_t reply;
    offline_context_t context = {
        .now_ms = now_ms,
        .audio = &i2s_audio_backend,
        .affect_context = &u5_affect_context,
        .telemetry_facts = &u5_telemetry_facts,
    };
    companion_s3_offline_dialogue_callbacks_t callbacks = {
        .context = &context,
        .query_context = offline_query_context,
        .submit_tts = offline_submit_tts,
    };

    if (!offline_voice_runtime_ready || !companion_s3_offline_voice_target_backend_take_semantic(
                                            &offline_voice_backend, &semantic)) {
        return;
    }
    context.semantic = &semantic;
    request = (companion_local_voice_request_t){
        .request_id = semantic.request_id,
        .actor_role = COMPANION_LOCAL_VOICE_ACTOR_USER,
        .monotonic_timestamp_ms = now_ms,
        .model_loaded = esp_sr_voice_ready,
        .mode = COMPANION_LOCAL_VOICE_MODE_OFFLINE,
        .intent = COMPANION_LOCAL_VOICE_INTENT_LOCAL_NON_CAPTURE,
        .physical_privacy = semantic.physical_privacy,
        .logical_privacy = semantic.logical_privacy,
        .audio_duration_ms = semantic.audio_duration_ms,
        .transcript_bytes = semantic.transcript_bytes,
        .response_capacity_bytes = sizeof(reply.text) - 1U,
        .turn_count = 1U,
    };
    admission = companion_s3_local_voice_runtime_adapter_start(&offline_voice_runtime, &scheduler,
                                                               &local_voice_provider, &request);
    if (!admission.accepted) {
        ESP_LOGW(TAG, "offline voice admission rejected reason=%u", (unsigned)admission.reason);
        offline_deferred_intent = (offline_deferred_intent_t){0};
        return;
    }
    if (!companion_s3_local_voice_runtime_adapter_handle_dialogue(
            &offline_voice_runtime, &scheduler, &local_voice_provider, &semantic, &callbacks,
            now_ms, &reply)) {
        ESP_LOGW(TAG, "offline dialogue rejected reason=%u",
                 (unsigned)offline_voice_runtime.last_reason);
        offline_deferred_intent = (offline_deferred_intent_t){0};
        return;
    }

    /* Status replies are informational and are complete after local TTS. All
     * other intents use the exact frame staged by ESP-SR, but only now enter
     * the serialized target runtime and U5 decision path. */
    if (reply.intent != COMPANION_INTENT_STATUS_REQUEST) {
        if (!offline_deferred_intent.pending ||
            offline_deferred_intent.request_id != semantic.request_id ||
            !companion_s3_target_runtime_submit_intent(
                &target_runtime, COMPANION_S3_TARGET_INTENT_SOURCE_OFFLINE_VOICE,
                offline_deferred_intent.frame, offline_deferred_intent.frame_length,
                offline_deferred_intent.request_id)) {
            ESP_LOGW(TAG, "offline action handoff rejected request=%lu",
                     (unsigned long)semantic.request_id);
        }
    }
    offline_deferred_intent = (offline_deferred_intent_t){0};
}

static bool voice_write_uart(void *context, const uint8_t *frame, size_t frame_length) {
    companion_uart_frame_t decoded;

    (void)context;
    if (offline_deferred_intent.pending ||
        companion_uart_decode_intent(frame, frame_length, &decoded) != COMPANION_UART_OK ||
        decoded.request_id == 0U || frame_length != sizeof(offline_deferred_intent.frame)) {
        return false;
    }
    (void)memcpy(offline_deferred_intent.frame, frame, frame_length);
    offline_deferred_intent.frame_length = frame_length;
    offline_deferred_intent.request_id = decoded.request_id;
    offline_deferred_intent.pending = true;
    return true;
}

static bool enqueue_online_ai_intent(void *context, const uint8_t *frame, size_t frame_length,
                                     uint32_t request_id) {
    companion_s3_online_ai_intent_t intent;

    (void)context;
    if (online_ai_intent_queue == NULL || frame == NULL || request_id == 0U ||
        frame_length != sizeof(intent.frame)) {
        return false;
    }
    intent = (companion_s3_online_ai_intent_t){
        .frame_length = frame_length,
        .request_id = request_id,
    };
    (void)memcpy(intent.frame, frame, frame_length);
    return xQueueSend(online_ai_intent_queue, &intent, 0U) == pdTRUE;
}

static bool enqueue_xiaozhi_observation(void *context,
                                        const companion_s3_xiaozhi_server_event_t *event,
                                        uint32_t received_at_ms) {
    bool queued = false;

    if (context == NULL || event == NULL) {
        return false;
    }
    queued = companion_s3_xiaozhi_observation_bridge_enqueue(context, event, received_at_ms);
    if (event->type == COMPANION_S3_XIAOZHI_EVENT_LLM &&
        companion_s3_xiaozhi_assistant_affect_bridge_enqueue(&xiaozhi_assistant_affect_bridge,
                                                             event)) {
        queued = true;
    }
    return queued;
}

#define COMPANION_S3_XIAOZHI_OBSERVATIONS_PER_TURN (1U)

static void process_xiaozhi_observations(uint32_t now_ms) {
    companion_s3_perception_observation_t observation;
    size_t processed = 0U;

    if (!u5_uart_ready || !ai_target_ready) {
        return;
    }
    while (
        processed < COMPANION_S3_XIAOZHI_OBSERVATIONS_PER_TURN &&
        companion_s3_xiaozhi_observation_bridge_take(&xiaozhi_observation_bridge, &observation)) {
        const companion_s3_ai_session_result_t result =
            companion_s3_ai_target_composition_submit_observation(&ai_target_composition,
                                                                  &observation, now_ms);
        if (!result.accepted) {
            ESP_LOGW(TAG, "Xiaozhi text context discarded reason=%u", (unsigned)result.reason);
        }
        ++processed;
    }
}

static void process_xiaozhi_assistant_affect(void) {
    if (!u5_uart_ready) {
        return;
    }
    if (!xiaozhi_assistant_affect_tx_pending) {
        xiaozhi_assistant_affect_tx_pending = companion_s3_xiaozhi_assistant_affect_bridge_take(
            &xiaozhi_assistant_affect_bridge, &xiaozhi_assistant_affect_tx);
    }
    if (xiaozhi_assistant_affect_tx_pending &&
        companion_s3_u5_uart_backend_send_assistant_affect(&u5_uart_backend,
                                                           &xiaozhi_assistant_affect_tx)) {
        xiaozhi_assistant_affect_tx_pending = false;
    } else if (xiaozhi_assistant_affect_tx_pending) {
        ESP_LOGD(TAG, "assistant affect UART send deferred");
    }
}

static void initialize_xiaozhi_assistant_affect_bridge(void) {
    companion_s3_xiaozhi_observation_bridge_init(&xiaozhi_observation_bridge);
    companion_s3_xiaozhi_assistant_affect_bridge_init(&xiaozhi_assistant_affect_bridge);
    xiaozhi_assistant_affect_tx = (companion_uart_assistant_affect_frame_t){0};
    xiaozhi_assistant_affect_tx_pending = false;
}

static void process_online_ai_intents(void) {
    companion_s3_online_ai_intent_t intent;

    if (online_ai_intent_queue == NULL ||
        xQueuePeek(online_ai_intent_queue, &intent, 0U) != pdTRUE) {
        return;
    }
    if (!companion_s3_target_runtime_submit_intent(
            &target_runtime, COMPANION_S3_TARGET_INTENT_SOURCE_ONLINE_AI, intent.frame,
            intent.frame_length, intent.request_id)) {
        return;
    }
    if (xQueueReceive(online_ai_intent_queue, &intent, 0U) != pdTRUE) {
        ESP_LOGE(TAG, "online AI intent queue lost submitted item");
    }
}

static bool forward_observation_frame(void *context, const uint8_t *frame, size_t frame_length,
                                      uint32_t request_id) {
    (void)context;
    (void)request_id;
    return companion_s3_u5_uart_backend_write(&u5_uart_backend, frame, frame_length);
}

static bool forward_runtime_intent(void *context, const uint8_t *frame, size_t frame_length,
                                   uint32_t request_id) {
    companion_uart_frame_t decoded = {0};
    (void)context;
    const bool decoded_ok =
        companion_uart_decode_intent(frame, frame_length, &decoded) == COMPANION_UART_OK;
    const bool written = companion_s3_u5_uart_backend_write(&u5_uart_backend, frame, frame_length);

    ESP_LOGI(TAG,
             "U5 intent transmit request=%lu sequence=%lu intent=%u bytes=%u decoded=%u "
             "complete=%u",
             (unsigned long)request_id, (unsigned long)(decoded_ok ? decoded.sequence : 0U),
             (unsigned int)(decoded_ok ? decoded.intent : COMPANION_INTENT_COUNT),
             (unsigned)frame_length, decoded_ok ? 1U : 0U, written ? 1U : 0U);
    return written;
}

static const companion_s3_esp_sr_command_binding_t VOICE_BINDINGS[] = {
    {.model_command_id = 1U, .intent = COMPANION_INTENT_STOP},
    {.model_command_id = 2U, .intent = COMPANION_INTENT_DANCE},
    {.model_command_id = 3U, .intent = COMPANION_INTENT_LOOK_AT},
    {.model_command_id = 4U, .intent = COMPANION_INTENT_MOVE_LINEAR},
    {.model_command_id = 5U, .intent = COMPANION_INTENT_TURN},
    {.model_command_id = 6U, .intent = COMPANION_INTENT_POSE},
    {.model_command_id = 7U, .intent = COMPANION_INTENT_SPEAK},
    {.model_command_id = 8U, .intent = COMPANION_INTENT_PHOTO_REQUEST},
    {.model_command_id = 9U, .intent = COMPANION_INTENT_STATUS_REQUEST},
    {.model_command_id = 10U, .intent = COMPANION_INTENT_HOME_REQUEST},
};

static const char *const VOICE_COMMAND_PHRASES[] = {
    "ting zhi",      "tiao wu",  "kan zhe li",          "wang qian zou",      "zhuan shen",
    "bai ge zi shi", "shuo hua", "pai zhang zhao pian", "bao gao zhuang tai", "kong zhi jia ju",
};

#if COMPANION_S3_PRODUCT_AUDIO_ENABLED
static bool esp_sr_model_partition_is_provisioned(void) {
    const esp_partition_t *model_partition;
    const void *mapped_header = NULL;
    esp_partition_mmap_handle_t mapping;
    uint32_t model_count = 0U;
    const uint32_t minimum_model_record_bytes = 4U + 32U + 4U;

    model_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                               ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "model");
    if (model_partition == NULL || model_partition->size < sizeof(model_count)) {
        return false;
    }
    /* Match ESP-SR's mmap loader. On encrypted devices the model partition
     * flag does not describe its mapped bytes, so esp_partition_read() can
     * return ciphertext here while the loader sees the decrypted catalog. */
    if (esp_partition_mmap(model_partition, 0U, sizeof(model_count), ESP_PARTITION_MMAP_DATA,
                           &mapped_header, &mapping) != ESP_OK) {
        return false;
    }
    (void)memcpy(&model_count, mapped_header, sizeof(model_count));
    esp_partition_munmap(mapping);
    /* Reject an erased or invalid count before the loader allocates from it. */
    return model_count > 0U && model_count != UINT32_MAX &&
           model_count <= model_partition->size / minimum_model_record_bytes;
}
#endif

static bool init_esp_sr_voice(void) {
    const companion_s3_esp_sr_voice_model_config_t model_config = {
        .model_partition_label = "model",
        .language = "cn",
        .bindings = VOICE_BINDINGS,
        .command_phrases = VOICE_COMMAND_PHRASES,
        .command_count = sizeof(VOICE_BINDINGS) / sizeof(VOICE_BINDINGS[0]),
        .minimum_confidence_milli = 800U,
        .command_window_ms = 3000U,
        .command_detection_threshold = 0.60F,
    };
    const companion_s3_esp_sr_voice_runtime_config_t runtime_config = {
        .context = &voice_context,
        .read_pcm = voice_read_pcm,
        .detect_wake = voice_detect_wake,
        .detect_command = voice_detect_command,
        .write_uart = voice_write_uart,
        .on_command_event = offline_voice_on_command_event,
        /* Match official Xiaozhi AudioService: read one 10 ms slice per input
         * iteration. The ESP-SR AFE accumulates slices to its own feed chunk,
         * while this keeps the WakeNet input cadence continuous. */
        .pcm_samples = 160U,
        .pcm_sample_rate_hz = 16000U,
        .minimum_confidence_milli = 800U,
        .command_timeout_ms = 3000U,
        .intent_deadline_ms = 1000U,
    };

    /* The default product image is fail-closed. Only the explicitly selected
     * peripheral HIL profile releases the already-wired I2S path. */
    if (!companion_s3_i2s_audio_backend_physical_binding_released()) {
        ESP_LOGI(TAG, "I2S audio binding is not physically released; voice remains disabled");
        return false;
    }
#if COMPANION_S3_HIL_AUDIO_ADMIT
    /* The peripheral HIL profile verifies the raw INMP441 path independently
     * of the optional ESP-SR model assets.  The model partition is deliberately
     * empty on a fresh board, and esp_srmodel_init() is not safe for that input;
     * do not let an absent model prevent an electrical/audio capture check. */
    if (!companion_s3_i2s_audio_backend_init(&i2s_audio_backend) ||
        !companion_s3_audio_target_bind(&audio_target, companion_s3_i2s_audio_backend_ops(),
                                        &i2s_audio_backend) ||
        !companion_s3_audio_target_prepare(&audio_target) ||
        !companion_s3_audio_target_start(&audio_target)) {
        ESP_LOGW(TAG, "HIL audio capture path unavailable; retaining fail-closed state");
        if (audio_target.state == COMPANION_S3_AUDIO_TARGET_ACTIVE) {
            (void)companion_s3_audio_target_stop(&audio_target);
        }
        if (audio_target.state == COMPANION_S3_AUDIO_TARGET_READY) {
            (void)companion_s3_audio_target_deinit(&audio_target);
        }
        return false;
    }
    companion_s3_hil_audio_probe();
#if COMPANION_S3_HIL_AUDIO_PLAYBACK_ADMIT
    companion_s3_hil_audio_playback_probe();
#endif
    if (audio_target.state == COMPANION_S3_AUDIO_TARGET_ACTIVE) {
        (void)companion_s3_audio_target_stop(&audio_target);
    }
    if (audio_target.state == COMPANION_S3_AUDIO_TARGET_READY) {
        (void)companion_s3_audio_target_deinit(&audio_target);
    }
    return false;
#endif
#if COMPANION_S3_PRODUCT_AUDIO_ENABLED
    /* ESP-SR v2.4.1 dereferences an empty catalog. Inspect the on-flash
     * package header before entering its initializer so a fresh board stays
     * fail-closed while a provisioned product board reaches the real model. */
    if (!esp_sr_model_partition_is_provisioned()) {
        ESP_LOGW(TAG, "ESP-SR model partition is empty or unreadable; voice model disabled");
        return false;
    }
#endif
    if (!companion_s3_i2s_audio_backend_init(&i2s_audio_backend) ||
        !companion_s3_audio_target_bind(&audio_target, companion_s3_i2s_audio_backend_ops(),
                                        &i2s_audio_backend) ||
        !companion_s3_audio_target_prepare(&audio_target) || !u5_uart_ready ||
        !companion_s3_esp_sr_voice_model_backend_init(&esp_sr_voice_model, &model_config) ||
        !companion_s3_esp_sr_voice_runtime_init(&esp_sr_voice_runtime, &runtime_config) ||
        !companion_s3_esp_sr_voice_service_init(&esp_sr_voice_service, &esp_sr_voice_model,
                                                &esp_sr_voice_runtime) ||
        !companion_s3_audio_target_start(&audio_target)) {
        ESP_LOGW(TAG, "ESP-SR target voice unavailable; preserving other services");
        companion_s3_esp_sr_voice_model_backend_deinit(&esp_sr_voice_model);
        if (audio_target.state == COMPANION_S3_AUDIO_TARGET_ACTIVE) {
            (void)companion_s3_audio_target_stop(&audio_target);
        }
        if (audio_target.state == COMPANION_S3_AUDIO_TARGET_READY) {
            (void)companion_s3_audio_target_deinit(&audio_target);
        }
        (void)companion_s3_esp_sr_voice_service_init(&esp_sr_voice_service, NULL, NULL);
        return false;
    }
    esp_sr_voice_ready = true;
    return true;
}

static void process_esp_sr_voice(uint32_t now_ms) {
    const companion_s3_esp_sr_voice_runtime_state_t previous_state = esp_sr_voice_runtime.state;
    const uint32_t previous_sequence = esp_sr_voice_runtime.next_sequence;

    if (!esp_sr_voice_ready) {
        return;
    }
    voice_context.now_ms = now_ms;
    if (!companion_s3_esp_sr_voice_service_step(&esp_sr_voice_service, now_ms)) {
        ESP_LOGW(TAG, "ESP-SR recognition unavailable service=%u runtime_state=%u reason=%u",
                 (unsigned)esp_sr_voice_service.state, (unsigned)esp_sr_voice_runtime.state,
                 (unsigned)esp_sr_voice_runtime.last_reason);
        esp_sr_voice_ready = false;
        return;
    }
    if (previous_state == COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_COMMAND &&
        esp_sr_voice_runtime.state == COMPANION_S3_ESP_SR_VOICE_RUNTIME_WAIT_WAKE &&
        !companion_s3_xiaozhi_wake_request_pending(&xiaozhi_wake_request) &&
        !xiaozhi_target.connected) {
        if (!companion_s3_esp_sr_voice_model_backend_reset_stream(&esp_sr_voice_model)) {
            ESP_LOGW(TAG, "ESP-SR local stream reset failed");
            esp_sr_voice_ready = false;
            return;
        }
        if (esp_sr_voice_runtime.last_reason == COMPANION_S3_ESP_SR_VOICE_RUNTIME_OK &&
            esp_sr_voice_runtime.next_sequence == previous_sequence) {
            queue_offline_voice_feedback(OFFLINE_VOICE_FEEDBACK_TIMEOUT);
        }
    }
}

static void online_ai_task(void *argument) {
    (void)argument;
    for (;;) {
        if (!online_ai_task_ready ||
            !companion_s3_online_ai_target_service_step(&online_ai_target_service)) {
            online_ai_task_ready = false;
            vTaskDelete(NULL);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
}

static bool start_lan(void *context, companion_s3_lan_http_runtime_t *lan_runtime) {
    esp_err_t status;
    (void)context;
    if (lan_runtime == NULL) {
        ESP_LOGE(TAG, "LAN start rejected: runtime argument is null");
        return false;
    }
    status = companion_s3_lan_http_server_start(lan_runtime);
    if (status != ESP_OK) {
        ESP_LOGW(TAG, "LAN HTTP start unavailable err=%s (0x%x); offline runtime may continue",
                 esp_err_to_name(status), (unsigned)status);
        return false;
    }
    ESP_LOGI(TAG, "LAN HTTP server started");
    if (!companion_cota_remote_bridge_start(cota_pair_record.ready ? &cota_pair_record.record
                                                                   : NULL))
        ESP_LOGW(TAG, "Outbound OTA transport unavailable; local OTA authorization unchanged");
    return true;
}

static bool stop_lan(void *context) {
    (void)context;
    companion_cota_remote_bridge_stop();
    return companion_s3_lan_http_server_stop() == ESP_OK;
}

static bool is_lan_attached(void *context) {
    (void)context;
    return companion_s3_lan_http_server_is_attached();
}

static bool begin_stop_lan(void *context) {
    (void)context;
    companion_cota_remote_bridge_stop();
    return companion_s3_lan_http_server_begin_stop() == ESP_OK;
}

static companion_s3_target_take_result_t take_intent(void *context, uint8_t *frame,
                                                     size_t frame_capacity, size_t *frame_length,
                                                     uint32_t *request_id) {
    (void)context;
    return companion_s3_lan_http_server_take_intent(frame, frame_capacity, frame_length,
                                                    request_id);
}

static bool complete_intent(void *context, uint32_t request_id) {
    (void)context;
    return companion_s3_lan_http_server_complete(request_id);
}

static companion_s3_target_decision_read_result_t
read_u5_decision(void *context, uint8_t *frame, size_t frame_capacity, size_t *frame_length) {
    companion_uart_decision_frame_t decision = {0};
    (void)context;

    if (!companion_s3_u5_uart_backend_take_decision(&u5_uart_backend, frame, frame_capacity,
                                                    frame_length)) {
        ESP_LOGW(TAG, "U5 decision parser read failed");
        return COMPANION_S3_TARGET_DECISION_READ_ERROR;
    }
    if (*frame_length != 0U) {
        const bool decoded =
            companion_uart_decode_decision(frame, *frame_length, &decision) == COMPANION_UART_OK;
        const bool correlated = decoded && target_runtime.in_flight_request_id != 0U &&
                                decision.request_id == target_runtime.in_flight_request_id &&
                                decision.sequence == target_runtime.in_flight_sequence;

        ESP_LOGI(TAG,
                 "U5 decision parsed request=%lu sequence=%lu bytes=%u decoded=%u "
                 "correlation=%s expected_request=%lu expected_sequence=%lu",
                 (unsigned long)(decoded ? decision.request_id : 0U),
                 (unsigned long)(decoded ? decision.sequence : 0U), (unsigned)*frame_length,
                 decoded ? 1U : 0U, correlated ? "match" : "mismatch",
                 (unsigned long)target_runtime.in_flight_request_id,
                 (unsigned long)target_runtime.in_flight_sequence);
    }
    return *frame_length == 0U ? COMPANION_S3_TARGET_DECISION_READ_EMPTY
                               : COMPANION_S3_TARGET_DECISION_READ_FRAME;
}

static bool publish_u5_decision(void *context, uint32_t request_id,
                                const companion_s3_target_decision_t *decision) {
    (void)context;
    if (decision == NULL || request_id == 0U || decision->request_id != request_id) {
        return false;
    }
    ESP_LOGI(TAG, "U5 decision request=%lu sequence=%lu accepted=%s reason=%u",
             (unsigned long)decision->request_id, (unsigned long)decision->sequence,
             decision->accepted ? "true" : "false", (unsigned int)decision->reason);
    const bool xiaozhi_published = companion_s3_xiaozhi_target_publish_espclaw_decision(
        &xiaozhi_target, request_id, decision->accepted, (uint32_t)decision->reason);
    ESP_LOGI(TAG, "U5 decision Xiaozhi publication request=%lu result=%s",
             (unsigned long)request_id, xiaozhi_published ? "queued" : "not-pending");
    if (target_runtime.in_flight_source == COMPANION_S3_TARGET_INTENT_SOURCE_ONLINE_AI) {
        return companion_s3_online_ai_target_service_submit_u5_decision(
            &online_ai_target_service, request_id, decision->accepted);
    }
    if (target_runtime.in_flight_source == COMPANION_S3_TARGET_INTENT_SOURCE_OFFLINE_VOICE) {
        return companion_s3_offline_voice_target_backend_publish_u5_decision(
            &offline_voice_backend, request_id, decision->accepted);
    }
    return true;
}

static bool read_connectivity(void *context, companion_s3_connectivity_t *connectivity) {
    (void)context;
    return companion_s3_network_state_read(&network_state, connectivity);
}

static bool read_espclaw_status(void *context, char *output, size_t output_size) {
    companion_s3_connectivity_t connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
    const char *connectivity_name = "unknown";
    int written;

    (void)context;
    if (output == NULL || output_size == 0U) {
        return false;
    }
    if (companion_s3_network_state_read(&network_state, &connectivity)) {
        switch (connectivity) {
        case COMPANION_S3_CONNECTIVITY_ONLINE:
            connectivity_name = "online";
            break;
        case COMPANION_S3_CONNECTIVITY_DEGRADED:
            connectivity_name = "degraded";
            break;
        case COMPANION_S3_CONNECTIVITY_OFFLINE:
            connectivity_name = "offline";
            break;
        case COMPANION_S3_CONNECTIVITY_UNKNOWN:
        default:
            break;
        }
    }
    written = snprintf(output, output_size,
                       "S3 is running; ESP-Claw is available; network=%s; U5 link=%s; "
                       "snapshot=read-only local status.",
                       connectivity_name, u5_uart_ready ? "uart-ready" : "unavailable");
    return written > 0 && (size_t)written < output_size;
}

static bool cancel_queued_intents(void *context) {
    (void)context;
    return companion_s3_lan_http_server_cancel_queued_intents();
}

static bool authorize_xiaozhi_interaction(void *context, const companion_s3_session_grant_t *grant,
                                          bool require_administrator) {
    (void)context;
    return companion_s3_lan_http_server_authorize_session(grant, require_administrator);
}

#if defined(CONFIG_COMPANION_COTA_STORAGE_WITNESS) && CONFIG_COMPANION_COTA_STORAGE_WITNESS
static void cota_storage_emit(const companion_cota_storage_range_t *range, void *context) {
    (void)context;
    static const char hex[] = "0123456789abcdef";
    char md5[33], sha256[65];
    for (size_t i = 0U; i < sizeof(range->sha256); ++i) {
        sha256[2U * i] = hex[range->sha256[i] >> 4U];
        sha256[2U * i + 1U] = hex[range->sha256[i] & 15U];
        if (i < sizeof(range->md5)) {
            md5[2U * i] = hex[range->md5[i] >> 4U];
            md5[2U * i + 1U] = hex[range->md5[i] & 15U];
        }
    }
    md5[32] = 0;
    sha256[64] = 0;
    ESP_LOGI(TAG, "COTA STORAGE range=%s address=0x%08lx bytes=%lu md5=%s sha256=%s", range->name,
             (unsigned long)range->address, (unsigned long)range->bytes, md5, sha256);
}
#endif

#if defined(CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT) && CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT
#include "driver/usb_serial_jtag.h"
#include "mbedtls/base64.h"
static char cota_snapshot_line[5517];

static bool cota_snapshot_emit(bool header, const uint8_t *wire, size_t bytes, void *context) {
    (void)context;
    size_t encoded = 0U;
    memcpy(cota_snapshot_line, header ? "COTASNAP H " : "COTASNAP F ", 11U);
    if (mbedtls_base64_encode((unsigned char *)cota_snapshot_line + 11U,
                              sizeof(cota_snapshot_line) - 12U, &encoded, wire, bytes) != 0) {
        return false;
    }
    cota_snapshot_line[11U + encoded] = '\n';
    const size_t total = 12U + encoded;
    for (size_t offset = 0U; offset < total;) {
        const size_t bytes_to_write = total - offset > 1024U ? 1024U : total - offset;
        const int sent = usb_serial_jtag_write_bytes(cota_snapshot_line + offset, bytes_to_write,
                                                     pdMS_TO_TICKS(500U));
        if (sent != (int)bytes_to_write) {
            return false;
        }
        offset += bytes_to_write;
    }
    return usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(500U)) == ESP_OK;
}
#endif

#if defined(CONFIG_COMPANION_COTA_FE_KEY_INSTALL) && CONFIG_COMPANION_COTA_FE_KEY_INSTALL
#include "driver/usb_serial_jtag.h"
#include "mbedtls/base64.h"
static char cota_fe_line[336];

static bool cota_fe_emit(const uint8_t *hello, size_t bytes, void *context) {
    (void)context;
    size_t encoded = 0U;
    memcpy(cota_fe_line, "COTAFE H ", 9U);
    if (mbedtls_base64_encode((unsigned char *)cota_fe_line + 9U, sizeof(cota_fe_line) - 10U,
                              &encoded, hello, bytes) != 0) {
        return false;
    }
    cota_fe_line[9U + encoded] = '\n';
    const size_t total = 10U + encoded;
    return usb_serial_jtag_write_bytes(cota_fe_line, total, pdMS_TO_TICKS(500U)) == (int)total &&
           usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(500U)) == ESP_OK;
}

static bool cota_fe_receive(uint8_t *reply, size_t bytes, void *context) {
    (void)context;
    const TickType_t start = xTaskGetTickCount();
    size_t used = 0U;
    while ((TickType_t)(xTaskGetTickCount() - start) < pdMS_TO_TICKS(60000U) && used < 78U) {
        char c;
        if (usb_serial_jtag_read_bytes(&c, 1U, pdMS_TO_TICKS(20U)) != 1) {
            continue;
        }
        if (c == '\n') {
            size_t decoded = 0U;
            const bool ok =
                used == 77U && memcmp(cota_fe_line, "COTAFE R ", 9U) == 0 &&
                mbedtls_base64_decode(reply, bytes, &decoded, (unsigned char *)cota_fe_line + 9U,
                                      used - 9U) == 0 &&
                decoded == bytes;
            return ok && usb_serial_jtag_read_bytes(&c, 1U, 0U) == 0;
        }
        if (c < ' ' || c > '~') {
            return false;
        }
        cota_fe_line[used++] = c;
    }
    return false;
}
#endif

void app_main(void) {
    (void)companion_s3_pair_usb_init(cota_pair_usb_idle, NULL);
    cota_pair_observe_stage(1U);
#if defined(CONFIG_COMPANION_COTA_NVS_PRESERVE) && CONFIG_COMPANION_COTA_NVS_PRESERVE
    const companion_cota_nvs_preserve_status_t preserved = companion_cota_nvs_preserve_run();
    ESP_LOGI(TAG, "COTA NVS preservation result=%u source_counter=%lu writes=%u unchanged=%u",
             (unsigned)preserved.result, (unsigned long)preserved.source_counter, preserved.writes,
             (unsigned)preserved.nvs_unchanged);
#if defined(CONFIG_COMPANION_COTA_STORAGE_WITNESS) && CONFIG_COMPANION_COTA_STORAGE_WITNESS
    const companion_cota_storage_status_t storage =
        companion_cota_storage_witness_run(&preserved, cota_storage_emit, NULL);
    ESP_LOGI(TAG, "COTA STORAGE result=%u ranges=%u covered_bytes=%lu", (unsigned)storage.result,
             storage.ranges, (unsigned long)storage.covered_bytes);
#if defined(CONFIG_COMPANION_COTA_FE_KEY_INSTALL) && CONFIG_COMPANION_COTA_FE_KEY_INSTALL
    usb_serial_jtag_driver_config_t fe_usb = {.tx_buffer_size = 1024U, .rx_buffer_size = 128U};
    companion_cota_fe_status_t fe = {.result = COMPANION_COTA_FE_TRANSPORT_REJECTED};
    if (!usb_serial_jtag_is_driver_installed() &&
        usb_serial_jtag_driver_install(&fe_usb) == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(2000U));
        fe = companion_cota_fe_install_run(&preserved, &storage, cota_fe_emit, cota_fe_receive,
                                           NULL);
        (void)usb_serial_jtag_driver_uninstall();
    }
    ESP_LOGI(TAG, "COTA FE result=%u write_attempts=%u", (unsigned)fe.result, fe.write_attempts);
#endif
#if defined(CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT) && CONFIG_COMPANION_COTA_STORAGE_SNAPSHOT
    usb_serial_jtag_driver_config_t snapshot_usb = {.tx_buffer_size = 8192U,
                                                    .rx_buffer_size = 256U};
    companion_cota_snapshot_status_t snapshot = {.result =
                                                     COMPANION_COTA_SNAPSHOT_TRANSPORT_REJECTED};
    if (!usb_serial_jtag_is_driver_installed() &&
        usb_serial_jtag_driver_install(&snapshot_usb) == ESP_OK) {
        /* Allow the existing COM23 capture to open after a controlled reset. */
        vTaskDelay(pdMS_TO_TICKS(2000U));
        snapshot =
            companion_cota_storage_snapshot_run(&preserved, &storage, cota_snapshot_emit, NULL);
        (void)usb_serial_jtag_driver_uninstall();
    }
    ESP_LOGI(TAG, "COTA SNAPSHOT result=%u frames=%u covered_bytes=%lu", (unsigned)snapshot.result,
             snapshot.frames, (unsigned long)snapshot.covered_bytes);
#endif
#endif
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
#if defined(CONFIG_COMPANION_COTA_FIRST_PROVISION) && CONFIG_COMPANION_COTA_FIRST_PROVISION
    const companion_cota_provision_status_t provision = companion_cota_first_provision_run();
    ESP_LOGI(TAG, "COTA maintenance result=%u source_counter=%lu policy_epoch=%lu writes=%u",
             (unsigned)provision.result, (unsigned long)provision.source_counter,
             (unsigned long)provision.policy_epoch, provision.records_written);
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
    bool wifi_credentials_ready = false;
    companion_s3_xiaozhi_interaction_callbacks_t xiaozhi_callbacks;

    if (!companion_s3_cota_measure_running_image()) {
        ESP_LOGW(TAG, "COTA running image measurement unavailable");
    }
    companion_s3_network_state_init(&network_state);
    if (!companion_cota_read_service_bind_snapshot(&cota_read_service, cota_snapshot_produce,
                                                   NULL) ||
        !companion_cota_read_service_bind_source_snapshot(
            &cota_read_service, cota_first_source_snapshot_produce, NULL) ||
        !companion_cota_read_service_bind_successor_snapshot(&cota_read_service,
                                                             cota_successor_snapshot_produce)) {
        ESP_LOGW(TAG, "COTA SNAPSHOT producer unavailable; reverse status remains fail-closed");
    }
    if (!companion_s3_session_id_source_init(&session_id_source, target_session_entropy, NULL)) {
        ESP_LOGW(TAG,
                 "target session ID entropy source unavailable; session bootstrap remains off");
    }
    if (session_id_source.initialized &&
        !companion_s3_administrator_pairing_init(
            &administrator_pairing, &(const companion_s3_administrator_pairing_config_t){
                                        .context = &session_id_source,
                                        .read_entropy = target_session_entropy,
                                        .next_session_id = next_administrator_pairing_session_id,
                                    })) {
        ESP_LOGW(TAG, "administrator physical pairing unavailable; LAN administrator remains off");
    }
    /* The current board profile has no verified ESP-WHO/voiceprint adapter.
     * Keep the biometric provider explicitly unbound, while wiring the full
     * target-owned path so LAN/PWA fields can never become authentication. */
    if (!companion_s3_biometric_fact_provider_init(&biometric_fact_provider, NULL) ||
        !companion_s3_session_bootstrap_biometric_adapter_init(
            &biometric_session_adapter, &biometric_fact_provider, &session_id_source,
            target_monotonic_ms, NULL)) {
        ESP_LOGW(TAG, "biometric session adapter unavailable; session bootstrap remains off");
    } else {
        session_bootstrap_context = (session_bootstrap_context_t){
            .biometric = &biometric_session_adapter,
            .session_ids = &session_id_source,
        };
        if (!companion_s3_session_bootstrap_target_adapter_init(
                &session_bootstrap_adapter,
                &(const companion_s3_session_bootstrap_target_adapter_config_t){
                    .context = &session_bootstrap_context,
                    .acquire_facts = acquire_session_facts,
                    .next_session_id = next_session_id,
                })) {
            ESP_LOGW(TAG, "session bootstrap adapter initialization failed; remaining offline");
        }
    }
    initialize_xiaozhi_assistant_affect_bridge();
    /* The Xiaozhi transport is compiled into the target but remains inert.
     * Only a later authenticated provisioning + explicit interaction path may
     * configure and connect it. It has no UART/action ownership. */
    if (!companion_s3_xiaozhi_target_init(
            &xiaozhi_target, NULL, companion_s3_xiaozhi_opus_audio_target_on_audio,
            &xiaozhi_opus_audio_target, enqueue_xiaozhi_observation, &xiaozhi_observation_bridge)) {
        ESP_LOGW(TAG, "Xiaozhi WebSocket transport initialization failed; remaining offline");
    } else if (!companion_s3_xiaozhi_opus_audio_target_init(&xiaozhi_opus_audio_target,
                                                            &i2s_audio_backend)) {
        ESP_LOGW(TAG, "Xiaozhi Opus audio decoder unavailable; remaining offline");
    } else if (!companion_s3_xiaozhi_target_bind_audio_reset(
                   &xiaozhi_target, companion_s3_xiaozhi_opus_audio_target_reset,
                   &xiaozhi_opus_audio_target)) {
        ESP_LOGW(TAG, "Xiaozhi Opus audio reset hook unavailable; remaining offline");
    } else if (!companion_s3_xiaozhi_interaction_target_adapter_init(&xiaozhi_interaction_adapter,
                                                                     &xiaozhi_target)) {
        ESP_LOGW(TAG, "Xiaozhi provisioning storage unavailable; remaining offline");
    } else {
        xiaozhi_callbacks = companion_s3_xiaozhi_interaction_target_adapter_callbacks(
            &xiaozhi_interaction_adapter, authorize_xiaozhi_interaction, NULL);
        if (!companion_s3_xiaozhi_interaction_service_init(&xiaozhi_interaction_service,
                                                           &xiaozhi_callbacks)) {
            ESP_LOGW(TAG, "Xiaozhi interaction service unavailable; remaining offline");
        } else {
#if COMPANION_S3_XIAOZHI_ONE_SHOT_REVOKE
            if (companion_s3_xiaozhi_provisioning_clear()) {
                ESP_LOGW(TAG, "one-shot Xiaozhi provisioning clear committed");
            } else {
                ESP_LOGE(TAG, "one-shot Xiaozhi provisioning clear failed");
            }
#endif
            xiaozhi_interaction_owner_ready = companion_s3_xiaozhi_interaction_owner_init(
                &xiaozhi_interaction_owner, &xiaozhi_interaction_service);
            if (!xiaozhi_interaction_owner_ready) {
                ESP_LOGW(TAG, "Xiaozhi interaction owner unavailable; remaining offline");
            } else if (!companion_s3_xiaozhi_interaction_service_restore(
                           &xiaozhi_interaction_service)) {
                ESP_LOGI(TAG, "Xiaozhi has no valid saved configuration; remaining offline");
            }
        }
    }
    companion_s3_wifi_credentials_init(&wifi_credentials);
    if (!companion_s3_online_ai_provisioning_init()) {
        ESP_LOGW(TAG, "NVS unavailable; Wi-Fi and online AI remain unavailable");
    } else if (companion_s3_wifi_provisioning_load(&wifi_credentials)) {
        wifi_credentials_ready = true;
    }
    if (!companion_s3_owner_identity_target_init(&owner_identity_target, &u5_uart_backend,
                                                 next_administrator_pairing_session_id,
                                                 &session_id_source)) {
        ESP_LOGE(TAG, "owner identity initialization failed");
    }
    if (!companion_s3_member_directory_target_init(&member_directory_target, &owner_identity_target,
                                                   next_administrator_pairing_session_id,
                                                   &session_id_source)) {
        ESP_LOGE(TAG, "member directory initialization failed");
    }
    radio_control_mutex = xSemaphoreCreateMutexStatic(&radio_control_mutex_storage);
    if (!xiaozhi_prepare_client_id_for_activation()) {
        ESP_LOGW(TAG, "official Xiaozhi client ID unavailable; activation remains offline");
    }
    if (!companion_s3_network_target_adapter_init(&network_target_adapter, &network_state,
                                                  wifi_credentials_ready ? &wifi_credentials
                                                                         : NULL)) {
        ESP_LOGW(TAG, "Wi-Fi event adapter unavailable; online AI remains offline");
    } else if (companion_s3_network_target_adapter_bootstrap_active(&network_target_adapter)) {
        ESP_LOGI(TAG, "Wi-Fi bootstrap SSID=Companion-Setup passphrase=%s (serial-only)",
                 companion_s3_network_target_adapter_bootstrap_passphrase(&network_target_adapter));
    }
    companion_s3_wifi_credentials_clear(&wifi_credentials);
    cota_pair_observe_stage(__LINE__);
#if COMPANION_S3_DIAGNOSTIC_BOOT_STAGE == 1
    /* Keep the normal SoftAP stack alive while excluding every product
     * subsystem initialized after the network bootstrap boundary. This is a
     * diagnostic-only profile and is deliberately absent from production. */
    ESP_LOGI(TAG, "S3 diagnostic boot stage=network-only");
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
    /* Official ESP-Claw transport remains inert until an authenticated LAN
     * QR action provisions its session. The owner is nevertheless wired into
     * the main loop so HTTP callbacks cannot perform blocking network work. */
    espclaw_wechat_target =
        heap_caps_calloc(1U, sizeof(*espclaw_wechat_target), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    espclaw_wechat_ready =
        espclaw_wechat_target != NULL &&
        companion_s3_espclaw_wechat_target_init(espclaw_wechat_target, NULL) &&
        companion_s3_espclaw_wechat_owner_init(&espclaw_wechat_owner,
                                               &(const companion_s3_espclaw_wechat_owner_config_t){
                                                   .context = espclaw_wechat_target,
                                                   .qr_start = espclaw_wechat_qr_start,
                                                   .qr_status = espclaw_wechat_qr_status,
                                                   .poll = espclaw_wechat_poll,
                                                   .authenticated = espclaw_wechat_authenticated,
                                                   .send_text = espclaw_wechat_send_text,
                                               });
    if (!espclaw_wechat_ready) {
        ESP_LOGW(TAG, "ESP-Claw WeChat owner unavailable; transport remains inert");
    }
    u5_uart_ready = companion_s3_u5_uart_backend_init(&u5_uart_backend);
    companion_s3_u5_affect_context_init(&u5_affect_context);
    if (!u5_uart_ready) {
        ESP_LOGW(TAG, "U5 UART unavailable; remote and voice intent paths remain disabled");
    } else {
        const bool pair_record_ready = companion_s3_cota_pair_record_load(&cota_pair_record);
        if (!pair_record_ready) {
            ESP_LOGW(TAG, "protected fixed-peer record unavailable; COTA remains closed");
        }
        cota_session_owner_ready = companion_s3_cota_session_owner_init(
            &cota_session_owner,
            &(const companion_s3_cota_session_config_t){
                .entropy = cota_session_entropy,
                .clock = cota_session_clock,
                .derive_session = cota_session_derive,
                .send = cota_session_send,
                .pair_record = pair_record_ready ? &cota_pair_record.record : NULL,
                .timeout_ms = COMPANION_S3_COTA_HELLO_TIMEOUT_MS,
            });
        cota_u5_snapshot_owner_ready =
            cota_session_owner_ready &&
            companion_s3_cota_u5_snapshot_owner_init(&cota_u5_snapshot_owner, &cota_session_owner,
                                                     COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
        cota_u5_durable_state_owner_ready =
            cota_session_owner_ready && companion_s3_cota_u5_durable_state_owner_init(
                                            &cota_u5_durable_state_owner, &cota_session_owner);
        if (!cota_u5_durable_state_owner_ready) {
            ESP_LOGW(TAG,
                     "COTA U5 durable-state consumer unavailable; journal recovery remains closed");
        }
        if (!cota_u5_snapshot_owner_ready) {
            ESP_LOGW(TAG, "COTA U5 SNAPSHOT consumer unavailable; peer state remains unknown");
        }
        cota_u5_health_owner_ready =
            cota_u5_snapshot_owner_ready &&
            companion_s3_cota_u5_health_owner_init(&cota_u5_health_owner, &cota_session_owner,
                                                   COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
        if (!cota_u5_health_owner_ready) {
            ESP_LOGW(TAG, "COTA U5 HEALTH consumer unavailable; peer health remains unknown");
        }
        cota_u5_decision_owner_ready =
            cota_u5_health_owner_ready &&
            companion_s3_cota_u5_decision_owner_init(&cota_u5_decision_owner, &cota_session_owner,
                                                     COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
        if (!cota_u5_decision_owner_ready) {
            ESP_LOGW(TAG, "COTA U5 DECIDE exchange unavailable; confirmation remains closed");
        }
        if (cota_session_owner_ready &&
            !companion_s3_cota_session_owner_begin(&cota_session_owner)) {
            ESP_LOGW(TAG, "COTA HELLO start failed; OTA remains in recovery");
        } else if (!cota_session_owner_ready) {
            ESP_LOGW(TAG, "COTA session owner unavailable; OTA remains in recovery");
        }
        cota_image_sender_ready =
            cota_session_owner_ready &&
            companion_s3_cota_image_sender_init(
                &cota_image_sender, &(const companion_s3_cota_image_sender_config_t){
                                        .session = &cota_session_owner,
                                        .read = cota_image_sender_read,
                                        .context = &cota_read_service,
                                        .timeout_ms = COMPANION_S3_COTA_HELLO_TIMEOUT_MS,
                                    });
        if (!cota_image_sender_ready) {
            ESP_LOGW(TAG, "COTA U5 image sender unavailable; U5 transfer remains closed");
        }
        cota_u5_trial_owner_ready =
            cota_session_owner_ready &&
            companion_s3_cota_u5_trial_owner_init(
                &cota_u5_trial_owner, &(const companion_s3_cota_u5_trial_config_t){
                                          .session = &cota_session_owner,
                                          .timeout_ms = COMPANION_S3_COTA_HELLO_TIMEOUT_MS,
                                      });
        if (!cota_u5_trial_owner_ready) {
            ESP_LOGW(TAG, "COTA U5 TRIAL owner unavailable; U5 trial remains closed");
        }
        cota_u5_rollback_owner_ready =
            cota_session_owner_ready &&
            companion_s3_cota_u5_rollback_owner_init(&cota_u5_rollback_owner, &cota_session_owner,
                                                     COMPANION_S3_COTA_HELLO_TIMEOUT_MS);
        if (!cota_u5_rollback_owner_ready) {
            ESP_LOGW(TAG, "COTA U5 rollback owner unavailable; paired recovery remains closed");
        }
        cota_admit_owner_ready =
            cota_session_owner_ready &&
            companion_s3_cota_admit_owner_init(
                &cota_admit_owner, &(const companion_s3_cota_admit_owner_config_t){
                                       .session = &cota_session_owner,
                                       .select = cota_admit_select,
                                       .result = cota_admit_result,
                                       .abort = cota_admit_abort,
                                       .timeout_ms = COMPANION_S3_COTA_ADMIT_RESPONSE_TIMEOUT_MS,
                                   });
        if (!cota_admit_owner_ready) {
            ESP_LOGW(TAG, "COTA ADMIT owner unavailable; admission remains closed");
        }
    }
    online_ai_intent_queue = xQueueCreateStatic(
        COMPANION_S3_ONLINE_AI_INTENT_QUEUE_CAPACITY, sizeof(companion_s3_online_ai_intent_t),
        online_ai_intent_queue_storage, &online_ai_intent_queue_control);
    if (online_ai_intent_queue == NULL) {
        ESP_LOGW(TAG, "online AI action handoff unavailable; online intents remain disabled");
    }
    /* Endpoint, certificate and bearer token are supplied only by the
     * authenticated provisioning layer. A NULL configuration keeps online AI
     * unavailable until those facts are present. */
    if (!companion_s3_online_ai_target_backend_init(&online_ai_backend, NULL)) {
        /* Online configuration is optional at boot. Keep the provider
         * unavailable and continue with the offline AI path; a provider
         * failure must not take down local voice, model validation or the U5
         * safety link. */
        ESP_LOGW(TAG, "online AI backend unavailable; continuing offline");
    }
    if (!companion_s3_online_ai_provisioning_load(&online_ai_backend)) {
        ESP_LOGW(TAG, "online AI credentials unavailable; online requests remain disabled");
    }
    if (!companion_s3_online_ai_provisioning_owner_init(
            &online_ai_provisioning_owner,
            &(const companion_s3_online_ai_provisioning_owner_config_t){
                .context = NULL,
                .authorize = authorize_online_ai_provisioning,
                .store = store_online_ai_provisioning,
                .clear = clear_online_ai_provisioning,
            })) {
        ESP_LOGW(TAG, "online AI provisioning owner unavailable; configuration remains disabled");
    }
    if (!companion_s3_wifi_provisioning_owner_init(
            &wifi_provisioning_owner, &(const companion_s3_wifi_provisioning_owner_config_t){
                                          .context = NULL,
                                          .authorize = authorize_wifi_provisioning,
                                          .store = store_wifi_provisioning,
                                          .clear = clear_wifi_provisioning,
                                      })) {
        ESP_LOGW(TAG, "Wi-Fi provisioning owner unavailable; configuration remains disabled");
    }
    cota_pair_observe_stage(__LINE__);
#if COMPANION_S3_DIAGNOSTIC_BOOT_STAGE == 2
    /* Stage 2 retains only the target-owned post-network software owners.
     * It deliberately stops before removable storage and every camera, I2S,
     * voice, LAN-runtime, BLE or service-loop initialization. */
    ESP_LOGI(TAG, "S3 diagnostic boot stage=post-network-owners");
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
    companion_s3_sd_storage_backend_init(&sd_storage_backend,
                                         &(const companion_s3_sd_storage_backend_config_t){
                                             .fat32_verified = false,
                                             .measured_supply_mv = 0U,
                                         });
#if COMPANION_S3_HIL_SD_ADMIT
    companion_s3_hil_sd_admit(&sd_storage_backend);
#endif
#if COMPANION_S3_PRODUCT_SD_ENABLED
    companion_s3_product_sd_admit(&sd_storage_backend);
#endif
    if (!companion_s3_local_model_sd_backend_init(
            &local_model_sd_backend,
            &(const companion_s3_local_model_sd_backend_config_t){
                .context = &sd_storage_backend,
                .read_file = companion_s3_sd_storage_backend_read_committed,
                .hash_file = companion_s3_sd_storage_backend_hash_committed,
                .manifest_path = COMPANION_S3_SD_MANIFEST_PATH,
                .activation_path = COMPANION_S3_SD_ACTIVATION_PATH,
                .model_asset_max_bytes = COMPANION_S3_STORAGE_MODEL_MAX_BYTES,
            })) {
        ESP_LOGE(TAG, "local model SD adapter failed to initialize fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_scheduler_init(&scheduler)) {
        ESP_LOGE(TAG, "S3 scheduler failed to initialize fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    {
        companion_s3_ov2640_target_config_t camera_config;

        if (!companion_s3_ov2640_target_config_get(&camera_config) ||
            !companion_s3_ov2640_esp_camera_adapter_init(&ov2640_camera_adapter, &camera_config) ||
            !companion_s3_camera_perception_target_composition_init(
                &camera_perception_target, companion_s3_ov2640_esp_camera_adapter_ops(),
                &ov2640_camera_adapter, COMPANION_S3_OV2640_JPEG_BUFFER_CAPACITY,
                camera_config.physical_binding_released)) {
            ESP_LOGW(TAG, "camera perception target unavailable; retaining fail-closed state");
            camera_perception_target_ready = false;
        } else {
            camera_perception_target_ready = true;
            camera_perception_target.camera.read_health_time = cota_camera_health_time;
            if (companion_s3_camera_perception_target_composition_state(
                    &camera_perception_target) == COMPANION_S3_CAMERA_PERCEPTION_UNAVAILABLE) {
                ESP_LOGI(TAG,
                         "OV2640 camera binding is not physically released; capture remains off");
            }
        }
    }
    cota_pair_observe_stage(__LINE__);
#if COMPANION_S3_DIAGNOSTIC_BOOT_STAGE == 4
    /* Stage 4 adds only the camera adapter/composition initialization to
     * stage 3. Voice/audio, LAN runtime, BLE and the service loop remain
     * excluded so a later SoftAP regression has one attributable owner. */
    ESP_LOGI(TAG, "S3 diagnostic boot stage=camera");
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
    cota_pair_observe_stage(__LINE__);
#if COMPANION_S3_DIAGNOSTIC_BOOT_STAGE == 5
    /* Stage 5 performs one admitted physical capture and then stops before
     * audio, LAN runtime, BLE and the service loop. The probe is bounded and
     * reports a non-empty JPEG digest or a fail-closed reason. */
    companion_s3_hil_camera_probe();
    ESP_LOGI(TAG, "S3 diagnostic boot stage=camera-capture");
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
    companion_local_voice_provider_init(&local_voice_provider);
    companion_s3_local_voice_runtime_adapter_init(&offline_voice_runtime);
    offline_voice_runtime_ready = true;
    if (u5_uart_ready) {
        ai_target_ready = companion_s3_ai_target_composition_init(
            &ai_target_composition, &(const companion_s3_ai_target_composition_config_t){
                                        .online_provider = &online_ai_backend.provider,
                                        .sink_context = NULL,
                                        .emit_intent = enqueue_online_ai_intent,
                                        .emit_observation = forward_observation_frame,
                                    });
        if (!ai_target_ready) {
            ESP_LOGW(TAG, "AI session composition unavailable; keeping U5 sink fail-closed");
        } else if (online_ai_intent_queue == NULL) {
            /* The observation-only Xiaozhi path still has a valid composition
             * and UART sink. Only online actions require this separate queue. */
            ESP_LOGW(TAG, "online AI action queue unavailable; online requests remain disabled");
            ai_target_ready = false;
        } else if (!companion_s3_online_ai_runtime_init(&online_ai_runtime,
                                                        &ai_target_composition.session)) {
            ESP_LOGW(TAG, "online AI runtime unavailable; keeping provider requests fail-closed");
            ai_target_ready = false;
        } else if (!companion_s3_online_ai_target_service_init(&online_ai_target_service,
                                                               &online_ai_runtime)) {
            ESP_LOGW(TAG,
                     "online AI task service unavailable; keeping provider requests fail-closed");
            ai_target_ready = false;
        } else if (!companion_s3_online_ai_target_service_bind_availability(
                       &online_ai_target_service, online_ai_backend_is_available,
                       &online_ai_backend)) {
            ESP_LOGW(TAG, "online AI provider readiness binding failed");
            ai_target_ready = false;
        } else if (!companion_s3_lan_http_server_bind_online_ai_service(
                       &online_ai_target_service)) {
            ESP_LOGW(TAG, "online AI service could not bind to LAN chat routes");
            ai_target_ready = false;
        }
    }
    if (espclaw_wechat_ready && ai_target_ready) {
        espclaw_provider_bridge_context = (espclaw_provider_bridge_context_t){
            .service = &online_ai_target_service,
            .target = espclaw_wechat_target,
        };
        espclaw_provider_bridge_ready = companion_s3_espclaw_provider_bridge_init(
            &espclaw_provider_bridge,
            &(const companion_s3_espclaw_bridge_config_t){
                .context = &espclaw_provider_bridge_context,
                .submit = espclaw_provider_submit,
                .take_reply = espclaw_provider_take_reply,
                .send_text = espclaw_provider_send_text,
                /* One authenticated administrator is admitted by the QR
                 * owner. This is the local provider-session namespace; the
                 * official chat_id/context_token remain the reply authority. */
                .session_id = 1U,
            });
        if (!espclaw_provider_bridge_ready ||
            !companion_s3_espclaw_wechat_target_bind_message_handler(
                espclaw_wechat_target, espclaw_wechat_receive_message, NULL)) {
            ESP_LOGW(TAG, "ESP-Claw provider bridge unavailable; inbound replies remain disabled");
            espclaw_provider_bridge_ready = false;
        }
    }
    /* Let configured station association finish before loading ESP-SR. An
     * AP-only device has no station credentials and must still reach offline
     * voice while its provisioning AP remains available. */
    bool esp_sr_voice_init_pending = true;
    bool esp_sr_voice_init_retry_scheduled = false;
    uint32_t esp_sr_voice_init_retry_at_ms = 0U;
    if (!companion_s3_audio_rx_arbiter_init(&audio_rx_arbiter)) {
        ESP_LOGE(TAG, "audio RX arbiter unavailable; voice remains disabled");
        esp_sr_voice_ready = false;
    }
    if (!companion_s3_offline_voice_target_backend_init(
            &offline_voice_backend, &(const companion_s3_offline_voice_target_config_t){
                                        .context = &offline_voice_backend,
                                        .read_semantic = offline_read_semantic,
                                        .query_context = offline_query_context,
                                        .submit_tts = offline_submit_tts,
                                    })) {
        ESP_LOGE(TAG, "offline voice backend failed to initialize");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    /* The SD adapter is bound to committed-file/hash callbacks, but no model
     * is loaded until verified mount facts and an explicit activation request
     * are supplied. A file on removable media remains inert by default. */
    {
        const companion_s3_local_model_target_backend_config_t local_model_target_config =
            companion_s3_local_model_sd_backend_target_config(&local_model_sd_backend);
        if (!companion_s3_local_model_target_backend_init(&local_model_backend,
                                                          &local_model_target_config)) {
            ESP_LOGE(TAG, "local model backend failed to initialize fail-closed");
            cota_pair_observe_stage(__LINE__);
            return;
        }
        if (!companion_s3_local_model_resident_assets_init(
                &local_model_resident_assets, &sd_storage_backend, &local_model_backend)) {
            ESP_LOGE(TAG, "local model resident asset adapter failed to initialize fail-closed");
            cota_pair_observe_stage(__LINE__);
            return;
        }
    }
    /* The PLE/BTK1 target adapter owns no default asset, storage, or execution
     * callback. It remains inert until the verified SD lifecycle supplies a
     * resident PLE image and tokenizer. */
    if (!companion_s3_local_model_inference_target_init(
            &local_model_inference_target,
            &(const companion_s3_local_model_inference_target_config_t){
                .context = &local_model_resident_assets,
                .read_assets = companion_s3_local_model_resident_assets_read,
                .execute_tokens = NULL,
                .assets_preverified = false,
            })) {
        ESP_LOGE(TAG, "local model inference target failed to initialize fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    /* Activate a resident SD-backed model before HTTP/Wi-Fi task creation.
     * SDSPI DMA buffers require internal-capability memory; doing the one-time
     * verified read after those services start can leave only a few KiB and
     * produce sdmmc_read_sectors(not enough mem). */
    prepare_local_model_if_available();
    cota_pair_observe_stage(__LINE__);
#if COMPANION_S3_DIAGNOSTIC_BOOT_STAGE == 3
    /* Stage 3 includes removable storage and model preparation but excludes
     * camera, audio, LAN runtime, BLE and the long-running service loop. */
    ESP_LOGI(TAG, "S3 diagnostic boot stage=storage-model");
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
#endif
    const companion_s3_target_runtime_config_t config = {
        .context = &sd_storage_backend,
        .start_lan = start_lan,
        .is_lan_attached = is_lan_attached,
        .begin_stop_lan = begin_stop_lan,
        .stop_lan = stop_lan,
        /* Wi-Fi, UART and provider adapters remain unbound until their board
         * profile/HIL evidence is attached. Unknown connectivity is safe. */
        .read_connectivity = read_connectivity,
        .take_intent = u5_uart_ready ? take_intent : NULL,
        .read_decision = u5_uart_ready ? read_u5_decision : NULL,
        .publish_decision = u5_uart_ready ? publish_u5_decision : NULL,
        .cancel_queued_intents = cancel_queued_intents,
        .complete_intent = u5_uart_ready ? complete_intent : NULL,
        .forward_intent = u5_uart_ready ? forward_runtime_intent : NULL,
        .read_storage_facts = companion_s3_sd_storage_backend_read_mount_facts,
        .begin_storage_write = companion_s3_sd_storage_backend_begin_write,
        .write_storage_chunk = companion_s3_sd_storage_backend_write_chunk,
        .commit_storage_write = companion_s3_sd_storage_backend_commit_write,
        .abort_storage_write = companion_s3_sd_storage_backend_abort_write,
        .recover_storage = companion_s3_sd_storage_backend_recover,
    };

    /* Bind before target runtime startup; the HTTP server rejects late
     * provider mutation. The provider remains fail-closed while the board
     * profile's physical camera fact is not released. */
    if (!companion_s3_lan_http_server_bind_photo_provider(capture_pwa_photo, &target_runtime)) {
        ESP_LOGE(TAG, "camera photo provider failed to bind fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_aligned_face_provider(capture_pwa_aligned_face,
                                                                 &target_runtime)) {
        ESP_LOGE(TAG, "aligned face capture provider failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_face_observer(observe_photo_face, NULL)) {
        ESP_LOGE(TAG, "face observer failed to bind fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_face_operation(process_face_operation, NULL)) {
        ESP_LOGE(TAG, "face operation provider failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_face_assessor(assess_preview_face, NULL)) {
        ESP_LOGE(TAG, "face assessment provider failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    companion_s3_face_model_deployment_init(&face_model_deployment,
                                            &target_runtime.storage_adapter);
    if (sd_storage_backend.mounted &&
        (!companion_cota_file_init(&cota_file_store, COMPANION_S3_SD_BASE_PATH) ||
         !companion_s3_lan_http_server_bind_cota_store(&cota_file_store))) {
        ESP_LOGE(TAG, "COTA package storage failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (sd_storage_backend.mounted) {
        cota_file_store_ready = true;
        if (!cota_open_admission()) {
            ESP_LOGI(TAG,
                     "COTA protected admission is unavailable; package selection remains closed");
        } else {
            ESP_LOGI(TAG, "COTA protected admission store initialized; package acceptance remains "
                          "independently gated");
        }
        (void)open_joint_ota_owner();
    }
    /* Public native-root diagnostic once at boot; never deployment authority. */
    companion_cota_native_roots_t native_roots;
    if (companion_cota_deployment_read_native_roots(&native_roots)) {
        ESP_LOGI(TAG, "COTA_NATIVE_ROOTS mask=%u mac=%02x%02x%02x%02x%02x%02x diagnostic_only=1",
                 (unsigned)native_roots.present_mask, native_roots.factory_mac[0],
                 native_roots.factory_mac[1], native_roots.factory_mac[2],
                 native_roots.factory_mac[3], native_roots.factory_mac[4],
                 native_roots.factory_mac[5]);
        for (unsigned i = 0U; i < 3U; ++i) {
            if ((native_roots.present_mask & (1U << i)) != 0U) {
                static const char hex[] = "0123456789abcdef";
                char digest_hex[65];
                for (unsigned j = 0U; j < 32U; ++j) {
                    digest_hex[2U * j] = hex[native_roots.digests[i][j] >> 4U];
                    digest_hex[2U * j + 1U] = hex[native_roots.digests[i][j] & 15U];
                }
                digest_hex[64] = '\0';
                ESP_LOGI(TAG, "COTA_NATIVE_ROOT slot=%u digest=%s diagnostic_only=1", i,
                         digest_hex);
            }
        }
    } else {
        ESP_LOGW(TAG, "COTA_NATIVE_ROOTS unavailable diagnostic_only=1");
    }
    if (companion_cota_deployment_init()) {
        ESP_LOGI(TAG, "COTA issued deployment witness authenticated; package admission and OTA "
                      "effects remain separately gated");
    } else {
        ESP_LOGW(TAG, "COTA authenticated deployment unavailable; OTA effects remain closed");
    }
    if (cota_file_store_ready && cota_trust_ready && cota_admission_ready && joint_ota_nvs_ready &&
        cota_decision_nvs_ready && cota_session_owner_ready && esp_secure_boot_enabled() &&
        esp_flash_encryption_enabled() &&
        esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE) {
        const bool first = cota_first_floor_read(NULL);
        const bool successor = cota_successor_selection_available();
        _Static_assert(COMPANION_S3_LAN_COTA_TRUST_CAPSULE_BYTES ==
                           COMPANION_COTA_TRUST_WIRE_CAPSULE_BYTES,
                       "Trust HTTP and coordinator capsule bounds must match");
        if (first && COMPANION_COTA_USB_BOARD_ONLY) {
            cota_trust_queue =
                xQueueCreateStatic(1U, sizeof(cota_trust_request_t), cota_trust_queue_storage,
                                   &cota_trust_queue_control);
            if (cota_trust_queue == NULL ||
                !companion_s3_lan_http_server_bind_cota_trust(cota_trust_enqueue, NULL)) {
                ESP_LOGW(TAG, "COTA Trust request queue unavailable; route remains off");
            }
        }
        if (first || successor) {
            cota_first_queue =
                xQueueCreateStatic(1U, sizeof(cota_first_request_t), cota_first_queue_storage,
                                   &cota_first_queue_control);
            if (cota_first_queue == NULL || !companion_s3_lan_http_server_bind_cota_selection(
                                                cota_first_selection_enqueue, NULL)) {
                ESP_LOGW(TAG, "COTA selection queue unavailable; administrator route remains off");
            }
            cota_install_queue =
                xQueueCreateStatic(1U, sizeof(companion_s3_cota_install_request_t),
                                   cota_install_queue_storage, &cota_install_queue_control);
            if (cota_install_queue == NULL ||
                !companion_s3_lan_http_server_bind_cota_installation(cota_install_enqueue, NULL)) {
                ESP_LOGW(TAG,
                         "COTA install request queue unavailable; installation route remains off");
            }
        }
    }
    if (!companion_s3_lan_http_server_bind_face_model_deployment(&face_model_deployment)) {
        ESP_LOGE(TAG, "face model deployment failed to bind fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_tts_storage(&target_runtime.storage_adapter)) {
        ESP_LOGE(TAG, "offline TTS resource storage failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_alarm_storage(&target_runtime.storage_adapter,
                                                         &sd_storage_backend)) {
        ESP_LOGE(TAG, "alarm storage failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_lan_http_server_bind_video_provider(begin_pwa_video, capture_pwa_video,
                                                          end_pwa_video, &target_runtime)) {
        ESP_LOGE(TAG, "camera video provider failed to bind");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_target_runtime_init(&target_runtime, &config)) {
        ESP_LOGE(TAG, "S3 target runtime failed to initialize fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_target_runtime_mount_storage(&target_runtime)) {
        ESP_LOGW(TAG, "Product MicroSD policy mount unavailable; model deployment remains 503");
    } else {
        ESP_LOGI(TAG, "Product MicroSD policy mount ready for model deployment");
    }
    if (!companion_s3_lan_http_server_bind_espclaw_bridge(&espclaw_bridge)) {
        ESP_LOGE(TAG, "ESP-Claw target bridge failed to bind fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    if (!companion_s3_espclaw_official_bind_status_provider(read_espclaw_status, NULL)) {
        ESP_LOGW(TAG, "official ESP-Claw read-only status provider failed to bind");
    }
    if (!companion_s3_espclaw_official_start()) {
        ESP_LOGW(TAG,
                 "official ESP-Claw runtime unavailable; compatibility bridge remains fail-closed");
    } else if (!companion_s3_espclaw_official_attach_xiaozhi(&xiaozhi_target.mcp_catalog)) {
        ESP_LOGW(TAG,
                 "official ESP-Claw Xiaozhi backend unavailable; official tools remain hidden");
    }
    {
        companion_s3_espclaw_provider_status_t provider_status = {0};

        if (!companion_s3_espclaw_provider_provisioning_target_init(&provider_status)) {
            ESP_LOGW(TAG, "ESP-Claw provider provisioning unavailable; encrypted settings remain "
                          "fail-closed");
        } else if (!companion_s3_espclaw_provider_provisioning_owner_init(
                       &espclaw_provider_provisioning_owner,
                       &(const companion_s3_espclaw_provider_provisioning_owner_config_t){
                           .context = NULL,
                           .authorize = authorize_espclaw_provider_provisioning,
                           .store = companion_s3_espclaw_provider_provisioning_target_store,
                           .clear = companion_s3_espclaw_provider_provisioning_target_clear,
                           .initial_status = provider_status,
                       })) {
            ESP_LOGW(TAG, "ESP-Claw provider provisioning owner unavailable");
        } else if (!companion_s3_espclaw_official_wechat_login_target_init(
                       &espclaw_official_wechat_login_target,
                       &espclaw_provider_provisioning_owner)) {
            ESP_LOGW(TAG, "official ESP-Claw WeChat QR lifecycle unavailable");
        } else {
            espclaw_official_wechat_login_ready = true;
        }
    }
    if (!companion_s3_xiaozhi_target_bind_espclaw(&xiaozhi_target, &espclaw_bridge)) {
        ESP_LOGW(TAG, "Xiaozhi MCP ESP-Claw route unavailable; tools remain fail-closed");
    }
    if (espclaw_wechat_ready &&
        !companion_s3_lan_http_server_bind_espclaw_wechat_owner(&espclaw_wechat_owner)) {
        ESP_LOGW(TAG, "ESP-Claw WeChat owner could not bind; QR control unavailable");
        espclaw_wechat_ready = false;
    }
    if (espclaw_wechat_ready &&
        !companion_s3_lan_http_server_bind_espclaw_wechat_target(espclaw_wechat_target)) {
        ESP_LOGW(TAG, "ESP-Claw WeChat target could not bind; configuration unavailable");
        espclaw_wechat_ready = false;
    }
    if (session_bootstrap_adapter.initialized &&
        !companion_s3_lan_http_server_bind_session_bootstrap_adapter(&session_bootstrap_adapter)) {
        ESP_LOGW(TAG,
                 "session bootstrap adapter could not bind; session route remains unavailable");
    }
    if (administrator_pairing.initialized &&
        !companion_s3_lan_http_server_bind_administrator_pairing(&administrator_pairing)) {
        ESP_LOGW(TAG, "administrator pairing could not bind; serial pairing route remains off");
    }
    if (owner_identity_target.identity.initialized &&
        !companion_s3_lan_http_server_bind_owner_identity(&owner_identity_target)) {
        ESP_LOGE(TAG, "owner identity HTTP binding failed");
    }
    if (member_directory_target.directory.initialized &&
        !companion_s3_lan_http_server_bind_member_directory(&member_directory_target)) {
        ESP_LOGE(TAG, "member directory HTTP binding failed");
    }
    if (radio_control_mutex != NULL &&
        !companion_s3_lan_http_server_bind_radio_control(&radio_control_ops)) {
        ESP_LOGW(TAG, "radio control HTTP binding failed");
    }
    if (xiaozhi_interaction_owner_ready &&
        !companion_s3_lan_http_server_bind_xiaozhi_interaction_owner(&xiaozhi_interaction_owner)) {
        ESP_LOGW(TAG, "Xiaozhi HTTP owner could not bind; remaining unavailable");
        xiaozhi_interaction_owner_ready = false;
    }
    if (online_ai_provisioning_owner.initialized &&
        !companion_s3_lan_http_server_bind_online_ai_provisioning_owner(
            &online_ai_provisioning_owner)) {
        ESP_LOGW(TAG, "online AI provisioning owner could not bind; configuration unavailable");
    }
    if (espclaw_provider_provisioning_owner.initialized &&
        !companion_s3_lan_http_server_bind_espclaw_provider_provisioning_owner(
            &espclaw_provider_provisioning_owner)) {
        ESP_LOGW(TAG, "ESP-Claw provider provisioning owner could not bind");
    }
    if (espclaw_official_wechat_login_ready &&
        !companion_s3_lan_http_server_bind_espclaw_official_wechat_login_target(
            &espclaw_official_wechat_login_target)) {
        ESP_LOGW(TAG, "official ESP-Claw WeChat QR target could not bind");
        espclaw_official_wechat_login_ready = false;
    }
    if (wifi_provisioning_owner.initialized &&
        !companion_s3_lan_http_server_bind_wifi_provisioning_owner(&wifi_provisioning_owner)) {
        ESP_LOGW(TAG, "Wi-Fi provisioning owner could not bind; configuration unavailable");
    }
    if (!companion_s3_lan_http_server_bind_bootstrap_authorizer(authorize_wifi_bootstrap,
                                                                &network_target_adapter)) {
        ESP_LOGW(TAG, "Wi-Fi bootstrap authorizer could not bind; first-time setup unavailable");
    }
    if (!companion_s3_local_model_runtime_init(&local_model_runtime)) {
        ESP_LOGE(TAG, "local model runtime failed to initialize fail-closed");
        cota_pair_observe_stage(__LINE__);
        return;
    }
    /* BLE remains a bounded, target-owned ingress.  The current board profile
     * has no verified mobile/secure-storage PoP provider, so initialization is
     * retained for deterministic lifecycle ownership but advertising stays
     * disabled until that provider publishes a trusted readiness fact. */
    ble_gatt_provider_ready_fact = false;
    ble_gatt_transport_initialized = companion_s3_ble_gatt_transport_init(
        &ble_gatt_transport, &(const companion_s3_ble_gatt_transport_config_t){
                                 .context = &ble_gatt_provider_ready_fact,
                                 .random = target_ble_random,
                                 .provider_ready = ble_gatt_provider_ready,
                                 .verify_pop = ble_gatt_verify_pop,
                                 .handoff = ble_gatt_handoff,
                                 .challenge_ttl_ms = COMPANION_S3_BLE_GATT_DEFAULT_CHALLENGE_TTL_MS,
                             });
    if (!ble_gatt_transport_initialized) {
        ESP_LOGW(TAG, "BLE GATT transport unavailable; advertising remains disabled");
    } else if (ble_gatt_provider_ready(&ble_gatt_provider_ready_fact)) {
        ble_gatt_transport_started = companion_s3_ble_gatt_transport_start(&ble_gatt_transport);
        if (!ble_gatt_transport_started) {
            ESP_LOGW(TAG, "BLE GATT trusted provider refused start; advertising remains disabled");
        }
    } else {
        ESP_LOGI(TAG, "BLE GATT PoP provider absent; advertising remains disabled");
    }
    if (!companion_s3_target_runtime_start(&target_runtime)) {
        if (ble_gatt_transport_started) {
            (void)companion_s3_ble_gatt_transport_stop(&ble_gatt_transport);
            ble_gatt_transport_started = false;
        }
        /* Online LAN admission is optional for the product profile. Keep the
         * local ESP-SR/audio/camera/storage services alive while the network
         * path is unavailable; the runtime will remain degraded and retry
         * only through an explicit lifecycle recovery path. */
        ESP_LOGW(TAG, "S3 target runtime started in offline-degraded mode reason=%u",
                 (unsigned)target_runtime.last_reason);
    }

#if COMPANION_S3_HIL_CAMERA_ADMIT
    companion_s3_hil_camera_probe();
#endif

    if (ai_target_ready) {
        online_ai_task_ready = true;
        /* FreeRTOS stack depth is measured in StackType_t words (4 bytes on
         * ESP32-S3). The service is queue-driven and needs no large local
         * buffers, so 4096 words reserves 16 KiB instead of the previous
         * 32 KiB that could starve a product boot with Wi-Fi/ESP-SR active. */
        ESP_LOGI(TAG, "online AI task admission internal_free=%u psram_free=%u",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        /* Wi-Fi/ESP-SR startup can leave less than one task stack in
         * internal RAM.  This service is queue-driven and has no DMA or ISR
         * stack requirement, so explicitly place its stack in PSRAM. */
        if (xTaskCreateWithCaps(online_ai_task, "online_ai", 4096U, NULL, 4U, NULL,
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
            online_ai_task_ready = false;
            ESP_LOGW(TAG, "online AI task creation failed; online requests remain disabled");
            ai_target_ready = false;
        }
    }

    const bool xiaozhi_client_id_ready = xiaozhi_uuid_is_valid(xiaozhi_client_id);
    ESP_LOGI(TAG, "Xiaozhi OTA admission owner=%u client_id=%u",
             xiaozhi_interaction_owner_ready ? 1U : 0U, xiaozhi_client_id_ready ? 1U : 0U);
    /* Match the official Application activation sequence: a valid saved
     * session must not suppress the network OTA check, because that response
     * is the authority for activation state and refreshed transport settings. */
    if (xiaozhi_interaction_owner_ready && xiaozhi_client_id_ready) {
        xiaozhi_activation_task_ready =
            xTaskCreateWithCaps(xiaozhi_official_activation_task, "xiaozhi_ota",
                                COMPANION_S3_XIAOZHI_OTA_TASK_STACK_WORDS, NULL, 3U, NULL,
                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
        if (!xiaozhi_activation_task_ready) {
            ESP_LOGW(TAG,
                     "official Xiaozhi activation task unavailable; manual provisioning remains");
        } else {
            ESP_LOGI(TAG, "official Xiaozhi activation task started");
        }
    }

    cota_pair_observe_stage(2U);
    for (;;) {
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        cota_pair_observe_stage(3U);
#if COMPANION_S3_DIAGNOSTIC_BOOT_STAGE == 6
        /* Stage 6 must enter the HIL-only branch of init_esp_sr_voice()
         * before it waits. That branch owns the bounded I2S probe and returns
         * without starting ESP-SR, Xiaozhi, BLE, or the service loop. */
        (void)init_esp_sr_voice();
        ESP_LOGI(TAG, "S3 diagnostic boot stage=audio");
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(1000U));
        }
#endif
        if (xiaozhi_activation_session_pending) {
            const bool had_saved_session =
                xiaozhi_interaction_service.state != COMPANION_S3_XIAOZHI_INTERACTION_UNAVAILABLE;
            const companion_s3_xiaozhi_target_config_t refreshed_config = {
                .session = xiaozhi_pending_session,
                .use_esp_idf_certificate_bundle = true,
            };
            const bool persisted =
                companion_s3_xiaozhi_provisioning_store(&xiaozhi_pending_session);
            const bool transport_updated =
                persisted &&
                (had_saved_session
                     ? companion_s3_xiaozhi_target_configure(&xiaozhi_target, &refreshed_config)
                     : companion_s3_xiaozhi_interaction_service_restore(
                           &xiaozhi_interaction_service));
            if (transport_updated) {
                ESP_LOGI(TAG, "official Xiaozhi activation complete; configuration restored");
                xiaozhi_autonomous_start_requested = false;
            } else {
                ESP_LOGW(TAG, "official Xiaozhi activation persistence failed; remains offline");
            }
            xiaozhi_activation_session_pending = false;
            xiaozhi_pending_session = (companion_s3_xiaozhi_session_config_t){0};
        }
        if (!companion_s3_network_target_adapter_step(&network_target_adapter, now_ms)) {
            ESP_LOGW(TAG, "Wi-Fi bootstrap step failed; configuration remains fail-closed");
        }
        companion_s3_connectivity_t connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN;
        const bool xiaozhi_network_online =
            companion_s3_network_state_read(&network_state, &connectivity) &&
            connectivity == COMPANION_S3_CONNECTIVITY_ONLINE;
        /* Keep a configured station's startup association ahead of ESP-SR.
         * AP-only bootstrap never exits when its timeout is zero, so it cannot
         * be a prerequisite for local voice initialization. */
        const bool station_bootstrap_active =
            companion_s3_network_target_adapter_bootstrap_active(&network_target_adapter) &&
            network_target_adapter.credentials_loaded;
        const bool voice_init_retry_due = !esp_sr_voice_init_retry_scheduled ||
                                          (int32_t)(now_ms - esp_sr_voice_init_retry_at_ms) >= 0;
        if (esp_sr_voice_init_pending && voice_init_retry_due && !station_bootstrap_active &&
            (xiaozhi_ota_first_check_complete || !xiaozhi_activation_task_ready ||
             !xiaozhi_network_online)) {
#if COMPANION_S3_PRODUCT_AUDIO_ENABLED
            if (!esp_sr_model_partition_is_provisioned()) {
                ESP_LOGW(TAG, "ESP-SR model partition is not provisioned; local voice remains off");
                esp_sr_voice_init_pending = false;
            } else
#endif
            {
                (void)companion_s3_esp_sr_voice_service_init(&esp_sr_voice_service, NULL, NULL);
                if (init_esp_sr_voice()) {
                    esp_sr_voice_init_pending = false;
                    if (!xiaozhi_opus_uplink_ready) {
                        xiaozhi_opus_uplink_ready =
                            companion_s3_xiaozhi_opus_audio_uplink_target_init(
                                &xiaozhi_opus_audio_uplink_target, &i2s_audio_backend,
                                &xiaozhi_target, &audio_rx_arbiter);
                        if (!xiaozhi_opus_uplink_ready) {
                            ESP_LOGW(TAG,
                                     "Xiaozhi microphone uplink unavailable; retaining offline "
                                     "voice");
                        } else {
                            ESP_LOGI(TAG, "Xiaozhi microphone uplink initialized after ESP-SR");
                        }
                    }
                } else {
#if COMPANION_S3_PRODUCT_AUDIO_ENABLED
                    esp_sr_voice_init_retry_at_ms = now_ms + 10000U;
                    esp_sr_voice_init_retry_scheduled = true;
                    ESP_LOGW(TAG, "ESP-SR initialization failed; retry scheduled at %lu ms",
                             (unsigned long)esp_sr_voice_init_retry_at_ms);
#else
                    esp_sr_voice_init_pending = false;
#endif
                }
            }
        }
        if (ble_gatt_transport_initialized && radio_control_mutex != NULL &&
            xSemaphoreTake(radio_control_mutex, 0U) == pdTRUE) {
            if (!companion_s3_ble_gatt_transport_step(&ble_gatt_transport, now_ms)) {
                ESP_LOGW(TAG, "BLE GATT transport step failed; closing ingress");
                if (ble_gatt_transport_started) {
                    (void)companion_s3_ble_gatt_transport_stop(&ble_gatt_transport);
                    ble_gatt_transport_started = false;
                }
            }
            (void)xSemaphoreGive(radio_control_mutex);
        }
        bool xiaozhi_was_active =
            companion_s3_xiaozhi_interaction_owner_is_active(&xiaozhi_interaction_owner);
        if (companion_s3_xiaozhi_wake_request_expire(&xiaozhi_wake_request, now_ms)) {
            cancel_xiaozhi_wake_start();
            queue_offline_voice_feedback(OFFLINE_VOICE_FEEDBACK_CLOUD_UNAVAILABLE);
            ESP_LOGW(TAG, "Xiaozhi wake request expired; local voice remains available");
        }

        if (xiaozhi_interaction_owner_ready && xiaozhi_network_online &&
            !xiaozhi_autonomous_start_requested &&
            companion_s3_xiaozhi_wake_request_pending(&xiaozhi_wake_request) &&
            xiaozhi_interaction_service.state == COMPANION_S3_XIAOZHI_INTERACTION_CONFIGURED &&
            esp_wifi_set_ps(WIFI_PS_NONE) == ESP_OK &&
            companion_s3_xiaozhi_interaction_owner_request_autonomous_start(
                &xiaozhi_interaction_owner)) {
            xiaozhi_autonomous_start_requested = true;
            ESP_LOGI(TAG, "Xiaozhi restored session queued for autonomous network start");
        }

        if (xiaozhi_interaction_owner_ready && !alarm_playback.active &&
            !companion_s3_xiaozhi_interaction_owner_step(&xiaozhi_interaction_owner,
                                                         xiaozhi_network_online, now_ms) &&
            (xiaozhi_was_active || xiaozhi_autonomous_start_requested)) {
            if (companion_s3_xiaozhi_wake_request_cancel(&xiaozhi_wake_request)) {
                queue_offline_voice_feedback(OFFLINE_VOICE_FEEDBACK_CLOUD_UNAVAILABLE);
            }
            cancel_xiaozhi_wake_start();
            ESP_LOGW(TAG, "Xiaozhi interaction closed after network or session failure");
        }
        if (xiaozhi_was_active &&
            !companion_s3_xiaozhi_interaction_owner_is_active(&xiaozhi_interaction_owner)) {
            (void)companion_s3_xiaozhi_wake_request_cancel(&xiaozhi_wake_request);
            xiaozhi_autonomous_start_requested = false;
            (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
            /* Official Xiaozhi returns the audio service to idle after a
             * closed turn. Drop only buffered AFE/MultiNet stream data so a
             * transport boundary cannot be reported as a permanent model
             * fault on the next wake word. */
            if (esp_sr_voice_ready &&
                companion_s3_esp_sr_voice_model_backend_reset_stream(&esp_sr_voice_model) &&
                companion_s3_esp_sr_voice_runtime_reset(&esp_sr_voice_runtime)) {
                ESP_LOGI(TAG, "ESP-SR stream reset after Xiaozhi session close");
            }
        }
        if (!xiaozhi_target.configured &&
            companion_s3_xiaozhi_wake_request_cancel(&xiaozhi_wake_request)) {
            cancel_xiaozhi_wake_start();
        }
        const xiaozhi_wake_progress_t wake_progress =
            companion_s3_xiaozhi_opus_audio_uplink_target_step_wake(
                &xiaozhi_opus_audio_uplink_target, &xiaozhi_target,
                companion_s3_esp_sr_voice_model_backend_wake_audio_cache(&esp_sr_voice_model),
                companion_s3_xiaozhi_wake_request_pending(&xiaozhi_wake_request), XIAOZHI_WAKE_WORD,
                now_ms);
        if (wake_progress == XIAOZHI_WAKE_SENT &&
            companion_s3_xiaozhi_wake_request_consume(&xiaozhi_wake_request, true)) {
            ESP_LOGI(TAG, "Xiaozhi listen/start accepted after official wake sequence");
        } else if (wake_progress == XIAOZHI_WAKE_FAILED) {
            (void)companion_s3_xiaozhi_wake_request_cancel(&xiaozhi_wake_request);
            cancel_xiaozhi_wake_start();
            companion_s3_xiaozhi_target_close(&xiaozhi_target);
            queue_offline_voice_feedback(OFFLINE_VOICE_FEEDBACK_CLOUD_UNAVAILABLE);
            ESP_LOGW(TAG, "Xiaozhi wake sequence failed; local voice remains available");
        }
        if (online_ai_provisioning_owner.initialized &&
            companion_s3_online_ai_provisioning_owner_state(&online_ai_provisioning_owner) !=
                COMPANION_S3_ONLINE_AI_OWNER_IDLE &&
            !companion_s3_online_ai_provisioning_owner_step(&online_ai_provisioning_owner,
                                                            now_ms)) {
            ESP_LOGW(TAG, "online AI provisioning operation rejected or failed");
        }
        if (espclaw_provider_provisioning_owner.initialized &&
            (companion_s3_espclaw_provider_provisioning_owner_state(
                 &espclaw_provider_provisioning_owner) ==
                 COMPANION_S3_ESPCLAW_PROVIDER_OWNER_CONFIGURE_PENDING ||
             companion_s3_espclaw_provider_provisioning_owner_state(
                 &espclaw_provider_provisioning_owner) ==
                 COMPANION_S3_ESPCLAW_PROVIDER_OWNER_REVOKE_PENDING)) {
            const bool official_wechat_store_pending =
                espclaw_official_wechat_login_ready &&
                companion_s3_espclaw_official_wechat_login_target_store_pending(
                    &espclaw_official_wechat_login_target);
            const bool provider_step_ok = companion_s3_espclaw_provider_provisioning_owner_step(
                &espclaw_provider_provisioning_owner, now_ms);
            const companion_s3_espclaw_provider_provisioning_owner_state_t provider_state =
                companion_s3_espclaw_provider_provisioning_owner_state(
                    &espclaw_provider_provisioning_owner);

            if (!provider_step_ok) {
                ESP_LOGW(TAG, "ESP-Claw provider provisioning operation rejected or failed");
            }
            if (official_wechat_store_pending &&
                (provider_state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE ||
                 provider_state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_FAULT)) {
                espclaw_official_wechat_store_completed =
                    provider_step_ok && provider_state == COMPANION_S3_ESPCLAW_PROVIDER_OWNER_IDLE;
                espclaw_official_wechat_store_completion_pending = true;
            }
        }
        if (espclaw_official_wechat_store_completion_pending) {
            const bool completed =
                companion_s3_espclaw_official_wechat_login_target_after_provider_store(
                    &espclaw_official_wechat_login_target, espclaw_official_wechat_store_completed);
            const companion_s3_espclaw_official_wechat_login_state_t login_state =
                companion_s3_espclaw_official_wechat_login_state(
                    &espclaw_official_wechat_login_target.login);

            if (login_state != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING) {
                espclaw_official_wechat_store_completion_pending = false;
            }
            if (!completed && login_state != COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING) {
                ESP_LOGW(TAG, "official ESP-Claw WeChat credentials were not persisted");
            }
        }
        if (wifi_provisioning_owner.initialized &&
            companion_s3_wifi_provisioning_owner_state(&wifi_provisioning_owner) !=
                COMPANION_S3_WIFI_OWNER_IDLE &&
            !companion_s3_wifi_provisioning_owner_step(&wifi_provisioning_owner, now_ms)) {
            ESP_LOGW(TAG, "Wi-Fi provisioning operation rejected or failed");
        }
        if (espclaw_wechat_ready &&
            !companion_s3_espclaw_wechat_owner_step(&espclaw_wechat_owner, now_ms,
                                                    xiaozhi_network_online) &&
            companion_s3_espclaw_wechat_owner_state(&espclaw_wechat_owner) !=
                COMPANION_S3_ESPCLAW_WECHAT_OWNER_IDLE) {
            ESP_LOGW(TAG, "ESP-Claw WeChat owner entered fail-closed state");
        }
        if (espclaw_provider_bridge_ready &&
            !companion_s3_espclaw_provider_bridge_step(&espclaw_provider_bridge)) {
            ESP_LOGW(TAG, "ESP-Claw provider bridge failed; inbound reply quarantined");
            espclaw_provider_bridge_ready = false;
        }
        if (xiaozhi_opus_uplink_ready) {
            /* ESP-SR owns the RX arbiter while the local wake pipeline is
             * active. Once Xiaozhi has accepted listen/start, the network
             * capture task becomes the sole RX consumer for this turn. */
            if (companion_s3_xiaozhi_target_accepts_opus_uplink(&xiaozhi_target)) {
                (void)companion_s3_audio_rx_arbiter_release(&audio_rx_arbiter,
                                                            COMPANION_S3_AUDIO_RX_OWNER_ESP_SR);
            }
            companion_s3_xiaozhi_opus_audio_uplink_target_set_session_active(
                &xiaozhi_opus_audio_uplink_target,
                companion_s3_xiaozhi_target_accepts_opus_uplink(&xiaozhi_target));
            const bool audio_handoff_active =
                companion_s3_xiaozhi_target_accepts_opus_uplink(&xiaozhi_target);
            if (companion_s3_xiaozhi_audio_handoff_edge(xiaozhi_audio_handoff_active,
                                                        audio_handoff_active)) {
                ESP_LOGI(TAG, "Xiaozhi post-start audio handoff active=%u",
                         audio_handoff_active ? 1U : 0U);
                xiaozhi_audio_handoff_active = audio_handoff_active;
            }
            if (!companion_s3_xiaozhi_opus_audio_uplink_target_drain_one(
                    &xiaozhi_opus_audio_uplink_target)) {
                ESP_LOGW(TAG, "Xiaozhi microphone uplink send failed; closing session");
                companion_s3_xiaozhi_target_close(&xiaozhi_target);
                companion_s3_xiaozhi_opus_audio_uplink_target_set_session_active(
                    &xiaozhi_opus_audio_uplink_target, false);
            }
        }
        process_xiaozhi_observations(now_ms);
        process_xiaozhi_assistant_affect();
        voice_context.network_online = xiaozhi_network_online;
        if (!companion_s3_xiaozhi_opus_audio_uplink_target_is_session_active(
                &xiaozhi_opus_audio_uplink_target) &&
            companion_s3_audio_rx_arbiter_try_acquire(&audio_rx_arbiter,
                                                      COMPANION_S3_AUDIO_RX_OWNER_ESP_SR)) {
            process_esp_sr_voice(now_ms);
            (void)companion_s3_audio_rx_arbiter_release(&audio_rx_arbiter,
                                                        COMPANION_S3_AUDIO_RX_OWNER_ESP_SR);
        }
        process_online_ai_intents();
        if (u5_uart_ready) {
            companion_uart_affect_context_frame_t affect_context;
            companion_uart_u5_telemetry_frame_t telemetry;
            static uint8_t cota_wire[COMPANION_S3_COTA_FRAME_BYTES];
            size_t cota_length = 0U;

            if (!companion_s3_u5_uart_backend_poll(&u5_uart_backend)) {
                ESP_LOGW(TAG, "U5 UART receive poll failed");
                if (cota_session_owner_ready) {
                    companion_s3_cota_session_owner_invalidate(&cota_session_owner);
                }
                if (cota_admit_owner_ready) {
                    companion_s3_cota_admit_owner_invalidate(&cota_admit_owner);
                }
                if (cota_image_sender_ready) {
                    companion_s3_cota_image_sender_invalidate(&cota_image_sender);
                }
                if (cota_u5_trial_owner_ready) {
                    companion_s3_cota_u5_trial_owner_invalidate(&cota_u5_trial_owner);
                }
            }
            while (companion_s3_u5_uart_backend_take_affect_context(&u5_uart_backend,
                                                                    &affect_context)) {
                if (!companion_s3_u5_affect_context_accept(&u5_affect_context, &affect_context,
                                                           now_ms)) {
                    ESP_LOGW(TAG, "U5 affect context rejected");
                } else if (!companion_s3_lan_http_server_set_u5_affect_context(&affect_context,
                                                                               now_ms)) {
                    ESP_LOGD(TAG, "U5 affect status cache update deferred");
                }
            }
            companion_s3_owner_identity_target_service(&owner_identity_target, now_ms);
            while (companion_s3_u5_uart_backend_take_telemetry(&u5_uart_backend, &telemetry)) {
                if (companion_s3_pwa_source_facts_update_u5_telemetry(&u5_telemetry_facts,
                                                                      &telemetry, now_ms)) {
                    if (!companion_s3_lan_http_server_set_u5_telemetry(&telemetry, now_ms)) {
                        ESP_LOGD(TAG, "U5 telemetry cache update deferred");
                    }
                } else {
                    ESP_LOGW(TAG, "U5 telemetry rejected as invalid or out of sequence");
                }
            }
            companion_s3_lan_http_server_service_mood_history();
            while (cota_session_owner_ready) {
                // The session owner can send an exact replay before dispatching a request.
                if (cota_successor_transfer_active) {
                    const companion_s3_session_check_t authority =
                        cota_successor_transfer_authority(
                            (uint32_t)(esp_timer_get_time() / 1000LL));
                    if (authority == COMPANION_S3_SESSION_CHECK_BUSY) {
                        break;
                    }
                    if (authority != COMPANION_S3_SESSION_CHECK_CURRENT) {
                        cota_first_selection_cancel("successor package read authority lost");
                    }
                }
                if (!companion_s3_u5_uart_backend_take_cota(&u5_uart_backend, cota_wire,
                                                            sizeof(cota_wire), &cota_length) ||
                    cota_length == 0U) {
                    break;
                }
                const companion_s3_cota_session_state_t state_before_receive =
                    companion_s3_cota_session_owner_state(&cota_session_owner);
                const bool authenticated_before_receive = cota_session_owner.authenticated;
                const uint8_t attempts_before_receive = cota_session_owner.attempts;
                companion_s3_cota_frame_t pending_metadata = {0};
                companion_s3_cota_frame_t incoming_metadata = {0};
                const bool pending_metadata_valid =
                    cota_session_owner.request_length != 0U &&
                    companion_s3_cota_decode(cota_session_owner.request,
                                             cota_session_owner.request_length, &pending_metadata);
                const bool incoming_metadata_valid =
                    companion_s3_cota_decode(cota_wire, cota_length, &incoming_metadata);
                if (!companion_s3_cota_session_owner_receive(&cota_session_owner, cota_wire,
                                                             cota_length) &&
                    state_before_receive != COMPANION_S3_COTA_SESSION_RECOVERY) {
                    ESP_LOGW(
                        TAG,
                        "COTA RX rejected state=%u auth=%u pending_op=%u pending_seq=%lu "
                        "attempts=%u frame_v=%u frame_op=%u frame_flags=%u frame_seq=%lu "
                        "bytes=%u metadata_valid=%u",
                        (unsigned)state_before_receive, (unsigned)authenticated_before_receive,
                        pending_metadata_valid ? (unsigned)pending_metadata.operation : 0U,
                        (unsigned long)(pending_metadata_valid ? pending_metadata.sequence : 0U),
                        (unsigned)attempts_before_receive,
                        cota_length > 2U ? (unsigned)cota_wire[2] : 0U,
                        incoming_metadata_valid ? (unsigned)incoming_metadata.operation
                                                : (cota_length > 4U ? (unsigned)cota_wire[4] : 0U),
                        incoming_metadata_valid ? (unsigned)incoming_metadata.flags
                                                : (cota_length > 5U ? (unsigned)cota_wire[5] : 0U),
                        incoming_metadata_valid
                            ? (unsigned long)incoming_metadata.sequence
                            : (unsigned long)(cota_length >= 32U
                                                  ? ((uint32_t)cota_wire[28] |
                                                     ((uint32_t)cota_wire[29] << 8U) |
                                                     ((uint32_t)cota_wire[30] << 16U) |
                                                     ((uint32_t)cota_wire[31] << 24U))
                                                  : 0U),
                        (unsigned)cota_length, (unsigned)incoming_metadata_valid);
                }
                if (cota_successor_transfer_active) {
                    (void)companion_cota_read_service_poll(&cota_successor_read_service,
                                                           &cota_session_owner);
                } else {
                    (void)companion_cota_read_service_poll(&cota_read_service, &cota_session_owner);
                }
                cota_length = 0U;
            }
            const bool pair_exclusive =
                companion_s3_pair_usb_poll((uint32_t)(esp_timer_get_time() / 1000LL));
            cota_successor_boot_health_poll(!pair_exclusive && !cota_trust_active &&
                                                !cota_successor_transfer_active &&
                                                !atomic_load(&cota_first_busy),
                                            (uint32_t)(esp_timer_get_time() / 1000LL));
            if (pair_exclusive) {
                /* Finish only pre-existing requests; no new COTA operation
                 * may take the slot while local commissioning waits/runs. */
                if (cota_u5_snapshot_owner.pending)
                    cota_u5_snapshot_try_poll((uint32_t)(esp_timer_get_time() / 1000LL));
                if (cota_u5_health_owner.pending)
                    (void)companion_s3_cota_u5_health_owner_poll(&cota_u5_health_owner, NULL,
                                                                 now_ms);
            }
            if ((cota_trust_active || pair_exclusive) && cota_admission.revalidation_checking) {
                cota_revalidation_abort();
            }
            if (cota_session_owner_ready && !cota_trust_active && !pair_exclusive &&
                !cota_successor_transfer_active) {
                (void)cota_revalidate_admission();
                (void)restore_joint_ota_owner();
                cota_restore_installed_admission_binding();
                (void)companion_cota_read_service_poll(&cota_read_service, &cota_session_owner);
                if (!atomic_load(&cota_first_busy)) {
                    cota_successor_boot_poll();
                }
                if (cota_read_service.state == COMPANION_COTA_READ_CHECKING) {
                    const uint32_t before_checked = cota_read_service.checked;
                    const uint32_t package_bytes = cota_read_service.package.bytes;
                    if (!companion_cota_read_service_step(&cota_read_service,
                                                          &cota_session_owner)) {
                        ESP_LOGE(TAG,
                                 "COTA immutable read grant failed error=%u checked=%lu bytes=%lu; "
                                 "durable selection requires reconciliation",
                                 (unsigned)cota_read_service.last_error,
                                 (unsigned long)cota_read_service.failed_checked,
                                 (unsigned long)package_bytes);
                        cota_first_selection_cancel("immutable read grant failed");
                    } else if (cota_read_service.state == COMPANION_COTA_READ_READY ||
                               cota_read_service.checked / 65536U != before_checked / 65536U) {
                        ESP_LOGI(TAG, "COTA immutable read grant state=%u checked=%lu bytes=%lu",
                                 (unsigned)cota_read_service.state,
                                 (unsigned long)cota_read_service.checked,
                                 (unsigned long)package_bytes);
                    }
                }
                if (cota_admission_revalidated &&
                    cota_read_service.state == COMPANION_COTA_READ_READY) {
                    cota_admit_selection_ready = true;
                }
            }
            const bool trust_exclusive =
                !pair_exclusive && cota_session_owner_ready &&
                cota_trust_request_poll((uint32_t)(esp_timer_get_time() / 1000LL));
            if (!pair_exclusive && !trust_exclusive) {
                cota_install_request_poll((uint32_t)(esp_timer_get_time() / 1000LL));
            }
            if (cota_session_owner_ready) {
                const companion_s3_cota_session_state_t state_before_poll =
                    companion_s3_cota_session_owner_state(&cota_session_owner);
                const bool authenticated_before_poll = cota_session_owner.authenticated;
                const bool waiting_for_response =
                    state_before_poll == COMPANION_S3_COTA_SESSION_WAIT_RESPONSE ||
                    state_before_poll == COMPANION_S3_COTA_SESSION_WAIT_OPERATION;
                const uint8_t attempts_before_poll = cota_session_owner.attempts;
                const uint32_t timeout_before_poll =
                    state_before_poll == COMPANION_S3_COTA_SESSION_WAIT_OPERATION
                        ? cota_session_owner.operation_timeout_ms
                        : cota_session_owner.config.timeout_ms;
                const uint32_t cota_poll_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
                const uint32_t elapsed_before_poll = cota_poll_ms - cota_session_owner.sent_at_ms;
                companion_s3_cota_frame_t pending_metadata = {0};
                const bool pending_metadata_valid =
                    waiting_for_response && cota_session_owner.request_length != 0U &&
                    companion_s3_cota_decode(cota_session_owner.request,
                                             cota_session_owner.request_length, &pending_metadata);
                const companion_s3_session_check_t retry_authority =
                    (cota_successor_prepare_pending || cota_successor_health_active)
                        ? cota_successor_transfer_authority(cota_poll_ms)
                        : COMPANION_S3_SESSION_CHECK_CURRENT;
                if (retry_authority == COMPANION_S3_SESSION_CHECK_DENIED) {
                    cota_first_selection_cancel("successor prepare retransmit denied");
                }
                const bool session_poll_ok =
                    retry_authority != COMPANION_S3_SESSION_CHECK_CURRENT ||
                    companion_s3_cota_session_owner_poll(&cota_session_owner);
                if (waiting_for_response && !session_poll_ok &&
                    companion_s3_cota_session_owner_needs_recovery(&cota_session_owner)) {
                    const bool retry_limit =
                        attempts_before_poll >= COMPANION_S3_COTA_HELLO_ATTEMPTS &&
                        elapsed_before_poll >= timeout_before_poll;
                    ESP_LOGW(
                        TAG,
                        "COTA first recovery reason=%s state=%u auth=%u pending_op=%u "
                        "pending_seq=%lu attempts=%u elapsed_ms=%lu timeout_ms=%lu",
                        retry_limit ? "retry_limit" : "poll_failure", (unsigned)state_before_poll,
                        (unsigned)authenticated_before_poll,
                        pending_metadata_valid ? (unsigned)pending_metadata.operation : 0U,
                        (unsigned long)(pending_metadata_valid ? pending_metadata.sequence : 0U),
                        (unsigned)attempts_before_poll, (unsigned long)elapsed_before_poll,
                        (unsigned long)timeout_before_poll);
                }
                cota_u5_durable_state_try_poll(cota_poll_ms);
                if (!pair_exclusive && !trust_exclusive) {
                    if (cota_u5_rollback_owner_ready) {
                        (void)companion_s3_cota_u5_rollback_owner_poll(
                            &cota_u5_rollback_owner, (uint32_t)(esp_timer_get_time() / 1000LL));
                    }
                    if (cota_u5_trial_owner_ready &&
                        (companion_s3_cota_u5_trial_owner_state(&cota_u5_trial_owner) ==
                             COMPANION_S3_COTA_U5_TRIAL_PENDING ||
                         companion_s3_cota_u5_trial_owner_state(&cota_u5_trial_owner) ==
                             COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING)) {
                        if (!companion_s3_cota_u5_trial_owner_poll(&cota_u5_trial_owner)) {
                            ESP_LOGW(TAG, "COTA U5 TRIAL deferred/rejected state=%u error=%u",
                                     (unsigned)cota_u5_trial_owner.state,
                                     (unsigned)cota_u5_trial_owner.error);
                        }
                    }
                    if (cota_admit_owner_ready) {
                        if (joint_ota.initialized &&
                            (joint_ota.record.stage == COMPANION_JOINT_OTA_VERIFIED ||
                             joint_ota.record.stage == COMPANION_JOINT_OTA_WAIT_POWER)) {
                            const companion_s3_cota_admit_state_t state =
                                companion_s3_cota_admit_owner_state(&cota_admit_owner);
                            if ((state == COMPANION_S3_COTA_ADMIT_IDLE ||
                                 state == COMPANION_S3_COTA_ADMIT_RECOVERY) &&
                                cota_admit_can_restart_durable() &&
                                companion_s3_cota_admit_owner_restart_durable(&cota_admit_owner)) {
                                ESP_LOGI(TAG, "COTA durable ADMIT re-verification started");
                            }
                        } else if (!joint_ota.initialized) {
                            if (companion_s3_cota_admit_owner_rearm_unstarted(&cota_admit_owner)) {
                                ESP_LOGI(TAG, "COTA unstarted ADMIT owner rearmed after reconnect");
                            }
                            if (cota_admit_selection_ready &&
                                companion_s3_cota_session_owner_state(&cota_session_owner) ==
                                    COMPANION_S3_COTA_SESSION_ESTABLISHED &&
                                cota_first_administrator_current() &&
                                companion_s3_cota_admit_owner_state(&cota_admit_owner) ==
                                    COMPANION_S3_COTA_ADMIT_IDLE &&
                                !companion_s3_cota_admit_owner_start(&cota_admit_owner)) {
                                ESP_LOGW(TAG, "COTA trusted package admission start rejected");
                            }
                        }
                        (void)companion_s3_cota_admit_owner_poll(&cota_admit_owner);
                    }
                    cota_u5_trial_try_requery();
                    cota_install_try_commit(now_ms);
                    cota_s3_stage_try_start();
                    cota_s3_stage_try_poll();
                    cota_power_ready_try_commit(now_ms);
                    cota_s3_activation_try_commit(now_ms);
                    cota_trial_try_poll();
                    cota_s3_ready_try_commit(now_ms);
                    cota_u5_trial_try_commit(now_ms);
                    cota_image_sender_try_start();
                    if (cota_image_sender_ready &&
                        (companion_s3_cota_image_sender_state(&cota_image_sender) ==
                             COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING ||
                         companion_s3_cota_image_sender_state(&cota_image_sender) ==
                             COMPANION_S3_COTA_IMAGE_SENDER_WRITE_PENDING ||
                         companion_s3_cota_image_sender_state(&cota_image_sender) ==
                             COMPANION_S3_COTA_IMAGE_SENDER_FINISH_PENDING)) {
                        if (!companion_s3_cota_image_sender_poll(&cota_image_sender)) {
                            ESP_LOGW(TAG, "COTA U5 image deferred/rejected op=%u state=%u error=%u",
                                     (unsigned)cota_image_sender.pending_operation,
                                     (unsigned)cota_image_sender.state,
                                     (unsigned)cota_image_sender.error);
                        }
                    }
                    cota_u5_staged_try_commit(now_ms);
                    if (companion_s3_cota_probe_poll(
                            &cota_probe, &cota_session_owner,
                            cota_idle_probe_allowed(
                                atomic_load(&cota_first_busy), cota_first_persist_attempted,
                                cota_admission_revalidated, joint_ota.initialized,
                                companion_s3_cota_admit_owner_active(&cota_admit_owner),
                                cota_successor_transfer_active ||
                                    (cota_first_request_pending && joint_ota.initialized &&
                                     joint_ota.record.stage == COMPANION_JOINT_OTA_COMPLETED))) ==
                        COMPANION_S3_COTA_PROBE_VERIFIED)
                        ESP_LOGI(TAG, "COTA current session probe verified; not firmware health");
                    /* The read service and native image measurement can run
                     * after the application loop sampled its clock. */
                    if (!cota_u5_health_owner.pending) {
                        cota_u5_snapshot_try_poll((uint32_t)(esp_timer_get_time() / 1000LL));
                    }
                    cota_u5_health_try_poll((uint32_t)(esp_timer_get_time() / 1000LL));
                    cota_rollback_peer_phase_poll((uint32_t)(esp_timer_get_time() / 1000LL));
                    cota_health_try_sample((uint32_t)(esp_timer_get_time() / 1000LL));
                    cota_decision_try_commit();
                    cota_u5_decision_try_exchange((uint32_t)(esp_timer_get_time() / 1000LL));
                    cota_s3_confirm_try_mark_valid();
                    cota_u5_health_try_start((uint32_t)(esp_timer_get_time() / 1000LL));
                    cota_u5_durable_state_try_start((uint32_t)(esp_timer_get_time() / 1000LL));
                    if (!cota_u5_health_owner.pending) {
                        cota_u5_snapshot_try_start((uint32_t)(esp_timer_get_time() / 1000LL));
                    }
                    cota_first_selection_poll();
                }
                if (companion_s3_cota_session_owner_needs_recovery(&cota_session_owner)) {
                    if (!cota_recovery_reported) {
                        ESP_LOGW(TAG,
                                 "COTA session owner entered recovery; no OTA action is admitted");
                        cota_first_selection_cancel("COTA session recovery");
                        cota_revalidation_abort();
                    }
                    cota_recovery_reported = true;
                    const bool staging_released =
                        !s3_ota_backend_ready ||
                        (!companion_s3_ota_target_stage_in_progress(&s3_ota_backend) &&
                         !s3_ota_backend.active) ||
                        companion_s3_ota_target_abort(&s3_ota_backend).accepted;
                    if (staging_released) {
                        companion_cota_read_service_reset(&cota_read_service);
                    }
                    cota_admission_revalidated = false;
                    cota_admit_selection_ready = false;
                    if (cota_u5_durable_state_owner_ready) {
                        companion_s3_cota_u5_durable_state_owner_invalidate(
                            &cota_u5_durable_state_owner);
                    }
                    cota_u5_durable_state_session_known = false;
                    cota_u5_durable_source_idle = false;
                    cota_u5_durable_preinstall_transaction = 0U;
                    cota_u5_durable_state_attempted = false;
                    cota_u5_durable_state_retry_at_ms = now_ms;
                    cota_u5_durable_reconciliation =
                        COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE;
                    if (cota_u5_snapshot_owner_ready) {
                        companion_s3_cota_u5_snapshot_owner_invalidate(&cota_u5_snapshot_owner);
                    }
                    if (cota_u5_health_owner_ready) {
                        companion_s3_cota_u5_health_owner_invalidate(&cota_u5_health_owner);
                    }
                    if (cota_u5_decision_owner_ready) {
                        companion_s3_cota_u5_decision_owner_invalidate(&cota_u5_decision_owner);
                        cota_u5_decision_peer_logged = false;
                        cota_u5_decision_exchange_attempted = false;
                    }
                    if (cota_admit_owner_ready) {
                        companion_s3_cota_admit_owner_invalidate(&cota_admit_owner);
                    }
                    if (cota_image_sender_ready) {
                        companion_s3_cota_image_sender_invalidate(&cota_image_sender);
                    }
                    if (cota_u5_trial_owner_ready) {
                        companion_s3_cota_u5_trial_owner_invalidate(&cota_u5_trial_owner);
                    }
                    if (cota_u5_rollback_owner_ready) {
                        companion_s3_cota_u5_rollback_owner_invalidate(&cota_u5_rollback_owner);
                    }
                } else {
                    cota_recovery_reported = false;
                }
                if (companion_s3_cota_reconnect_poll(&cota_reconnect, &cota_session_owner,
                                                     (uint32_t)(esp_timer_get_time() / 1000LL),
                                                     cota_reconnect_boundary, NULL)) {
                    cota_recovery_reported = false;
                    ESP_LOGI(TAG,
                             "COTA fresh handshake started after stream-boundary reconciliation");
                }
            }
        }
        if (u5_uart_ready &&
            (u5_heartbeat_sequence == 0U ||
             (uint32_t)(now_ms - u5_last_heartbeat_ms) >= COMPANION_S3_U5_HEARTBEAT_PERIOD_MS)) {
            u5_heartbeat_sequence++;
            if (u5_heartbeat_sequence == 0U) {
                u5_heartbeat_sequence = 1U;
            }
            if (companion_s3_u5_uart_backend_send_heartbeat(&u5_uart_backend,
                                                            u5_heartbeat_sequence)) {
                u5_last_heartbeat_ms = now_ms;
            } else {
                ESP_LOGW(TAG, "U5 heartbeat transmit failed");
            }
        }
        const bool runtime_step_ok = companion_s3_target_runtime_step(&target_runtime);
        cota_runtime_step_observed = runtime_step_ok;
        cota_maintenance_step_observed =
            companion_s3_target_runtime_maintenance_idle(&target_runtime);
        cota_runtime_step_observed_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        cota_local_health_try_poll(cota_runtime_step_observed_ms);
        if (!runtime_step_ok &&
            target_runtime.last_reason == COMPANION_S3_TARGET_REASON_COMPLETION_REJECTED) {
            ESP_LOGW(TAG, "S3 intent reservation could not be released");
        }
        prepare_local_model_if_available();
        if (offline_voice_runtime_ready && !offline_tts_asset_verified &&
            scheduler.active_service == COMPANION_S3_SERVICE_NONE &&
            offline_tts_asset_init(now_ms)) {
            offline_tts_release();
        }
        if (!alarm_playback.active) {
            process_offline_u5_decision(now_ms);
            process_offline_voice_feedback(now_ms);
            process_offline_voice(now_ms);
        }
        process_alarm_playback(now_ms);
        report_main_stack_high_water(now_ms);
        /* CONFIG_FREERTOS_HZ is 100, so pdMS_TO_TICKS(1U) becomes zero.
         * While the
         * Xiaozhi sender is active, a zero-delay main loop can
         * starve IDLE0 even though
         * the capture task yields correctly. */
        /* Admission and successor verification stream the package over stop-and-wait UART.
         * Use the existing nonzero one-tick yield while it is active, so the
         * receive turn does not consume the fixed admission deadline. */
        const bool cota_stream_active = cota_successor_boot.verifier.active ||
                                        cota_successor_transfer_active ||
                                        companion_s3_cota_admit_owner_active(&cota_admit_owner);
        vTaskDelay(esp_sr_voice_ready || cota_stream_active ? 1U : pdMS_TO_TICKS(20U));
    }

    /* The product loop is intentionally unbounded; retain the explicit
     * lifecycle stop for future controlled shutdown paths and contract
     * coverage. */
    companion_s3_target_runtime_stop(&target_runtime);
}
