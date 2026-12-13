cmake_minimum_required(VERSION 3.22)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

set(CMAKE_PROJECT_NAME target)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/cmake/gcc-arm-none-eabi.cmake"
        CACHE FILEPATH "STM32U5 ARM GNU toolchain")
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(${CMAKE_PROJECT_NAME} C ASM)

add_executable(${CMAKE_PROJECT_NAME})

set(U5_FREERTOS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/freertos-kernel-11.2.0")
set(U5_LVGL_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/lvgl-8.3.0")
set(LV_CONF_PATH "${CMAKE_CURRENT_LIST_DIR}/lv_conf.h" CACHE STRING
    "Companion U5 LVGL configuration")

# Keep the software-only fallback explicit. LVGL is enabled only when the
# complete checked-in upstream tree and the target-owned configuration exist.
# Default contract: COMPANION_LVGL_AVAILABLE=0.
set(U5_LVGL_AVAILABLE 0)
if(EXISTS "${U5_LVGL_ROOT}/CMakeLists.txt"
   AND EXISTS "${U5_LVGL_ROOT}/src/core/lv_obj.c"
   AND EXISTS "${LV_CONF_PATH}")
    set(U5_LVGL_AVAILABLE 1)
endif()

# CubeMX remains the source of generated pin/peripheral files. This project
# owned integration file only supplies the stable target-library boundary.
include(cmake/companion_stm32cube_integration.cmake)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../app"
    "${CMAKE_CURRENT_LIST_DIR}/../bootloader/include"
    "${CMAKE_CURRENT_LIST_DIR}/../ui"
    "${CMAKE_CURRENT_LIST_DIR}/../../contracts"
    "${CMAKE_CURRENT_LIST_DIR}/../../host"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp"
    "${CMAKE_CURRENT_LIST_DIR}/../rtos"
    "${U5_LVGL_ROOT}"
    "${U5_FREERTOS_ROOT}/Source/include"
    "${U5_FREERTOS_ROOT}/Source/portable/GCC/ARM_CM33_NTZ/non_secure"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/include")

set(COMPANION_U5_COTA_INSTALL_ENABLED OFF CACHE BOOL
    "Compile the signed Secondary-slot installer into an OTA application")
set(COMPANION_MCUBOOT_PUBLIC_KEY_C "" CACHE FILEPATH
    "imgtool-generated MCUboot key table shared with the bootloader")
set(U5_COTA_INSTALL_ENABLED 0)
option(COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING "Explicit native-signed first Trust maintenance" OFF)
option(COMPANION_U5_COTA_PAIR_PROVISION "Explicit native-signed local pair maintenance" OFF)
if(COMPANION_U5_COTA_PAIR_PROVISION)
    if(NOT COMPANION_U5_COTA_INSTALL_ENABLED)
        message(FATAL_ERROR "Pair provisioning requires signed OTA installer")
    endif()
    if(COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING)
        message(FATAL_ERROR "Pair and first Trust maintenance cannot share a boot")
    endif()
    set(COMPANION_U5_COTA_PAIR_GENERATION "0" CACHE STRING "Nonzero fixed-pair generation")
    if(NOT COMPANION_U5_COTA_PAIR_GENERATION MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "Pair maintenance requires a nonzero decimal generation")
    endif()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        COMPANION_U5_COTA_PAIR_GENERATION=${COMPANION_U5_COTA_PAIR_GENERATION}U)
    foreach(PIN "HOST_PUBLIC:130" "BINDING:64" "KEY_ID:16" "S3_MAC:12" "U5_UID:24")
        string(REPLACE ":" ";" FIELDS "${PIN}")
        list(GET FIELDS 0 NAME)
        list(GET FIELDS 1 LENGTH)
        set(SYMBOL "COMPANION_U5_COTA_PAIR_${NAME}")
        set(${SYMBOL} "" CACHE STRING "Public fixed-pair ${NAME} lowercase hex")
        string(LENGTH "${${SYMBOL}}" ACTUAL_LENGTH)
        if(NOT ACTUAL_LENGTH EQUAL LENGTH OR NOT "${${SYMBOL}}" MATCHES "^[0-9a-f]+$")
            message(FATAL_ERROR "Pair maintenance requires exact public ${SYMBOL}")
        endif()
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ${SYMBOL}="${${SYMBOL}}")
    endforeach()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE COMPANION_U5_COTA_PAIR_PROVISION=1)
else()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE COMPANION_U5_COTA_PAIR_PROVISION=0)
endif()
if(COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING)
    if(NOT COMPANION_U5_COTA_INSTALL_ENABLED)
        message(FATAL_ERROR "First Trust commissioning requires signed OTA installer")
    endif()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING=1)
