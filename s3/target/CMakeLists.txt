# Normal board builds retain the integration workspace as their input root.
# The release wrapper freezes shared inputs inside its unique ignored snapshot.
set(companion_shared_root "${CMAKE_CURRENT_LIST_DIR}/../..")
if(DEFINED ENV{COMPANION_S3_SHARED_SOURCE_ROOT})
    file(TO_CMAKE_PATH "$ENV{COMPANION_S3_SHARED_SOURCE_ROOT}" companion_shared_root)
endif()

set(app_sources "${CMAKE_CURRENT_LIST_DIR}/lan_http_server.c"
                "${CMAKE_CURRENT_LIST_DIR}/alarm_target.c"
                "${CMAKE_CURRENT_LIST_DIR}/owner_identity_target.c"
                "${CMAKE_CURRENT_LIST_DIR}/member_directory_target.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_crypto.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_deployment.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_deployment_record.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_file.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_read_service.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_partition_identity.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_image_sender.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_staged_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_s3_activation_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_s3_staging_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_coordinator_phase_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_install_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_trial_ready_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_trial_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_rollback_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_floor_journal.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_pair_finalization.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_runtime_health.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_trial_runtime.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_package.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_trust.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_trust_nvs.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_trust_coordinator.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_pair_record.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_pair_commission.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_pair_usb.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_first_provision.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_nvs_preserve.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_storage_witness.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_storage_snapshot.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_fe_install.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_floor_nvs.c"
                "${CMAKE_CURRENT_LIST_DIR}/cota_admission.c"
                "${CMAKE_CURRENT_LIST_DIR}/joint_ota_nvs.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_candidate_boot_nvs.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_health_nvs.c"
                "${CMAKE_CURRENT_LIST_DIR}/s3_cota_decision_nvs.c"
                "${CMAKE_CURRENT_LIST_DIR}/main.c"
                "${CMAKE_CURRENT_LIST_DIR}/espclaw_official_adapter.c"
                "${CMAKE_CURRENT_LIST_DIR}/espclaw_fat_recovery.c"
                "${CMAKE_CURRENT_LIST_DIR}/espclaw_provider_config.c"
                "${CMAKE_CURRENT_LIST_DIR}/espclaw_provider_provisioning_target.c"
                "${CMAKE_CURRENT_LIST_DIR}/espclaw_official_wechat_login_target.c")

    set(companion_sources "${CMAKE_CURRENT_LIST_DIR}/../app/agent_state.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/alarm_service.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/administrator_pairing.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/member_directory.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/owner_identity.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/radio_control.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/audio_target_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/i2s_timeout_contract.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/i2s_slot_contract.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/audio_hil_playback_probe.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/biometric_auth.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/capture_session_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/intent_gateway.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/lan_http_runtime.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/lan_video_privacy.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/lan_video_stream.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/lan_video_stream_session.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_model_provider.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_model_resource_catalog.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_model_utf8.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_model_manifest_parser.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_model_inference.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_model_runtime.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_voice_provider.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_voice_runtime_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/perception_ai_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/perception_observation_gateway.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/perception_tracker.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/privacy_memory.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/provider_boundary.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/provisioning_authorization.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/wifi_provisioning_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/wifi_provisioning_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/ble_provisioning_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/ble_provisioning_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/ble_gatt_protocol.c"
                          "${CMAKE_CURRENT_LIST_DIR}/ble_provisioning_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/ble_gatt_transport.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_agent_runtime.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_target_bridge.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_cap_registry.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_official_call_queue.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_official_filesystem.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_provider_policy.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_provider_provisioning_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_provider_provisioning_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_official_wechat_login.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_skill_dispatcher.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_extension.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_extension_router.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_workflow.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/game_package_service.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/remote_entry_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/remote_entry_policy.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/wechat_entry_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/wechat_webhook_transport.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_wechat_protocol.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_wechat_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_wechat_provider_bridge.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/espclaw_wechat_http_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/resource_scheduler.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/session_bootstrap.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/session_bootstrap_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/service_coordinator.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/target_runtime.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/signed_update.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/joint_ota_coordinator.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/joint_ota_journal.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_candidate_boot_journal.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_decision_journal.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_decision_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/signed_update_target_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/ota_target_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/cota_remote_bridge_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_remote_bridge.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/storage_service.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/storage_target_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/face_model_deployment.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/pwa_assets.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/pwa_media_api.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/pwa_state_api.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/mood_history.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/network_state.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/wifi_credentials.c"
                           "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_websocket_session.c"
                           "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_websocket_receive_queue.c"
                           "${CMAKE_CURRENT_LIST_DIR}/../app/websocket_client_frame.c"
                           "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_wake_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_activation.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_activation_system_info.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_activation_state.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_websocket_endpoint.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_interaction_service.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_interaction_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_http_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_observation_bridge.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_assistant_affect_bridge.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_mcp_catalog.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_opus_audio_bridge.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_audio_handoff.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_wake_audio_cache.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_wake_audio_preroll.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/xiaozhi_opus_audio_uplink.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/audio_rx_arbiter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/ai_session.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/online_ai_credentials.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/online_ai_http_request.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/online_ai_endpoint.c"
                          "${CMAKE_CURRENT_LIST_DIR}/ai_target_composition.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/online_ai_provider.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/online_ai_admission.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/online_ai_runtime.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/offline_dialogue.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_u5_affect_context.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_link.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_pair_auth.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_snapshot.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_snapshot_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_durable_state_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_durable_state_reconciliation.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_first_selection.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_health_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_u5_decision_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_trusted_facts.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_session_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_admit_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_reconnect.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_cota_probe.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/s3_u5_uart_multiplexer.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/offline_intent_grammar.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/esp_sr_voice_runtime.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/local_language_profile.c"
                          "${CMAKE_CURRENT_LIST_DIR}/i2s_audio_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/u5_uart_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/camera_target_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/ov2640_target_binding.c"
                          "${CMAKE_CURRENT_LIST_DIR}/ov2640_esp_camera_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/camera_perception_target_composition.c"
                          "${CMAKE_CURRENT_LIST_DIR}/face_recognition_target.cpp"
                          "${CMAKE_CURRENT_LIST_DIR}/offline_voice_target_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/esp_sr_voice_model_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/esp_sr_voice_service.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/esp_sr_voice_model_contract.c"
                          "${CMAKE_CURRENT_LIST_DIR}/../app/esp_sr_afe_contract.c"
                          "${CMAKE_CURRENT_LIST_DIR}/local_model_target_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/local_model_sd_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/local_model_inference_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/local_model_resident_assets.c"
                          "${CMAKE_CURRENT_LIST_DIR}/local_model_greedy_decode.c"
                          "${CMAKE_CURRENT_LIST_DIR}/sd_storage_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/session_bootstrap_target_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/session_bootstrap_biometric_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/biometric_fact_provider.c"
                          "${CMAKE_CURRENT_LIST_DIR}/online_ai_target_backend.c"
                          "${CMAKE_CURRENT_LIST_DIR}/online_ai_target_service.c"
                          "${CMAKE_CURRENT_LIST_DIR}/online_ai_provisioning.c"
                          "${CMAKE_CURRENT_LIST_DIR}/online_ai_provisioning_owner.c"
                          "${CMAKE_CURRENT_LIST_DIR}/network_target_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/wifi_provisioning.c"
                          "${CMAKE_CURRENT_LIST_DIR}/xiaozhi_websocket_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/xiaozhi_opus_audio_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/xiaozhi_opus_audio_uplink_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/xiaozhi_provisioning.c"
                          "${CMAKE_CURRENT_LIST_DIR}/xiaozhi_activation_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/xiaozhi_interaction_target_adapter.c"
                          "${CMAKE_CURRENT_LIST_DIR}/wechat_webhook_target.c"
                          "${CMAKE_CURRENT_LIST_DIR}/espclaw_wechat_target.c")

        list(APPEND app_sources ${companion_sources}
          "${companion_shared_root}/contracts/u5_game_package.c"
          "${companion_shared_root}/contracts/u5_game_protocol.c"
          "${companion_shared_root}/contracts/uart_protocol.c"
          "${companion_shared_root}/contracts/observation_protocol.c")
            list(REMOVE_DUPLICATES app_sources)

                idf_component_register(
                    SRCS ${app_sources}
                    INCLUDE_DIRS
                    "."
                    "../app"
                    "${companion_shared_root}/contracts"
                    "${companion_shared_root}/third_party/slvdev_esp32_ai/runtime"
                    REQUIRES esp_http_server esp_timer cota_cbor esp_http_client driver fatfs spiffs mbedtls nvs_flash
                            esp_event esp_netif esp_wifi tcp_transport esp_websocket_client espressif__cjson app_update spi_flash esp_psram
                            espressif__esp-sr espressif__esp32-camera espressif__esp_audio_codec bt
                            espressif__human_face_detect espressif__human_face_recognition
                            app_claw app_config
                            claw_core claw_cap claw_event_router claw_manager claw_memory claw_skill
                            cap_agent_mgr cap_cli cap_files cap_http_request cap_im_local
                            cap_llm_config cap_llm_inspect cap_router_mgr cap_scheduler
                            cap_session_mgr cap_skill_mgr cap_system cap_web_search
                            cap_im_platform cap_lua cap_mcp_client cap_mcp_server mcp_mdns
                            espressif__mdns settings)