else()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING=0)
endif()

option(COMPANION_COTA_USB_BOARD_ONLY "Qualify USB boards with motion outputs inhibited" OFF)
if(COMPANION_COTA_USB_BOARD_ONLY)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE COMPANION_COTA_USB_BOARD_ONLY=1)
else()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE COMPANION_COTA_USB_BOARD_ONLY=0)
endif()

option(COMPANION_U5_USB_DESKTOP_TOF "Enable VL53L1X in the USB desktop product" OFF)
if(COMPANION_U5_USB_DESKTOP_TOF AND
   (NOT COMPANION_COTA_USB_BOARD_ONLY OR COMPANION_U5_COTA_PAIR_PROVISION OR
    COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING))
    message(FATAL_ERROR "USB desktop ToF requires the USB product profile, not maintenance")
endif()
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    COMPANION_U5_USB_DESKTOP_TOF=$<BOOL:${COMPANION_U5_USB_DESKTOP_TOF}>)

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    COMPANION_U5_FREERTOS_KERNEL_AVAILABLE=1
    COMPANION_LVGL_AVAILABLE=${U5_LVGL_AVAILABLE})

set(COMPANION_U5_OTA_PRIMARY_BUILD OFF CACHE BOOL
    "Enable application writes to the MCUboot Primary trailer")
if(COMPANION_U5_OTA_PRIMARY_BUILD)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        COMPANION_U5_OTA_PRIMARY_BUILD=1)
endif()

if(COMPANION_U5_COTA_INSTALL_ENABLED)
    if(NOT COMPANION_U5_OTA_PRIMARY_BUILD)
        message(FATAL_ERROR "COTA installer requires the OTA application build")
    endif()
    if(COMPANION_MCUBOOT_PUBLIC_KEY_C STREQUAL "" OR
       NOT EXISTS "${COMPANION_MCUBOOT_PUBLIC_KEY_C}")
        message(FATAL_ERROR "COTA installer requires COMPANION_MCUBOOT_PUBLIC_KEY_C from the bootloader signing key")
    endif()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        COMPANION_U5_COTA_INSTALL_ENABLED=1)
else()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        COMPANION_U5_COTA_INSTALL_ENABLED=0)
endif()

set(COMPANION_U5_USB_RECOVERY_FROM_SHA256 "" CACHE STRING "Exact signed predecessor for local USB recovery")
set(COMPANION_U5_USB_RECOVERY_UID "" CACHE STRING "Target UID for local USB recovery")
if(COMPANION_U5_USB_RECOVERY_FROM_SHA256 OR COMPANION_U5_USB_RECOVERY_UID)
    string(LENGTH "${COMPANION_U5_USB_RECOVERY_FROM_SHA256}" RECOVERY_HASH_LENGTH)
    string(LENGTH "${COMPANION_U5_USB_RECOVERY_UID}" RECOVERY_UID_LENGTH)
    if(NOT COMPANION_U5_USB_DESKTOP_TOF OR NOT COMPANION_U5_COTA_INSTALL_ENABLED OR
       NOT RECOVERY_HASH_LENGTH EQUAL 64 OR NOT RECOVERY_UID_LENGTH EQUAL 24 OR
       NOT COMPANION_U5_USB_RECOVERY_FROM_SHA256 MATCHES "^[0-9a-f]+$" OR
       NOT COMPANION_U5_USB_RECOVERY_UID MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "Local recovery requires a signed USB desktop build and exact predecessor SHA-256 and UID")
    endif()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        COMPANION_U5_USB_RECOVERY_FROM_SHA256="${COMPANION_U5_USB_RECOVERY_FROM_SHA256}"
        COMPANION_U5_USB_RECOVERY_UID="${COMPANION_U5_USB_RECOVERY_UID}")
endif()

set(COMPANION_VECTOR_TABLE_OFFSET "" CACHE STRING
    "Optional SystemInit vector-table offset for a slot-linked application")
if(NOT COMPANION_VECTOR_TABLE_OFFSET STREQUAL "")
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        VECT_TAB_OFFSET=${COMPANION_VECTOR_TABLE_OFFSET})
    # system_stm32u5xx.c is compiled in the separate CubeMX driver object
    # target. Propagate the slot vector offset to that compilation unit too.
    target_compile_definitions(stm32cubemx INTERFACE
        VECT_TAB_OFFSET=${COMPANION_VECTOR_TABLE_OFFSET})
endif()