# PlatformIO's build_flags do not propagate into this ESP-IDF component's
# compile database. The reviewed product target owns the existing MicroSD
# backend, which is required for externally stored face models.
target_compile_definitions(${COMPONENT_LIB} PRIVATE COMPANION_S3_PRODUCT_SD_ENABLED=1)
target_compile_definitions(${COMPONENT_LIB} PRIVATE COMPANION_COTA_PAIR_AUTH_REQUIRED=1)

if(CONFIG_COMPANION_COTA_USB_BOARD_ONLY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE COMPANION_COTA_USB_BOARD_ONLY=1)
else()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE COMPANION_COTA_USB_BOARD_ONLY=0)
endif()

if(CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK OR CONFIG_APP_ANTI_ROLLBACK)
    message(FATAL_ERROR "COTA uses protected journal counters, not irreversible eFuse anti-rollback")
endif()

# ESP-IDF's app descriptor is weak, but its secure-version Kconfig option is
# available only with eFuse anti-rollback. Set the field in that one component
# without enabling the bootloader feature or changing generated IDF source.
if(CONFIG_COMPANION_COTA_IMAGE_COUNTER GREATER 0)
    idf_component_get_property(esp_app_format_lib esp_app_format COMPONENT_LIB)
    target_compile_definitions(${esp_app_format_lib} PRIVATE
        CONFIG_BOOTLOADER_APP_SECURE_VERSION=${CONFIG_COMPANION_COTA_IMAGE_COUNTER})
endif()