# Build the checked-in upstream LVGL tree with the target-owned lv_conf.h.
if(U5_LVGL_AVAILABLE)
    add_subdirectory("${U5_LVGL_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/lvgl")
    # Keep pixel blending/mask loops speed-optimized without changing the
    # application's size profile, RTOS/peripheral code or vendor algorithms.
    target_compile_options(lvgl PRIVATE $<$<COMPILE_LANGUAGE:C>:-O3>)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE lvgl)
    target_link_options(${CMAKE_PROJECT_NAME} PRIVATE "LINKER:--wrap=_lv_draw_mask_cleanup")
endif()

set(U5_TARGET_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Core/Src/companion_stm32u5xx_it.c"
    "${CMAKE_CURRENT_LIST_DIR}/companion_u5_target_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_reset_reason_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_task_watchdog_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_profile_flash_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_trust_policy_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_pair_record_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_pair_uart.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_pair_record.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_pair_commission.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_trust_commission_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_trust_commission.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_admission_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_decision_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_deployment_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_deployment.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_cota_install_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_flash_ecc_fault.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_peer_facts.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_ota_image_confirmation_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bootloader/src/u5_ota_rollback_counter_target.c"

    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_ui.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_binding.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_bridge.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_gesture_input.c"
     "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_game_view_model.c"
     "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_face_view_model.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_frame_visibility.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_render_attribution.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_sw_blend.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_circle_cache.c"
    "${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_html_view.c"
    "${U5_LVGL_ROOT}/src/font/lv_font_simsun_16_cjk.c"
    "${U5_LVGL_ROOT}/src/font/lv_font_simsun_settings_16.c"
    "${U5_LVGL_ROOT}/src/font/lv_font_montserrat_12.c"
    "${U5_LVGL_ROOT}/src/font/lv_font_montserrat_14.c"

    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_display_port.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_dht22_decoder.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_dht22_target_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_vl53l1x_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_vl53l1x_target_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_vl53l1x_hal_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_pca9685_hal_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_pca9685_target_bootstrap.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_ft6336.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_ili9341_transport.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_touch_port.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_lvgl_port.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_dma_cache.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_sensor_snapshot_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_power_adc_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_power_adc_target_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_power_adc_hal_reader.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_s3_uart_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_mpu6050_motion_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_mpu6050_target_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_i2c_owner.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_i2c1_recovery.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bsp/u5_touch_recovery.c"

    "${CMAKE_CURRENT_LIST_DIR}/../rtos/u5_task_model.c"
    "${CMAKE_CURRENT_LIST_DIR}/../rtos/u5_fatal_fault_stage.c"
    "${CMAKE_CURRENT_LIST_DIR}/../rtos/u5_freertos_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../rtos/u5_task_watchdog.c"
    "${CMAKE_CURRENT_LIST_DIR}/../rtos/u5_sensor_acquisition_runtime.c"

    "${CMAKE_CURRENT_LIST_DIR}/../app/device_status_service.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/environment_service.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/esp12f_telemetry.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_runtime_telemetry.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_runtime_telemetry_tx.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_fault_log.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_fault_log_storage.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_fault_persistence_retry.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_w25q128_protocol.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ota_protocol.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ota_transport.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ota_link_owner.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ota_staging.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ota_boot_control.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_trial_ready_binding.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_link.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_pair_auth.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_hello.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_crypto.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_package.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_reader.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_session_owner.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_snapshot.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_health.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_health_target.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_admit.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_admission_journal.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_decision_authorizer.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_image_transfer.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_install_journal.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_install_owner.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_rollback_owner.c"
    "${CMAKE_CURRENT_LIST_DIR}/companion_cota_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_trust_policy.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_cota_dma_ring.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/sha256.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/hmac.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/ecc.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/ecc_dsa.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/ecc_dh.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/aes_encrypt.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/ccm_mode.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/ctr_mode.c"
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0/ext/tinycrypt/lib/source/utils.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ota_image_confirmation.c"
    "${CMAKE_CURRENT_LIST_DIR}/../bootloader/src/u5_ota_rollback_counter.c"
    "${CMAKE_CURRENT_LIST_DIR}/u5_w25q128_target_backend.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_runtime_fault_publisher.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_low_power_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_reset_reason.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/esp12f_at_transport.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/intent_service.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/local_info_ai.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/game_policy.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/game_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/fixed_game_apps.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_ui_game_controller.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_tinyml_model.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_tinyml_runtime.c"
     "${CMAKE_CURRENT_LIST_DIR}/../app/u5_actuator_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_servo_pwm.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_servo_pwm_scheduler.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_pca9685_servo_protocol.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_pca9685_target_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_pca9685_scheduler_bridge.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_servo_calibration.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_servo_output_safety.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_actuator_task.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_quadruped_runtime.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_foot_trajectory.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_leg_motion.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_leg_kinematics.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_leg_kinematics_3dof.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_quadruped_3dof_motion.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_gait_scheduler.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_servo_load_model.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_power_fault_simulator.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_movement_fault_model.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_motion_anomaly.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_motion_target_binding.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_tof_motion_guard.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/u5_tof_sample_cache.c"
     "${CMAKE_CURRENT_LIST_DIR}/../app/u5_attitude_compensation.c"
     "${CMAKE_CURRENT_LIST_DIR}/../app/u5_physical_fault_model.c"
     "${CMAKE_CURRENT_LIST_DIR}/../app/u5_actuator_intent_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/power_policy.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/profile_emotion_service.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/local_pin_auth.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/profile_emotion_persistence.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/runtime_coordinator.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/s3_link_supervisor.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/s3_observation_fusion_adapter.c"
    "${CMAKE_CURRENT_LIST_DIR}/../app/ui_state.c"

    "${CMAKE_CURRENT_LIST_DIR}/../../contracts/u5_game_package.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../contracts/u5_game_protocol.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../contracts/companion_contracts.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../host/safety_authority.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../host/behavior_policy.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../host/dual_board_link.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../contracts/uart_protocol.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../contracts/observation_protocol.c"

    "${U5_FREERTOS_ROOT}/Source/tasks.c"
    "${U5_FREERTOS_ROOT}/Source/queue.c"
    "${U5_FREERTOS_ROOT}/Source/list.c"
    "${U5_FREERTOS_ROOT}/Source/timers.c"
    "${U5_FREERTOS_ROOT}/Source/event_groups.c"
    "${U5_FREERTOS_ROOT}/Source/stream_buffer.c"
    "${U5_FREERTOS_ROOT}/Source/portable/GCC/ARM_CM33_NTZ/non_secure/port.c"
    "${U5_FREERTOS_ROOT}/Source/portable/GCC/ARM_CM33_NTZ/non_secure/portasm.c")

# CubeMX may emit an interrupt stub under a path whose basename matches the
# owned IRQ implementation. Keep only the target-owned ISR source.
list(FILTER U5_TARGET_SOURCES EXCLUDE REGEX "stm32u5xx_it[.]c$")
list(APPEND U5_TARGET_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Core/Src/companion_stm32u5xx_it.c")
if(COMPANION_U5_COTA_INSTALL_ENABLED)
    set(U5_MCUBOOT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/mcuboot-2.4.0")
    set(U5_BOOTUTIL_ROOT "${U5_MCUBOOT_ROOT}/boot/bootutil")
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        "${U5_BOOTUTIL_ROOT}/include"
        "${U5_BOOTUTIL_ROOT}/src")
    list(APPEND U5_TARGET_SOURCES
        "${COMPANION_MCUBOOT_PUBLIC_KEY_C}"
        "${CMAKE_CURRENT_LIST_DIR}/u5_cota_boot_image.c"
        "${CMAKE_CURRENT_LIST_DIR}/../bootloader/src/flash_map_backend.c"
        "${CMAKE_CURRENT_LIST_DIR}/../bootloader/src/asn1_compat.c"
        "${CMAKE_CURRENT_LIST_DIR}/../bootloader/src/u5_ota_security_counter.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_find_key.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_img_hash.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_img_security_cnt.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_misc.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_area.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_loader.c"
        "${U5_BOOTUTIL_ROOT}/src/bootutil_public.c"
        "${U5_BOOTUTIL_ROOT}/src/caps.c"
        "${U5_BOOTUTIL_ROOT}/src/fault_injection_hardening.c"
        "${U5_BOOTUTIL_ROOT}/src/image_ecdsa.c"
        "${U5_BOOTUTIL_ROOT}/src/image_validate.c"
        "${U5_BOOTUTIL_ROOT}/src/loader.c"
        "${U5_BOOTUTIL_ROOT}/src/swap_misc.c"
        "${U5_BOOTUTIL_ROOT}/src/swap_scratch.c"
        "${U5_BOOTUTIL_ROOT}/src/tlv.c")
    set_source_files_properties("${U5_BOOTUTIL_ROOT}/src/loader.c" PROPERTIES
        COMPILE_OPTIONS "-Wno-unused-but-set-variable")
endif()
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/../ui/lvgl_sw_blend.c"
    PROPERTIES COMPILE_OPTIONS "-O3")
target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${U5_TARGET_SOURCES})
