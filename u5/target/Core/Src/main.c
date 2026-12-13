/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2026 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "gpdma.h"
#include "i2c.h"
#include "icache.h"
#include "octospi.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"
#include "adc.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "companion_u5_target_runtime.h"
#include "u5_cota_deployment_target.h"
#include "u5_cota_trust_commission_target.h"
#include "u5_cota_trust_policy_target.h"
#include "u5_cota_pair_record_target.h"
#include "u5_cota_pair_uart.h"
#include "u5_ft6336.h"
#include "u5_i2c1_recovery.h"
#include "u5_touch_recovery.h"
#include "u5_ili9341_transport.h"
#include "lvgl_binding.h"
#include "local_pin_auth.h"
#include "lvgl_gesture_input.h"
#include "lvgl_target_view.h"
#include "u5_ui_game_controller.h"
#include "u5_fatal_fault_stage.h"
#include "u5_freertos_runtime.h"
#include "u5_lvgl_port.h"
#include "u5_dma_cache.h"
#include "u5_mpu6050_motion_adapter.h"
#include "u5_mpu6050_target_backend.h"
#include "u5_dht22_target_backend.h"
#include "u5_vl53l1x_hal_backend.h"
#include "u5_s3_uart_adapter.h"
#include "u5_cota_dma_ring.h"
#include "companion_cota_runtime.h"
#include "u5_cota_admission_target.h"
#include "u5_cota_decision_target.h"
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
#include "bootutil/bootutil_public.h"
#include "u5_cota_install_target.h"
#endif
#include "u5_cota_peer_facts.h"
#include "rng.h"
#include "u5_sensor_snapshot_adapter.h"
#include "u5_sensor_acquisition_runtime.h"
#include "u5_power_adc_adapter.h"
#include "u5_power_adc_hal_reader.h"
#include "u5_power_adc_target_backend.h"
#include "esp12f_at_transport.h"
#include "u5_profile_flash_backend.h"
#include "u5_runtime_telemetry.h"
#include "u5_runtime_telemetry_tx.h"
#include "u5_movement_fault_model.h"
#include "u5_motion_target_binding.h"
#include "u5_pca9685_hal_adapter.h"
#include "u5_tof_sample_cache.h"
#include "u5_fault_log.h"
#include "u5_fault_persistence_retry.h"
#include "u5_runtime_fault_publisher.h"
#include "u5_w25q128_target_backend.h"
#include "u5_reset_reason_target.h"
#include "u5_pca9685_target_bootstrap.h"
#include "u5_task_watchdog_target.h"
#include "u5_cota_health_target.h"

#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
#include "lvgl.h"
#endif

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#endif

#include <stddef.h>
#include <stdatomic.h>
#include <string.h>
#include <stdint.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
static companion_u5_target_runtime_t g_u5_runtime;
static companion_uart_owner_result_frame_t g_owner_result;
static bool g_owner_result_pending;
static companion_u5_lvgl_binding_t g_u5_lvgl;
static companion_u5_local_pin_auth_t g_local_pin_auth;
static companion_uart_pin_verify_frame_t g_local_pin_request;
static bool g_local_pin_request_pending;
typedef struct {
    uint32_t sequence;
    companion_uart_pin_status_t status;
} companion_u5_local_pin_reply_t;
static companion_u5_local_pin_reply_t g_local_pin_reply;
static bool g_local_pin_reply_pending;
static _Atomic uint32_t g_local_pin_active_sequence;
static _Atomic bool g_local_management_authorized;
static companion_u5_lvgl_target_view_t g_u5_lvgl_view;
static companion_u5_ui_game_controller_t g_u5_ui_game_controller;
static companion_u5_lvgl_target_port_t g_u5_lvgl_port;
static companion_u5_lvgl_gesture_input_t g_u5_gesture_input;
static companion_u5_freertos_runtime_t g_u5_freertos;
static companion_u5_task_watchdog_target_t g_u5_task_watchdog_target;
static companion_u5_ili9341_transport_t g_ili9341;
static companion_u5_ft6336_t g_ft6336;
static companion_u5_i2c1_recovery_t g_i2c1_recovery;
static companion_u5_touch_recovery_t g_touch_recovery;
static companion_u5_mpu6050_target_backend_t g_mpu6050_target_backend;
static companion_u5_mpu6050_motion_adapter_t g_mpu6050_motion_adapter;
static companion_u5_dht22_target_backend_t g_dht22_target_backend;
static companion_u5_vl53l1x_target_backend_t g_vl53l1x_target_backend;
static companion_u5_s3_uart_adapter_t g_s3_uart_adapter;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
typedef struct {
    companion_uart_assistant_affect_frame_t affect;
    uint32_t received_at_ms;
} companion_u5_assistant_affect_message_t;

static StaticQueue_t g_assistant_affect_queue_storage;
static uint8_t g_assistant_affect_queue_buffer[sizeof(companion_u5_assistant_affect_message_t)];
static QueueHandle_t g_assistant_affect_queue;
#endif
static companion_cota_runtime_t g_cota_runtime;
static companion_u5_cota_admission_target_t g_cota_admission_target;
static companion_u5_cota_snapshot_target_t g_cota_snapshot_target;
static companion_u5_cota_source_policy_context_t g_cota_source_policy;
static companion_u5_cota_health_target_t g_cota_health_target;
static companion_u5_cota_decision_target_t g_cota_decision_target;
static uint32_t g_cota_ui_handler_seen;
static uint32_t g_cota_watchdog_refresh_seen;
static volatile uint32_t g_cota_ui_service_at_ms;
static volatile uint32_t g_cota_watchdog_service_at_ms;
static _Atomic uint32_t g_cota_persistence_service_at_ms;
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
static companion_u5_cota_install_target_t g_cota_install_target;
#endif
static companion_u5_cota_workspace_t g_cota_admission_workspace;
static companion_u5_cota_peer_facts_owner_t g_cota_peer_facts;
static bool g_cota_admission_target_attempted;
static bool g_cota_rng_attempted;
static bool g_cota_rng_ready;
static companion_u5_sensor_acquisition_runtime_t g_u5_sensor_acquisition;
static companion_u5_power_adc_adapter_t g_u5_power_adc;
static companion_u5_power_adc_target_backend_t g_u5_power_adc_target;
static bool g_u5_power_adc_target_ready;
static bool g_u5_power_adc_init_attempted;
static companion_esp12f_at_transport_t g_esp12f_at_transport;
static companion_u5_profile_journal_t g_u5_profile_journal;
static companion_u5_fault_log_t g_u5_fault_log;
static companion_u5_runtime_fault_publisher_t g_u5_fault_publisher;
static companion_u5_fault_persistence_retry_t g_u5_fault_persistence_retry;
static _Atomic bool g_u5_fault_storage_retry_pending;
static _Atomic bool g_cota_persistence_fault_latched;
#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING == 1
static companion_u5_cota_commission_observation_t g_cota_commission_observation;
static _Atomic bool g_cota_commission_observation_ready;
#endif
static uint32_t g_u5_fault_storage_retry_at_ms;
static companion_u5_w25q128_target_backend_t g_u5_w25q128;
static bool g_u5_storage_init_attempted;
static bool g_u5_pca9685_attach_attempted;
static bool g_u5_vl53l1x_boot_attempted;
static companion_u5_quadruped_runtime_t g_u5_quadruped_runtime;
static companion_u5_motion_target_binding_t g_u5_motion_binding;
static companion_u5_gait_scheduler_t g_u5_motion_scheduler;
static companion_u5_attitude_compensation_t g_u5_attitude_compensation;
static companion_u5_servo_output_safety_t g_u5_servo_output_safety;
static companion_u5_quadruped_3dof_motion_config_t g_u5_motion_config;
static companion_u5_power_result_t g_u5_motion_power = {0};
static companion_u5_movement_fault_input_t g_u5_motion_fault = {0};
static uint8_t g_esp12f_uart_rx_byte;
enum { COMPANION_U5_S3_UART_DMA_CAPACITY = 2048U };
static uint8_t g_s3_uart_dma_buffer[COMPANION_U5_S3_UART_DMA_CAPACITY];
static volatile uint32_t g_s3_uart_dma_wrap_count;
static volatile bool g_s3_uart_dma_started;
static volatile bool g_s3_uart_dma_fault;
static companion_u5_cota_dma_ring_t g_s3_uart_dma_ring;
static volatile bool g_esp12f_uart_rx_armed;
static volatile bool g_esp12f_uart_fault;
static bool g_mpu6050_available;
static bool g_dht22_available;
static bool g_vl53l1x_available;
static bool g_u5_sensor_acquisition_ready;
static volatile bool g_u5_ui_runtime_fault;
static uint8_t g_u5_telemetry_line[COMPANION_U5_RUNTIME_TELEMETRY_LINE_CAPACITY];
static volatile bool g_u5_telemetry_tx_busy;
static companion_u5_runtime_telemetry_tx_t g_u5_telemetry_tx;
static uint32_t g_u5_telemetry_next_ms;
static volatile bool g_u5_lcd_dma_armed;
static volatile bool g_u5_lcd_dma_starting;
static volatile uint32_t g_u5_lcd_dma_transaction_id;
static volatile bool g_i2c1_timeout_observed;
static bool g_i2c1_recovery_bus_owned;
static volatile uint32_t g_i2c1_first_timeout_source;
static volatile uint32_t g_i2c1_first_timeout_elapsed_ms;
static volatile uint32_t g_i2c1_first_timeout_scl_high;
static volatile uint32_t g_i2c1_first_timeout_sda_high;
static volatile uint32_t g_i2c1_first_timeout_isr;

static void initialize_pca9685_output(void) {
    const companion_u5_pca9685_config_t config = {
        .i2c_address = 0x40U,
        .oscillator_hz = 25000000U,
        .frame_hz = 50U,
        .min_pulse_us = 500U,
        .max_pulse_us = 2500U,
    };

    companion_u5_actuator_config_t actuator = {0};
    companion_u5_servo_pwm_config_t pwm = {.min_pulse_us = 500U,
                                           .max_pulse_us = 2500U,
                                           .neutral_pulse_us = 1500U,
                                           .min_angle_deg = 0,
                                           .max_angle_deg = 180};
    const companion_u5_attitude_config_t attitude = {3000, 1000, 1000, 100U};

    for (uint32_t i = 0U; i < COMPANION_U5_ACTUATOR_CHANNELS; ++i) {
        actuator.minimum_deg[i] = 0;
        actuator.maximum_deg[i] = 180;
        actuator.neutral_deg[i] = 90;
    }
    actuator.max_step_deg = 5;
    actuator.gait_phase_period_ms = 250U;
    actuator.command_timeout_ms = 1000U;
    g_u5_motion_config =
        (companion_u5_quadruped_3dof_motion_config_t){.trajectory = {30.0F, 20.0F, 1.0F},
                                                      .origin_x_mm = 62.0F,
                                                      .origin_y_mm = 40.0F,
                                                      .origin_z_mm = -50.0F};
    for (uint32_t i = 0U; i < COMPANION_U5_GAIT_LEGS; ++i) {
        g_u5_motion_config.lateral_sign[i] = i < 2U ? 1.0F : -1.0F;
        g_u5_motion_config.legs[i] = (companion_u5_leg_kinematics_3dof_config_t){
            27.5F, 55.0F, 77.5F,  90.0F,   90.0F,  90.0F,   1,     1,
            1,     0.0F,  180.0F, -180.0F, 180.0F, -180.0F, 180.0F};
    }
    (void)companion_u5_servo_output_safety_init(&g_u5_servo_output_safety,
                                                companion_u5_pca9685_hal_set_output_enabled, NULL);
    if (!companion_u5_quadruped_runtime_init_deferred(&g_u5_quadruped_runtime, &actuator, &pwm,
                                                      &config, 20U) ||
        !companion_u5_quadruped_runtime_bind_output_safety(&g_u5_quadruped_runtime,
                                                           &g_u5_servo_output_safety) ||
        !companion_u5_gait_scheduler_init(&g_u5_motion_scheduler, 250U) ||
        !companion_u5_attitude_compensation_init(&g_u5_attitude_compensation, &attitude) ||
        !companion_u5_motion_target_binding_init(&g_u5_motion_binding, &g_u5_quadruped_runtime,
                                                 &g_u5_motion_config, &g_u5_motion_scheduler,
                                                 &g_u5_attitude_compensation)) {
        if (g_u5_quadruped_runtime.initialized) {
            companion_u5_pca9685_scheduler_bridge_abort(&g_u5_quadruped_runtime.bridge);
        }
        return;
    }
    companion_u5_quadruped_runtime_attach_power(&g_u5_quadruped_runtime, &g_u5_motion_power);
    companion_u5_quadruped_runtime_attach_fault_input(&g_u5_quadruped_runtime, &g_u5_motion_fault);
}

static bool handle_game_ui_event(companion_u5_lvgl_touch_event_t event,
                                 companion_u5_lvgl_page_t page_before,
                                 companion_u5_lvgl_game_t game_before) {
    companion_u5_lvgl_game_t selected;

    if (event == COMPANION_U5_LVGL_TOUCH_GAME_SELECT_SNAKE) {
        selected = COMPANION_U5_LVGL_GAME_SNAKE;
        return companion_u5_ui_game_controller_select(&g_u5_ui_game_controller, selected);
    }
    if (event >= COMPANION_U5_LVGL_TOUCH_GAME_INPUT_UP &&
        event <= COMPANION_U5_LVGL_TOUCH_GAME_INPUT_PAUSE) {
        return page_before == COMPANION_U5_LVGL_PAGE_GAME &&
               game_before != COMPANION_U5_LVGL_GAME_NONE &&
               companion_u5_ui_game_controller_input(&g_u5_ui_game_controller, event);
    }
    if (event == COMPANION_U5_LVGL_TOUCH_BACK && page_before == COMPANION_U5_LVGL_PAGE_GAME) {
        companion_u5_ui_game_controller_stop(&g_u5_ui_game_controller);
        return true;
    }
    return true;
}

static bool publish_game_view(void) {
    companion_u5_ui_game_snapshot_t snapshot;

    if (g_u5_lvgl.ui.frame.page != COMPANION_U5_LVGL_PAGE_GAME) {
        companion_u5_ui_game_controller_stop(&g_u5_ui_game_controller);
        return true;
    }
    if (!companion_u5_ui_game_controller_snapshot(&g_u5_ui_game_controller, &snapshot) ||
        !companion_u5_lvgl_target_view_set_game_snapshot(&g_u5_lvgl_view, &snapshot)) {
        return false;
    }
    return true;
}

static bool tick_game_controller(void) {
    if (g_u5_lvgl.ui.frame.page != COMPANION_U5_LVGL_PAGE_GAME) {
        companion_u5_ui_game_controller_stop(&g_u5_ui_game_controller);
        return true;
    }
    if (!companion_u5_ui_game_controller_tick(&g_u5_ui_game_controller,
                                              COMPANION_U5_UI_PERIOD_MS)) {
        return false;
    }
    return publish_game_view();
}

static bool local_touch_recovery_active(void);
static void service_local_i2c1_recovery(uint32_t now_ms);

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
static StaticSemaphore_t g_i2c1_mutex_storage;
static SemaphoreHandle_t g_i2c1_mutex;
static bool g_i2c1_lock_enabled;
#endif
/* Read-only HIL diagnostics for the first failing task and stage. These do
 * not alter recovery
 * behavior; they make an intentional panic actionable. */
volatile uint32_t g_u5_runtime_task_fault;
volatile uint32_t g_u5_ui_task_fault;
volatile uint32_t g_u5_runtime_failure_stage;
volatile uint32_t g_u5_lcd_init_complete;
volatile uint32_t g_u5_lcd_flush_started;
volatile uint32_t g_u5_lcd_flush_completed;
volatile uint32_t g_u5_lcd_flush_wait_ticks_last;
volatile uint32_t g_u5_lcd_flush_wait_ticks_max;
volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_last;
volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_max;
volatile uint32_t g_u5_lcd_flush_wait_ticks_accum_current;
volatile uint32_t g_u5_lcd_dma_error_count;
volatile uint32_t g_u5_lcd_dma_irq_count;
volatile uint32_t g_u5_lcd_spi_irq_count;
volatile uint32_t g_u5_lcd_spi_error;
volatile uint32_t g_u5_lcd_backlight_enabled;
volatile uint32_t g_u5_boot_stage;
volatile uint32_t g_u5_clock_error_stage;
volatile uint32_t g_u5_freertos_scheduler_ready;
/* Read-only SWD evidence counters. They distinguish a stalled task from a
 * stalled LVGL
 * draw/flush sequence without changing product behavior. */
volatile uint32_t g_u5_runtime_task_cycles;
volatile uint32_t g_u5_ui_task_cycles;
volatile uint32_t g_u5_lvgl_handler_entries;
volatile uint32_t g_u5_lvgl_handler_exits;
volatile uint32_t g_u5_sensor_acquisition_ticks_last;
volatile uint32_t g_u5_sensor_acquisition_ticks_max;
volatile uint32_t g_u5_ui_telemetry_ticks_last;
volatile uint32_t g_u5_ui_telemetry_ticks_max;
volatile uint32_t g_u5_runtime_target_step_ticks_last;
volatile uint32_t g_u5_runtime_target_step_ticks_max;
volatile uint32_t g_u5_runtime_motion_binding_ticks_last;
volatile uint32_t g_u5_runtime_motion_binding_ticks_max;
volatile uint32_t g_u5_runtime_pre_target_ticks_last;
volatile uint32_t g_u5_runtime_pre_target_ticks_max;
volatile uint32_t g_u5_runtime_peripheral_init_ticks_last;
volatile uint32_t g_u5_runtime_peripheral_init_ticks_max;
volatile uint32_t g_u5_runtime_recovery_service_ticks_last;
volatile uint32_t g_u5_runtime_recovery_service_ticks_max;
volatile uint32_t g_u5_runtime_tof_boot_ticks_last;
volatile uint32_t g_u5_runtime_tof_boot_ticks_max;
volatile uint32_t g_u5_runtime_pca9685_attach_ticks_last;
volatile uint32_t g_u5_runtime_pca9685_attach_ticks_max;
volatile uint32_t g_u5_runtime_power_adc_init_ticks_last;
volatile uint32_t g_u5_runtime_power_adc_init_ticks_max;
volatile uint32_t g_u5_runtime_storage_init_ticks_last;
volatile uint32_t g_u5_runtime_storage_init_ticks_max;
volatile uint32_t g_u5_touch_samples;
volatile uint32_t g_u5_touch_read_current;
volatile uint32_t g_u5_touch_read_failed;
volatile uint32_t g_u5_touch_transport_failures;
volatile uint32_t g_u5_touch_semantic_rejections;
volatile uint32_t g_u5_touch_irq_callbacks;
volatile uint32_t g_u5_touch_samples_irq;
volatile uint32_t g_u5_touch_samples_gesture;
volatile uint32_t g_u5_touch_samples_idle_probe;
volatile uint32_t g_u5_touch_lock_timeouts;
volatile uint32_t g_u5_touch_hal_timeouts;
volatile uint32_t g_u5_touch_hal_nacks;
volatile uint32_t g_u5_touch_hal_bus_errors;
volatile uint32_t g_u5_touch_hal_arbitration_lost;
volatile uint32_t g_u5_touch_hal_overruns;
volatile uint32_t g_u5_touch_hal_other_errors;
volatile uint32_t g_u5_touch_last_hal_error;
volatile uint32_t g_u5_touch_recovery_suppressions;
volatile uint32_t g_u5_touch_recovery_requests;
volatile uint32_t g_u5_touch_recovery_completions;
volatile uint32_t g_u5_touch_raw_pressed;
volatile uint32_t g_u5_touch_raw_x;
volatile uint32_t g_u5_touch_raw_y;
volatile uint32_t g_u5_touch_logical_pressed;
volatile uint32_t g_u5_touch_logical_x;
volatile uint32_t g_u5_touch_logical_y;
volatile uint32_t g_u5_touch_gesture_active;
volatile uint32_t g_u5_touch_gesture_events_generated;
volatile uint32_t g_u5_touch_gesture_events_queued;
volatile uint32_t g_u5_touch_gesture_events_coalesced;
volatile uint32_t g_u5_touch_view_events;
volatile uint32_t g_u5_touch_events_accepted;
volatile uint32_t g_u5_touch_events_rejected;
static volatile uint32_t g_u5_s3_heartbeat_present;
static volatile uint32_t g_u5_s3_heartbeat_verified;
static volatile uint32_t g_u5_s3_heartbeat_sequence;
static volatile uint32_t g_u5_s3_heartbeat_received_at_ms;
static volatile uint32_t g_u5_dht22_valid;
static volatile int32_t g_u5_dht22_temperature_centi_c;
static volatile uint32_t g_u5_dht22_humidity_centipercent;
static volatile uint32_t g_u5_vl53l1x_valid;
static volatile uint32_t g_u5_vl53l1x_distance_mm;
static volatile uint32_t g_u5_vl53l1x_poll_successes;
static volatile uint32_t g_u5_vl53l1x_poll_failures;
static volatile uint32_t g_u5_mpu6050_valid;
static volatile uint32_t g_u5_mpu6050_stable;
static volatile uint32_t g_u5_mpu6050_last_result;
static volatile uint32_t g_u5_mpu6050_recovery_suppressions;
static volatile uint32_t g_u5_mpu6050_direct_read_failures;
static bool g_mpu6050_cached_state;
static bool g_mpu6050_cached_valid;
static bool g_mpu6050_cached_stable;
static uint32_t g_mpu6050_cached_at_ms;
static int16_t g_mpu6050_cached_pitch_deg100;
static int16_t g_mpu6050_cached_roll_deg100;
static uint32_t g_mpu6050_next_sample_ms;
static companion_uart_u5_telemetry_frame_t g_u5_uplink_telemetry;
static uint32_t g_u5_uplink_telemetry_sequence;
static uint32_t g_u5_uplink_telemetry_next_ms;
static bool g_u5_uplink_telemetry_valid;
static volatile uint32_t g_u5_source_valid_mask;
static volatile uint32_t g_u5_source_failures[COMPANION_U5_RUNTIME_SOURCE_COUNT];
static volatile uint32_t g_u5_source_age_ms[COMPANION_U5_RUNTIME_SOURCE_COUNT];
static volatile uint32_t g_u5_movement_fault;
static volatile uint32_t g_u5_fault_persistence_attempts;
static volatile uint32_t g_u5_fault_persistence_failures;
static volatile uint32_t g_u5_fault_persistence_ticks_last;
static volatile uint32_t g_u5_fault_persistence_ticks_max;
static volatile uint32_t g_u5_fault_persistence_ui_cycles_last;
static volatile uint32_t g_u5_fault_persistence_ui_cycles_max;
#if COMPANION_COTA_USB_BOARD_ONLY != 1 || COMPANION_U5_USB_DESKTOP_TOF == 1
static companion_u5_tof_sample_cache_t g_u5_tof_sample_cache;
#endif
static volatile bool g_touch_irq_pending;
static bool g_touch_read_deferred;
static bool g_touch_read_bus_recovery_handoff;
static uint32_t g_touch_next_sample_ms;
static uint32_t g_touch_idle_probe_ms;
static uint8_t g_touch_retry_count;
static uint8_t g_touch_idle_candidate_samples;
static uint16_t g_touch_idle_candidate_x;
static uint16_t g_touch_idle_candidate_y;
static companion_u5_target_output_t g_u5_pending_output;
static volatile bool g_u5_output_pending;

static void ensure_u5_runtime_telemetry_irq(void) { HAL_NVIC_EnableIRQ(USART1_IRQn); }
static void initialize_pair_uart(void);
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
static atomic_uint g_pair_runtime_quiesced;
static uint32_t cota_pair_gate_flags(void);
#endif

static void record_target_stage_ticks(volatile uint32_t *last, volatile uint32_t *maximum,
                                      uint32_t started_tick, uint32_t completed_tick) {
    const uint32_t elapsed_ticks = completed_tick - started_tick;

    if (last != NULL) {
        *last = elapsed_ticks;
    }
    if (maximum != NULL && elapsed_ticks > *maximum) {
        *maximum = elapsed_ticks;
    }
}

static bool
start_u5_runtime_telemetry_tx(const companion_u5_runtime_telemetry_snapshot_t *snapshot) {
    size_t length;
    HAL_StatusTypeDef status;

    if (snapshot == NULL || companion_u5_pair_uart_reserved()) {
        return false;
    }
    ensure_u5_runtime_telemetry_irq();
    length = companion_u5_runtime_telemetry_format(snapshot, (char *)g_u5_telemetry_line,
                                                   sizeof(g_u5_telemetry_line));
    if (length == 0U) {
        companion_u5_runtime_telemetry_tx_record_start(&g_u5_telemetry_tx, false);
        companion_u5_runtime_telemetry_tx_abort(&g_u5_telemetry_tx);
        g_u5_telemetry_tx_busy = false;
        return false;
    }
    status = HAL_UART_Transmit_IT(&huart1, g_u5_telemetry_line, (uint16_t)length);
    companion_u5_runtime_telemetry_tx_record_start(&g_u5_telemetry_tx, status == HAL_OK);
    if (status != HAL_OK) {
        companion_u5_runtime_telemetry_tx_abort(&g_u5_telemetry_tx);
        g_u5_telemetry_tx_busy = false;
        return false;
    }
    g_u5_telemetry_tx_busy = true;
    return true;
}

/* Completion is signalled from the UART ISR by clearing the state-machine
 * busy flag. Formatting and starting the coalesced snapshot happen here in
 * task context, so the ISR never scans JSON or touches the LVGL owner. */
static void service_u5_runtime_telemetry_tx(void) {
    companion_u5_runtime_telemetry_snapshot_t pending;

    /* A busy transfer must also recover a lost IRQ enable; otherwise it can
     * never reach the completion callback or release the UART buffer. */
    ensure_u5_runtime_telemetry_irq();
    if (companion_u5_runtime_telemetry_tx_take_pending(&g_u5_telemetry_tx, &pending) &&
        !start_u5_runtime_telemetry_tx(&pending)) {
        companion_u5_runtime_telemetry_tx_abort(&g_u5_telemetry_tx);
    }
}

static void emit_u5_runtime_telemetry(uint32_t now_ms) {
    companion_u5_lvgl_render_attribution_snapshot_t render_attribution;
    companion_u5_runtime_telemetry_snapshot_t snapshot;
    companion_u5_runtime_telemetry_snapshot_t to_send;
    companion_u5_runtime_telemetry_tx_counters_t tx_counters;
    companion_u5_freertos_observability_t observability;

    initialize_pair_uart();
    if (companion_u5_pair_uart_reserved()) {
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
        static uint32_t next_observation_ms;
        if (!g_u5_freertos_scheduler_ready || (int32_t)(now_ms - next_observation_ms) >= 0) {
            /* Nonsecret maintenance diagnostics only; never consumed by a gate. */
            const uint32_t uart_flags =
                huart3.Instance == NULL
                    ? 0U
                    : ((__HAL_UART_GET_FLAG(&huart3, UART_FLAG_BUSY) != RESET) ? 1U : 0U) |
                          ((__HAL_UART_GET_FLAG(&huart3, UART_FLAG_RXNE) != RESET) ? 2U : 0U) |
                          ((__HAL_UART_GET_FLAG(&huart3, UART_FLAG_TC) != RESET) ? 4U : 0U) |
                          ((huart3.Instance->CR3 & USART_CR3_DMAR) != 0U ? 8U : 0U);
            const uint32_t link_flags =
                uart_flags |
                ((handle_GPDMA1_Channel1.Instance != NULL &&
                  (handle_GPDMA1_Channel1.Instance->CCR & DMA_CCR_EN) != 0U)
                     ? 16U
                     : 0U) |
                (g_s3_uart_adapter.cota_delivery_enabled ? 32U : 0U) |
                (g_s3_uart_adapter.cota_quarantined ? 64U : 0U) |
                (g_cota_runtime.entropy_failed ? 128U : 0U) |
                ((uint32_t)g_cota_runtime.owner.state << 8U) |
                ((uint32_t)handle_GPDMA1_Channel1.State << 12U) |
                ((uint32_t)atomic_load_explicit(&g_cota_snapshot_target.last_failure_diagnostic,
                                                memory_order_acquire)
                 << 24U);
            companion_u5_pair_uart_observe(
                now_ms, g_u5_boot_stage, cota_pair_gate_flags(), link_flags,
                (uint32_t)atomic_load(&g_s3_uart_adapter.rx_activity_sequence),
                (uint32_t)atomic_load(&g_s3_uart_adapter.rx_discontinuity_sequence),
                (uint32_t)atomic_load(&g_cota_runtime.owner.complete_frame_count),
                (uint32_t)atomic_load(&g_cota_runtime.owner.hello_accepted_count),
                (uint32_t)atomic_load(&g_cota_runtime.tx_start_success_count),
                (uint32_t)atomic_load(&g_cota_runtime.tx_start_failure_count),
                (uint32_t)atomic_load(&g_cota_runtime.tx_complete_count),
                (uint32_t)atomic_load(&g_cota_runtime.tx_fault_count),
                (uint32_t)atomic_load(&g_cota_runtime.last_admit_rejection),
                g_u5_freertos_scheduler_ready);
            next_observation_ms = now_ms + 500U;
        }
#endif
        return;
    }
    service_u5_runtime_telemetry_tx();
    if ((int32_t)(now_ms - g_u5_telemetry_next_ms) < 0) {
        return;
    }
    (void)companion_u5_freertos_runtime_get_observability(&g_u5_freertos, &observability);
    companion_u5_runtime_telemetry_tx_get_counters(&g_u5_telemetry_tx, &tx_counters);
    companion_u5_lvgl_render_attribution_snapshot(&g_u5_lvgl_view.render_attribution,
                                                  &render_attribution);
    snapshot = (companion_u5_runtime_telemetry_snapshot_t){
        .timestamp_ms = now_ms,
        .boot_stage = g_u5_boot_stage,
        .scheduler_ready = g_u5_freertos_scheduler_ready,
        .runtime_task_cycles = g_u5_runtime_task_cycles,
        .ui_task_cycles = g_u5_ui_task_cycles,
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
        .usb_recovery_state = g_cota_snapshot_target.usb_recovery_status,
        .usb_recovery_counter = g_cota_snapshot_target.measurement.security_counter,
        .usb_recovery_floor = g_cota_snapshot_target.usb_recovery_floor,
#endif
        .telemetry_tx_start_attempts = tx_counters.start_attempts,
        .telemetry_tx_start_failures = tx_counters.start_failures,
        .telemetry_tx_completions = tx_counters.completions,
        .telemetry_tx_hal_errors = tx_counters.hal_errors,
        .runtime_stack_min_free_words = observability.runtime_stack_min_free_words,
        .ui_stack_min_free_words = observability.ui_stack_min_free_words,
        .persistence_stack_min_free_words = observability.persistence_stack_min_free_words,
        .runtime_deadline_misses = observability.runtime_deadline_misses,
        .ui_deadline_misses = observability.ui_deadline_misses,
        .ui_deadline_trace = {observability.ui_deadline_trace.start_tick,
                              observability.ui_deadline_trace.step_ticks,
                              observability.ui_deadline_trace.handler_ticks,
                              observability.ui_deadline_trace.dma_wait_ms,
                              observability.ui_deadline_trace.release_lateness_ticks,
                              observability.ui_deadline_trace.work_ticks,
                              observability.ui_deadline_trace.completed_tick},
        .runtime_work_ticks_last = observability.runtime_work_ticks_last,
        .runtime_work_ticks_max = observability.runtime_work_ticks_max,
        .ui_work_ticks_last = observability.ui_work_ticks_last,
        .ui_work_ticks_max = observability.ui_work_ticks_max,
        .runtime_release_lateness_ticks_last = observability.runtime_release_lateness_ticks_last,
        .runtime_release_lateness_ticks_max = observability.runtime_release_lateness_ticks_max,
        .ui_release_lateness_ticks_last = observability.ui_release_lateness_ticks_last,
        .ui_release_lateness_ticks_max = observability.ui_release_lateness_ticks_max,
        .runtime_work_overrun_ticks_last = observability.runtime_work_overrun_ticks_last,
        .runtime_work_overrun_ticks_max = observability.runtime_work_overrun_ticks_max,
        .ui_work_overrun_ticks_last = observability.ui_work_overrun_ticks_last,
        .ui_work_overrun_ticks_max = observability.ui_work_overrun_ticks_max,
        .lvgl_handler_ticks_last = observability.lvgl_handler_ticks_last,
        .lvgl_handler_ticks_max = observability.lvgl_handler_ticks_max,
        .sensor_acquisition_ticks_last = g_u5_sensor_acquisition_ticks_last,
        .sensor_acquisition_ticks_max = g_u5_sensor_acquisition_ticks_max,
        .ui_telemetry_ticks_last = g_u5_ui_telemetry_ticks_last,
        .ui_telemetry_ticks_max = g_u5_ui_telemetry_ticks_max,
        .runtime_target_step_ticks_last = g_u5_runtime_target_step_ticks_last,
        .runtime_target_step_ticks_max = g_u5_runtime_target_step_ticks_max,
        .runtime_motion_binding_ticks_last = g_u5_runtime_motion_binding_ticks_last,
        .runtime_motion_binding_ticks_max = g_u5_runtime_motion_binding_ticks_max,
        .runtime_pre_target_ticks_last = g_u5_runtime_pre_target_ticks_last,
        .runtime_pre_target_ticks_max = g_u5_runtime_pre_target_ticks_max,
        .runtime_peripheral_init_ticks_last = g_u5_runtime_peripheral_init_ticks_last,
        .runtime_peripheral_init_ticks_max = g_u5_runtime_peripheral_init_ticks_max,
        .runtime_recovery_service_ticks_last = g_u5_runtime_recovery_service_ticks_last,
        .runtime_recovery_service_ticks_max = g_u5_runtime_recovery_service_ticks_max,
        .runtime_tof_boot_ticks_last = g_u5_runtime_tof_boot_ticks_last,
        .runtime_tof_boot_ticks_max = g_u5_runtime_tof_boot_ticks_max,
        .runtime_pca9685_attach_ticks_last = g_u5_runtime_pca9685_attach_ticks_last,
        .runtime_pca9685_attach_ticks_max = g_u5_runtime_pca9685_attach_ticks_max,
        .runtime_power_adc_init_ticks_last = g_u5_runtime_power_adc_init_ticks_last,
        .runtime_power_adc_init_ticks_max = g_u5_runtime_power_adc_init_ticks_max,
        .runtime_storage_init_ticks_last = g_u5_runtime_storage_init_ticks_last,
        .runtime_storage_init_ticks_max = g_u5_runtime_storage_init_ticks_max,
        .watchdog_started =
            companion_u5_task_watchdog_target_started(&g_u5_task_watchdog_target) ? 1U : 0U,
        .watchdog_refreshes = g_u5_task_watchdog_target.refreshes,
        .watchdog_starvations = observability.watchdog_starvations,
        .watchdog_initialization_failures = g_u5_task_watchdog_target.initialization_failures,
        .watchdog_target_state = (uint32_t)g_u5_task_watchdog_target.state,
        .watchdog_configuration_polls = g_u5_task_watchdog_target.configuration_polls,
        .watchdog_failure_state = (uint32_t)g_u5_task_watchdog_target.failure_state,
        .lvgl_handler_entries = g_u5_lvgl_handler_entries,
        .lvgl_handler_exits = g_u5_lvgl_handler_exits,
        .touch_samples = g_u5_touch_samples,
        .touch_read_current = g_u5_touch_read_current,
        .touch_read_failed = g_u5_touch_read_failed,
        .touch_transport_failures = g_u5_touch_transport_failures,
        .touch_semantic_rejections = g_u5_touch_semantic_rejections,
        .touch_irq_callbacks = g_u5_touch_irq_callbacks,
        .touch_samples_irq = g_u5_touch_samples_irq,
        .touch_samples_gesture = g_u5_touch_samples_gesture,
        .touch_samples_idle_probe = g_u5_touch_samples_idle_probe,
        .touch_lock_timeouts = g_u5_touch_lock_timeouts,
        .touch_hal_timeouts = g_u5_touch_hal_timeouts,
        .touch_hal_nacks = g_u5_touch_hal_nacks,
        .touch_hal_bus_errors = g_u5_touch_hal_bus_errors,
        .touch_hal_arbitration_lost = g_u5_touch_hal_arbitration_lost,
        .touch_hal_overruns = g_u5_touch_hal_overruns,
        .touch_hal_other_errors = g_u5_touch_hal_other_errors,
        .touch_last_hal_error = g_u5_touch_last_hal_error,
        .touch_recovery_suppressions = g_u5_touch_recovery_suppressions,
        .touch_recovery_requests = g_u5_touch_recovery_requests,
        .touch_recovery_completions = g_u5_touch_recovery_completions,
        .touch_recovery_active = local_touch_recovery_active() ? 1U : 0U,
        .touch_recovery_state = (uint32_t)g_touch_recovery.state,
        .touch_recovery_bus_owned = 0U,
        .touch_raw_pressed = g_u5_touch_raw_pressed,
        .touch_raw_x = g_u5_touch_raw_x,
        .touch_raw_y = g_u5_touch_raw_y,
        .touch_logical_pressed = g_u5_touch_logical_pressed,
        .touch_logical_x = g_u5_touch_logical_x,
        .touch_logical_y = g_u5_touch_logical_y,
        .touch_gesture_active = g_u5_touch_gesture_active,
        .i2c1_first_timeout_source = g_i2c1_first_timeout_source,
        .i2c1_first_timeout_elapsed_ms = g_i2c1_first_timeout_elapsed_ms,
        .i2c1_first_timeout_scl_high = g_i2c1_first_timeout_scl_high,
        .i2c1_first_timeout_sda_high = g_i2c1_first_timeout_sda_high,
        .i2c1_first_timeout_isr = g_i2c1_first_timeout_isr,
        .i2c1_error = hi2c1.ErrorCode,
        .i2c1_state = (uint32_t)hi2c1.State,
        .i2c2_error = hi2c2.ErrorCode,
        .i2c2_state = (uint32_t)hi2c2.State,
        .touch_gesture_events_generated = g_u5_touch_gesture_events_generated,
        .touch_gesture_events_queued = g_u5_touch_gesture_events_queued,
        .touch_gesture_events_coalesced = g_u5_touch_gesture_events_coalesced,
        .touch_view_events = g_u5_touch_view_events,
        .touch_events_accepted = g_u5_touch_events_accepted,
        .touch_events_rejected = g_u5_touch_events_rejected,
        .lcd_init_complete = g_u5_lcd_init_complete,
        .lcd_backlight_enabled = g_u5_lcd_backlight_enabled,
        .lcd_dma_errors = g_u5_lcd_dma_error_count,
        .lcd_spi_error = g_u5_lcd_spi_error,
        .lcd_flush_started = g_u5_lcd_flush_started,
        .lcd_flush_completed = g_u5_lcd_flush_completed,
        .lcd_flush_wait_ticks_last = g_u5_lcd_flush_wait_ticks_last,
        .lcd_flush_wait_ticks_max = g_u5_lcd_flush_wait_ticks_max,
        .lcd_flush_wait_ticks_accum_last = g_u5_lcd_flush_wait_ticks_accum_last,
        .lcd_flush_wait_ticks_accum_max = g_u5_lcd_flush_wait_ticks_accum_max,
        .lcd_flush_wait_ticks_accum_current = g_u5_lcd_flush_wait_ticks_accum_current,
        .ui_current_page = render_attribution.current_page,
        .ui_current_menu_item = render_attribution.current_menu_item,
        .ui_last_dirty_mask = render_attribution.last_dirty_mask,
        .ui_view_update_calls = render_attribution.view_update_calls,
        .ui_view_updates_applied = render_attribution.view_updates_applied,
        .ui_view_updates_unchanged = render_attribution.view_updates_unchanged,
        .ui_detail_content_updates = render_attribution.detail_content_updates,
        .ui_animation_updates = render_attribution.animation_updates,
        .lcd_unattributed_flushes = render_attribution.unattributed_flushes,
        .ui_fault = g_u5_ui_task_fault,
        .runtime_fault = g_u5_runtime_task_fault,
        .runtime_failure_stage = g_u5_runtime_failure_stage,
        .s3_heartbeat_present = g_u5_s3_heartbeat_present,
        .s3_heartbeat_verified = g_u5_s3_heartbeat_verified,
        .s3_heartbeat_sequence = g_u5_s3_heartbeat_sequence,
        .s3_heartbeat_received_at_ms = g_u5_s3_heartbeat_received_at_ms,
        .dht22_available = g_dht22_available ? 1U : 0U,
        .dht22_valid = g_u5_dht22_valid,
        .dht22_temperature_centi_c = g_u5_dht22_temperature_centi_c,
        .dht22_humidity_centipercent = g_u5_dht22_humidity_centipercent,
        .dht22_last_result = (uint32_t)g_dht22_target_backend.last_result,
        .dht22_last_decoder_result = (uint32_t)g_dht22_target_backend.last_decoder_result,
        .dht22_read_attempts = g_dht22_target_backend.read_attempts,
        .dht22_valid_samples = g_dht22_target_backend.valid_samples,
        .dht22_response_timeouts = g_dht22_target_backend.response_timeouts,
        .dht22_bit_timeouts = g_dht22_target_backend.bit_timeouts,
        .dht22_bit_rise_timeouts = g_dht22_target_backend.bit_rise_timeouts,
        .dht22_bit_fall_timeouts = g_dht22_target_backend.bit_fall_timeouts,
        .dht22_decode_rejections = g_dht22_target_backend.decode_rejections,
        .vl53l1x_available = g_vl53l1x_available ? 1U : 0U,
        .vl53l1x_valid = g_u5_vl53l1x_valid,
        .vl53l1x_distance_mm = g_u5_vl53l1x_distance_mm,
        .vl53l1x_last_range_status =
            g_vl53l1x_available ? g_vl53l1x_target_backend.last_range_status : 0xFFU,
        .vl53l1x_poll_successes = g_u5_vl53l1x_poll_successes,
        .vl53l1x_poll_failures = g_u5_vl53l1x_poll_failures,
        .vl53l1x_last_data_ready =
            g_vl53l1x_available ? g_vl53l1x_target_backend.last_data_ready : 0xFFU,
        .vl53l1x_backend_state = (uint32_t)g_vl53l1x_target_backend.state,
        .vl53l1x_fault_reason = (uint32_t)g_vl53l1x_target_backend.last_fault_reason,
        .vl53l1x_last_adapter_result = (uint32_t)g_vl53l1x_target_backend.last_adapter_result,
        .vl53l1x_fault_latched_ms = g_vl53l1x_target_backend.fault_latched_ms,
        .vl53l1x_recovery_attempts = (uint32_t)g_vl53l1x_target_backend.recovery_attempts,
        .vl53l1x_model_id = (uint32_t)g_vl53l1x_target_backend.model_id,
        .vl53l1x_last_failed_model_id = (uint32_t)g_vl53l1x_target_backend.last_failed_model_id,
        .vl53l1x_failure_operation = (uint32_t)g_vl53l1x_target_backend.last_failure_operation,
        .vl53l1x_hal_failure_status = companion_u5_vl53l1x_hal_failure_status(),
        .vl53l1x_hal_failure_error = companion_u5_vl53l1x_hal_failure_error(),
        .mpu6050_available = g_mpu6050_available ? 1U : 0U,
        .mpu6050_valid = g_u5_mpu6050_valid,
        .mpu6050_stable = g_u5_mpu6050_stable,
        .mpu6050_init_stage = (uint32_t)g_mpu6050_target_backend.init_stage,
        .mpu6050_last_identity = (uint32_t)g_mpu6050_target_backend.last_identity,
        .mpu6050_last_result = g_u5_mpu6050_last_result,
        .mpu6050_recovery_suppressions = g_u5_mpu6050_recovery_suppressions,
        .mpu6050_direct_read_failures = g_u5_mpu6050_direct_read_failures,
        .esp12f_uart_rx_armed = g_esp12f_uart_rx_armed ? 1U : 0U,
        .esp12f_uart_fault = g_esp12f_uart_fault ? 1U : 0U,
        .movement_fault = g_u5_movement_fault,
        .fault_persistence_attempts = g_u5_fault_persistence_attempts,
        .fault_persistence_failures = g_u5_fault_persistence_failures,
        .fault_persistence_ticks_last = g_u5_fault_persistence_ticks_last,
        .fault_persistence_ticks_max = g_u5_fault_persistence_ticks_max,
        .fault_persistence_ui_cycles_last = g_u5_fault_persistence_ui_cycles_last,
        .fault_persistence_ui_cycles_max = g_u5_fault_persistence_ui_cycles_max,
        .source_valid_mask = g_u5_source_valid_mask,
    };
    for (uint32_t source = 0U; source < COMPANION_U5_RUNTIME_SOURCE_COUNT; ++source) {
        snapshot.source_failures[source] = g_u5_source_failures[source];
        snapshot.source_age_ms[source] = g_u5_source_age_ms[source];
    }
    for (uint32_t page = 0U; page < COMPANION_U5_RUNTIME_UI_PAGE_COUNT; ++page)
        snapshot.lcd_flushes_by_page[page] = render_attribution.flushes_by_page[page];
    for (uint32_t dirty = 0U; dirty < COMPANION_U5_RUNTIME_UI_DIRTY_COUNT; ++dirty) {
        snapshot.ui_dirty_events[dirty] = render_attribution.dirty_events[dirty];
        snapshot.lcd_flushes_by_dirty[dirty] = render_attribution.flushes_by_dirty[dirty];
    }
#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING == 1
    if (atomic_load_explicit(&g_cota_commission_observation_ready, memory_order_acquire)) {
        snapshot.commissioning = g_cota_commission_observation;
    }
#endif
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
    if (g_cota_snapshot_target.measurement.state == COMPANION_U5_COTA_MEASURE_READY)
        memcpy(snapshot.usb_recovery_sha256, g_cota_snapshot_target.measurement.digest,
               sizeof(snapshot.usb_recovery_sha256));
#endif
    if (!companion_u5_runtime_telemetry_tx_offer(&g_u5_telemetry_tx, &snapshot, &to_send)) {
        /* A transfer already owns the UART buffer. The state machine retained
         * this newest snapshot and the next UI cadence will service it after
         * the terminal callback. */
        g_u5_telemetry_next_ms = now_ms + 1000U;
        return;
    }
    if (!start_u5_runtime_telemetry_tx(&to_send)) {
        return;
    }
    g_u5_telemetry_next_ms = now_ms + 1000U;
}

/* Startup checkpoints may share the same HAL tick.  Bypass the normal 1 Hz
 * rate limit for those
 * explicit diagnostics, then restore the scheduler's
 * next periodic deadline so boot tracing
 * cannot change runtime cadence. */
static void emit_u5_runtime_telemetry_checkpoint(uint32_t now_ms) {
    const uint32_t next_ms = g_u5_telemetry_next_ms;
    g_u5_telemetry_next_ms = 0U;
    emit_u5_runtime_telemetry(now_ms);
    g_u5_telemetry_next_ms = next_ms;
}

#define COMPANION_U5_S3_UART_RX_BUDGET_BYTES (32U)
#define COMPANION_U5_ESP12F_UART_RX_BUDGET_BYTES (48U)
#define COMPANION_U5_ESP12F_UART_TX_TIMEOUT_MS (10U)
#define COMPANION_U5_VL53L1X_CLEAR_DISTANCE_MM (300U)
#define COMPANION_U5_ESP12F_RX_RING_CAPACITY (128U)
#define COMPANION_U5_TOUCH_SAMPLE_PERIOD_MS (10U)
#define COMPANION_U5_TOUCH_RETRY_MAX_MS (160U)
#define COMPANION_U5_MPU6050_I2C_TIMEOUT_MS (10U)
#define COMPANION_U5_TOUCH_I2C_MUTEX_WAIT_MS (12U)
/* PB5 EXTI is an optimization, not a liveness dependency.  Bound fallback
 * discovery to 50 ms when the controller does not deliver that edge. */
#define COMPANION_U5_TOUCH_IDLE_PROBE_MS (50U)
#define COMPANION_U5_TOUCH_IDLE_CONFIRM_SAMPLES (2U)
#define COMPANION_U5_TOUCH_IDLE_EDGE_GUARD (1U)
#define COMPANION_U5_TOUCH_IDLE_COHERENCE_DELTA (80U)

static uint8_t g_esp12f_rx_ring[COMPANION_U5_ESP12F_RX_RING_CAPACITY];
static volatile uint16_t g_esp12f_rx_write_index;
static volatile uint16_t g_esp12f_rx_read_index;
static volatile uint32_t g_esp12f_rx_overrun_count;
static uint32_t g_esp12f_next_status_query_ms;
enum { COMPANION_U5_ESP12F_STATUS_QUERY_PERIOD_MS = 5000U };
static volatile companion_u5_lvgl_touch_event_t g_pending_gesture_event;

static void enable_cycle_counter(void) {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* HAL owns SysTick until the static FreeRTOS tasks are ready. Afterwards the
 * FreeRTOS port owns
 * SysTick, so select its monotonic tick for HAL timeouts.
 * DWT->CYCCNT is deliberately not used
 * here: it is only 32 bits and wraps in
 * about 27 seconds at the configured 160 MHz core clock.
 */
uint32_t HAL_GetTick(void) {
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    if (g_u5_freertos_scheduler_ready != 0U) {
        return (uint32_t)((uint64_t)xTaskGetTickCount() * (uint64_t)portTICK_PERIOD_MS);
    }
#endif
    return uwTick;
}

/* Peripheral discovery runs before FreeRTOS starts and therefore cannot use
 * HAL_Delay: the
 * scheduler-owned SysTick handler does not advance HAL's tick
 * in that window. Keep startup
 * delays bounded and independent of SysTick. */
static void pre_scheduler_delay_ms(uint32_t delay_ms) {
    const uint32_t cycles_per_ms = SystemCoreClock / 1000U;
    const uint32_t start = DWT->CYCCNT;
    const uint32_t start_tick = HAL_GetTick();
    const uint64_t cycles = (uint64_t)cycles_per_ms * delay_ms;
    const uint32_t max_polls =
        delay_ms > (UINT32_MAX - 1000U) / 100000U ? UINT32_MAX : delay_ms * 100000U + 1000U;
    uint32_t polls = 0U;

    if (delay_ms == 0U || cycles_per_ms == 0U) {
        return;
    }
    while ((uint64_t)(uint32_t)(DWT->CYCCNT - start) < cycles &&
           (uint32_t)(HAL_GetTick() - start_tick) < delay_ms && polls++ < max_polls) {
    }
}

static bool local_touch_recovery_active(void) {
    bool active;

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
    active = companion_u5_touch_recovery_active(&g_touch_recovery);
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
    return active;
}

static bool local_i2c1_recovery_active(void) {
    bool active;

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
    active = companion_u5_i2c1_recovery_active(&g_i2c1_recovery);
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
    return active;
}

static bool request_local_touch_recovery(void) {
    bool accepted;

    if (local_i2c1_recovery_active()) {
        return false;
    }
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
    accepted = companion_u5_touch_recovery_request(&g_touch_recovery);
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
    if (accepted && g_u5_touch_recovery_requests != UINT32_MAX) {
        ++g_u5_touch_recovery_requests;
    }
    return accepted;
}

static companion_u5_lvgl_request_result_t
service_local_lvgl_request(void *context, companion_u5_lvgl_request_t request) {
    (void)context;
    if (request <= COMPANION_U5_LVGL_REQUEST_NONE || request >= COMPANION_U5_LVGL_REQUEST_COUNT) {
        return COMPANION_U5_LVGL_REQUEST_RESULT_FAILED;
    }
    /* No target service owns these requests yet; never substitute an
     * unrelated peripheral recovery operation for the UI's system request. */
    return COMPANION_U5_LVGL_REQUEST_RESULT_UNAVAILABLE;
}

static companion_u5_touch_recovery_action_t step_local_touch_recovery(uint32_t now_ms) {
    companion_u5_touch_recovery_action_t action;

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
    action = companion_u5_touch_recovery_step(&g_touch_recovery, now_ms);
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
    return action;
}

static void service_local_touch_recovery(uint32_t now_ms) {
    companion_u5_touch_recovery_action_t action;

    if (!local_touch_recovery_active()) {
        return;
    }
    action = step_local_touch_recovery(now_ms);
    if (action == COMPANION_U5_TOUCH_RECOVERY_ACTION_ASSERT_RESET) {
        HAL_GPIO_WritePin(TP_RST_GPIO_Port, TP_RST_Pin, GPIO_PIN_RESET);
    } else if (action == COMPANION_U5_TOUCH_RECOVERY_ACTION_RELEASE_RESET) {
        HAL_GPIO_WritePin(TP_RST_GPIO_Port, TP_RST_Pin, GPIO_PIN_SET);
    }
    if (action == COMPANION_U5_TOUCH_RECOVERY_ACTION_COMPLETE) {
        if (g_u5_touch_recovery_completions != UINT32_MAX) {
            ++g_u5_touch_recovery_completions;
        }
    }
}

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void SystemPower_Config(void);
/* USER CODE BEGIN PFP */
static bool start_s3_uart_dma(void);
static void service_s3_uart_dma(uint32_t now_ms);
static bool read_local_authorization(void);
static bool start_cota_tx(void *context, const uint8_t *wire, size_t length);
static companion_cota_rng_result_t read_cota_rng_word(void *context, uint32_t *word);
static void initialize_cota_admission_target(void);
static bool cota_usb_motion_inhibited(void) {
    return g_u5_motion_binding.initialized && !g_u5_motion_binding.authorized &&
           !g_u5_motion_binding.active && g_u5_servo_output_safety.write_output_enable != NULL &&
           !g_u5_servo_output_safety.enabled && !g_u5_servo_output_safety.fault_latched;
}

static bool read_cota_health_facts(void *context, uint32_t now_ms,
                                   companion_u5_cota_health_facts_t *facts);
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
static bool cota_install_stable_power(void *context);
static bool cota_install_safety_ok(void *context);
static bool cota_trust_effect_allowed(void *context, uint32_t now_ms);
#endif

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static bool queue_u5_output(void *context, const companion_u5_target_output_t *output) {
    uint8_t
        link_frame[COMPANION_UART_DECISION_FRAME_SIZE + COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE +
                   COMPANION_UART_U5_TELEMETRY_FRAME_SIZE + COMPANION_UART_OWNER_RESULT_FRAME_SIZE];
    size_t link_length = 0U;
    uint32_t next_telemetry_sequence = g_u5_uplink_telemetry_sequence;
    bool telemetry_appended = false;

    (void)context;
    if (output == NULL) {
        return false;
    }
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
    g_u5_pending_output = *output;
    g_u5_output_pending = true;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
    /* A link failure must not discard an already-arbitrated U5 decision or
     * fault the safety/UI task. The S3 side recovers from timeout and keeps
     * the U5-S3 link health separate from physical decision authority. */
    /* Batch the two complete legacy frames in one asynchronous slot. At most
     * one slot per control period avoids queue growth under continuous output. */
    if (output->intent_present &&
        output->intent_decision_length == COMPANION_UART_DECISION_FRAME_SIZE) {
        memcpy(link_frame, output->intent_decision, output->intent_decision_length);
        link_length = output->intent_decision_length;
    }
    if (output->affect_context_present) {
        link_length += companion_uart_encode_affect_context(
            &output->affect_context, link_frame + link_length, sizeof(link_frame) - link_length);
    }
    {
        const uint32_t now_ms = HAL_GetTick();
        const bool telemetry_due = g_u5_uplink_telemetry_next_ms == 0U ||
                                   (int32_t)(now_ms - g_u5_uplink_telemetry_next_ms) >= 0;
        const bool cota_idle = companion_cota_runtime_application_available(&g_cota_runtime) &&
                               !g_cota_runtime.tx_active && g_cota_runtime.tx_count == 0U &&
                               !companion_u5_pair_uart_busy();

        if (g_u5_uplink_telemetry_valid && telemetry_due && cota_idle &&
            sizeof(link_frame) - link_length >= COMPANION_UART_U5_TELEMETRY_FRAME_SIZE) {
            companion_uart_u5_telemetry_frame_t telemetry = g_u5_uplink_telemetry;
            next_telemetry_sequence = g_u5_uplink_telemetry_sequence == UINT32_MAX
                                          ? 1U
                                          : g_u5_uplink_telemetry_sequence + 1U;
            if (next_telemetry_sequence == 0U) {
                next_telemetry_sequence = 1U;
            }
            telemetry.sequence = next_telemetry_sequence;
            const size_t telemetry_length = companion_uart_encode_u5_telemetry(
                &telemetry, link_frame + link_length, sizeof(link_frame) - link_length);
            if (telemetry_length == COMPANION_UART_U5_TELEMETRY_FRAME_SIZE) {
                link_length += telemetry_length;
                telemetry_appended = true;
            }
        }
    }
    if (g_owner_result_pending) {
        link_length += companion_uart_encode_owner_result(&g_owner_result, link_frame + link_length,
                                                          sizeof(link_frame) - link_length);
    }
    if (link_length != 0U && !companion_u5_pair_uart_busy() &&
        companion_cota_runtime_queue(&g_cota_runtime, link_frame, link_length)) {
        g_owner_result_pending = false;
        if (telemetry_appended) {
            g_u5_uplink_telemetry_sequence = next_telemetry_sequence;
            g_u5_uplink_telemetry_next_ms = HAL_GetTick() + 1000U;
        }
    }
    return true;
}

static bool read_cota_health_facts(void *context, uint32_t now_ms,
                                   companion_u5_cota_health_facts_t *facts) {
    companion_u5_freertos_observability_t observability;
    uint32_t peripheral_available_mask = 0U;
    uint32_t peripheral_healthy_mask;
    uint32_t admission_transaction = 0U;
    const u5_cota_session_owner_t *owner = &g_cota_runtime.owner;
    u5_cota_frame_t health_request;
    const bool current_health_request =
        owner->state == U5_COTA_OWNER_ACTIVE && owner->delivered &&
        owner->incoming.response_length == 0U &&
        u5_cota_session_owner_decode(owner, owner->incoming.request, owner->incoming.request_length,
                                     &health_request) &&
        health_request.operation == 9U && health_request.flags == 0U &&
        health_request.payload_length == 0U;
    const bool cota_transport_ready =
        g_cota_runtime.initialized && !g_cota_runtime.recovery &&
        owner->uart == &g_s3_uart_adapter && g_s3_uart_dma_started && !g_s3_uart_dma_fault &&
        !g_s3_uart_adapter.cota_quarantined && g_s3_uart_adapter.cota_delivery_enabled &&
        owner->generation ==
            (uint32_t)atomic_load_explicit(&g_s3_uart_adapter.rx_discontinuity_sequence,
                                           memory_order_acquire) &&
        !atomic_load_explicit(&g_cota_runtime.tx_fault, memory_order_acquire);
    const bool cota_link_ready = current_health_request && cota_transport_ready;

    (void)context;
    if (facts == NULL || now_ms == 0U ||
        !companion_u5_freertos_runtime_get_observability(&g_u5_freertos, &observability)) {
        return false;
    }
    if (g_dht22_available) {
        peripheral_available_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_DHT22;
    }
    if (g_vl53l1x_available) {
        peripheral_available_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_VL53L1X;
    }
    if (g_mpu6050_available) {
        peripheral_available_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_MPU6050;
    }
    if (g_u5_power_adc_target_ready) {
        peripheral_available_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_POWER_ADC;
    }
    if (g_s3_uart_dma_started) {
        peripheral_available_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_S3_UART;
    }
    if (g_esp12f_uart_rx_armed && g_esp12f_at_transport.state == COMPANION_ESP12F_AT_READY) {
        peripheral_available_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_ESP12F_UART;
    }
    peripheral_healthy_mask = g_u5_source_valid_mask &
                              ((UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_S3_UART) - UINT32_C(1));
    if (cota_link_ready) {
        peripheral_healthy_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_S3_UART;
    }
    if (g_esp12f_uart_rx_armed && !g_esp12f_uart_fault &&
        g_esp12f_at_transport.state == COMPANION_ESP12F_AT_READY) {
        peripheral_healthy_mask |= UINT32_C(1) << COMPANION_U5_SENSOR_SOURCE_ESP12F_UART;
    }
    if (g_cota_admission_target.journal.initialized) {
        const uint8_t *body = g_cota_admission_target.journal.body;
        admission_transaction = (uint32_t)body[4U] | ((uint32_t)body[5U] << 8U) |
                                ((uint32_t)body[6U] << 16U) | ((uint32_t)body[7U] << 24U);
    }
    *facts = (companion_u5_cota_health_facts_t){
        .observed_at_ms = now_ms,
        .admission_transaction = admission_transaction,
        .sensor_sample_at_ms = g_u5_sensor_acquisition.sampled_at_ms,
        .ui_service_at_ms = g_cota_ui_service_at_ms,
        .watchdog_service_at_ms = g_cota_watchdog_service_at_ms,
        .persistence_service_at_ms =
            atomic_load_explicit(&g_cota_persistence_service_at_ms, memory_order_acquire),
        .scheduler_ready = g_u5_freertos_scheduler_ready,
        .scheduler_deadline_misses = observability.runtime_deadline_misses,
        .ui_deadline_misses = observability.ui_deadline_misses,
        .runtime_fault = g_u5_runtime_task_fault,
        .watchdog_started = companion_u5_task_watchdog_target_started(&g_u5_task_watchdog_target),
        .watchdog_state = (uint32_t)g_u5_task_watchdog_target.state,
        .watchdog_failure_state = (uint32_t)g_u5_task_watchdog_target.failure_state,
        .watchdog_starvations = observability.watchdog_starvations,
        .link_present = current_health_request,
        .link_verified = cota_link_ready,
        .link_received_at_ms = current_health_request ? now_ms : 0U,
        .link_transport_ready = cota_transport_ready,
        .power_valid = g_u5_motion_power.valid,
        .power_nominal = g_u5_motion_power.state == COMPANION_U5_POWER_NOMINAL,
        .power_high_load_allowed = g_u5_motion_power.high_load_allowed,
        .power_sample_at_ms = g_u5_sensor_acquisition.sampled_at_ms,
        .motion_binding_ready = g_u5_motion_binding.initialized,
        .motion_active = g_u5_motion_binding.active,
        .motion_authorized = g_u5_motion_binding.authorized,
        .motion_output_inhibited = cota_usb_motion_inhibited(),
        .movement_fault = g_u5_movement_fault,
        .motion_sensor_valid = g_u5_motion_fault.sensor_valid,
        .motion_link_valid = g_u5_motion_fault.link_valid,
        .motion_power_valid = g_u5_motion_fault.power_valid,
        .ui_ready = g_u5_lcd_init_complete != 0U,
        .ui_fault = g_u5_ui_runtime_fault || g_u5_ui_task_fault,
        .lcd_init_complete = g_u5_lcd_init_complete,
        .lcd_backlight_enabled = g_u5_lcd_backlight_enabled,
        .lcd_dma_errors = g_u5_lcd_dma_error_count,
        .lcd_spi_error = g_u5_lcd_spi_error,
        .persistence_ready = g_u5_profile_journal.initialized && g_u5_fault_publisher.initialized &&
                             g_u5_fault_publisher.storage != NULL,
        .persistence_fault =
            atomic_load_explicit(&g_cota_persistence_fault_latched, memory_order_acquire) ||
            atomic_load_explicit(&g_u5_fault_storage_retry_pending, memory_order_acquire),
        .peripheral_available_mask = peripheral_available_mask,
        .peripheral_healthy_mask = peripheral_healthy_mask & peripheral_available_mask,
    };
    return true;
}

#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
static int cota_read_boot_swap_type(void *context) {
    (void)context;
    return boot_swap_type();
}
#endif

static void initialize_cota_admission_target(void) {
    (void)companion_u5_cota_deployment_target_init();
    (void)companion_u5_cota_peer_facts_init(&g_cota_peer_facts);
    (void)companion_cota_runtime_bind_peer_facts(&g_cota_runtime, &g_cota_peer_facts);
    const companion_u5_cota_admission_target_config_t config = {
        /* Bootstrap later from protected local trust and the exact measured
         * source pair. Missing protected records leave ADMIT unavailable. */
        .trust_storage = NULL,
        .rollback_storage = NULL,
        .admission_storage = NULL,
        .policy = NULL,
        .workspace = &g_cota_admission_workspace,
        .read_local_facts = companion_u5_cota_admission_target_read_local_facts,
        .local_context = &g_cota_admission_target,
        .read_peer_facts = NULL,
        .read_peer_facts_bound = companion_u5_cota_peer_facts_read_bound,
        .peer_context = &g_cota_peer_facts,
        .read_pretrial_baseline = companion_u5_cota_health_target_pretrial_baseline,
        .pretrial_baseline_context = &g_cota_health_target,
        .deadline_ms = U5_COTA_ADMIT_UART_DEADLINE_MS,
        .read_timeout_ms = 1000U,
    };
    g_cota_admission_target_attempted =
        companion_u5_cota_admission_target_init(&g_cota_admission_target, &config);
    if (g_cota_admission_target_attempted &&
        companion_u5_cota_admission_target_is_ready(&g_cota_admission_target)) {
        companion_cota_runtime_admit_config_t runtime_config;
        if (companion_u5_cota_admission_target_runtime_config(&g_cota_admission_target,
                                                              &runtime_config)) {
            (void)companion_cota_runtime_bind_admit(&g_cota_runtime, &runtime_config);
        }
    }
    if (g_cota_admission_target_attempted &&
        companion_u5_cota_snapshot_target_init(&g_cota_snapshot_target, &g_cota_admission_target,
                                               NULL, NULL, NULL, NULL)) {
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
        (void)companion_u5_cota_snapshot_target_bind_swap_type(&g_cota_snapshot_target,
                                                               cota_read_boot_swap_type, NULL);
        if (g_cota_runtime.install_bound && !companion_u5_cota_snapshot_target_bind_candidate(
                                                &g_cota_snapshot_target, &g_cota_runtime.install)) {
            g_u5_runtime_task_fault = 1U;
        }
#endif
        (void)companion_cota_runtime_bind_snapshot(
            &g_cota_runtime, companion_u5_cota_snapshot_target_read, &g_cota_snapshot_target);
        (void)companion_cota_runtime_bind_snapshot_error_class(
            &g_cota_runtime, companion_u5_cota_snapshot_target_peer_error_class);
        (void)companion_cota_runtime_bind_durable_state(
            &g_cota_runtime, companion_u5_cota_snapshot_target_read_durable_state,
            &g_cota_snapshot_target);
        g_cota_source_policy = (companion_u5_cota_source_policy_context_t){
            .admission = &g_cota_admission_target,
            .snapshot = &g_cota_snapshot_target,
        };
        if (!companion_cota_runtime_bind_source_policy(
                &g_cota_runtime, companion_u5_cota_source_policy_ready,
                companion_u5_cota_source_policy_prepare, &g_cota_source_policy)) {
            g_u5_runtime_task_fault = 1U;
        }
    }
    if (!companion_u5_cota_health_target_init(
            &g_cota_health_target,
            &(const companion_u5_cota_health_target_config_t){
                .read_facts = read_cota_health_facts,
                .read_snapshot = companion_u5_cota_snapshot_target_read,
                .context = NULL,
                .snapshot_context = &g_cota_snapshot_target,
                .maximum_age_ms = COMPANION_U5_COTA_HEALTH_TARGET_MAX_AGE_MS,
                .matched_link_peripheral_bit = UINT32_C(1)
                                               << COMPANION_U5_SENSOR_SOURCE_S3_UART}) ||
        !companion_cota_runtime_bind_health(&g_cota_runtime, companion_u5_cota_health_target_read,
                                            &g_cota_health_target)) {
        g_u5_runtime_task_fault = 1U;
    }
    if (g_cota_admission_target.journal.initialized &&
        g_cota_admission_target.journal.peripheral_baseline_valid) {
        const uint8_t *body = g_cota_admission_target.journal.body;
        const uint32_t transaction = (uint32_t)body[4U] | ((uint32_t)body[5U] << 8U) |
                                     ((uint32_t)body[6U] << 16U) | ((uint32_t)body[7U] << 24U);
        if (!companion_u5_cota_health_target_restore_baseline(
                &g_cota_health_target, transaction,
                g_cota_admission_target.journal.peripheral_baseline_mask)) {
            g_u5_runtime_task_fault = 1U;
        }
    }
    if (g_cota_admission_target_attempted && g_cota_snapshot_target.initialized &&
        g_cota_health_target.initialized) {
        const companion_u5_cota_decision_target_config_t decision_config = {
            .runtime = &g_cota_runtime,
            .storage = g_cota_admission_target.admission_storage,
            .read_local_snapshot = companion_u5_cota_snapshot_target_read,
            .local_snapshot_context = &g_cota_snapshot_target,
            .read_local_health = companion_u5_cota_health_target_read_with_matched_snapshot,
            .local_health_context = &g_cota_health_target,
            .read_binding = companion_u5_cota_deployment_target_read,
            .binding_context = NULL,
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
            .read_rollback_boot = companion_u5_cota_install_target_read_rollback_boot,
            .rollback_boot_context = &g_cota_install_target,
#endif
        };
        if (!companion_u5_cota_decision_target_init(&g_cota_decision_target, &decision_config)) {
            g_u5_runtime_task_fault = 1U;
        }
    }
}

#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
static bool cota_install_stable_power(void *context) {
    (void)context;
    if (COMPANION_COTA_USB_BOARD_ONLY) {
        /* USB delivery permission; deferred battery measurements stay invalid. */
        return g_u5_freertos_scheduler_ready && g_u5_runtime_task_fault == 0U &&
               cota_usb_motion_inhibited();
    }
    return g_u5_motion_power.valid && g_u5_motion_power.state == COMPANION_U5_POWER_NOMINAL &&
           g_u5_motion_power.high_load_allowed;
}

static bool cota_install_safety_ok(void *context) {
    (void)context;
    if (COMPANION_COTA_USB_BOARD_ONLY) {
        return cota_usb_motion_inhibited() && g_u5_runtime_task_fault == 0U;
    }
    return g_u5_motion_binding.initialized && !g_u5_motion_binding.active &&
           g_u5_movement_fault == 0U && g_u5_runtime_task_fault == 0U;
}

static bool cota_local_maintenance_allowed(void *context, uint32_t now_ms) {
    const companion_cota_runtime_t *runtime = &g_cota_runtime;
    (void)context;
    (void)now_ms;
    return cota_install_stable_power(NULL) && cota_install_safety_ok(NULL) &&
           runtime->install_bound && runtime->install.state == COMPANION_U5_COTA_INSTALL_IDLE &&
           !runtime->install_admission_bound && !runtime->install_reset_pending &&
           !runtime->rollback_restricted && !runtime->rollback_reset_pending &&
           !runtime->rollback_reset_attempted && !runtime->admit_read_pending &&
           runtime->admit.progress.state != U5_COTA_ADMIT_CHECKING &&
           runtime->owner.reader.state == U5_COTA_READER_IDLE && !runtime->owner.outgoing.pending &&
           runtime->owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE;
}
static bool cota_trust_effect_allowed(void *context, uint32_t now_ms) {
    return !companion_u5_pair_uart_busy() && cota_local_maintenance_allowed(context, now_ms);
}
#endif

#if COMPANION_U5_COTA_PAIR_PROVISION == 1
static uint32_t cota_pair_gate_flags(void) {
    const companion_cota_runtime_t *r = &g_cota_runtime;
    uint32_t flags = 0U;
#define COTA_OBSERVE_BIT(bit, predicate)                                                           \
    do {                                                                                           \
        if (predicate)                                                                             \
            flags |= UINT32_C(1) << (bit);                                                         \
    } while (0)
    COTA_OBSERVE_BIT(0U, g_u5_freertos_scheduler_ready);
    COTA_OBSERVE_BIT(1U, g_u5_runtime_task_fault == 0U);
    COTA_OBSERVE_BIT(2U, r->install_bound);
    COTA_OBSERVE_BIT(3U, r->install.state == COMPANION_U5_COTA_INSTALL_IDLE);
    COTA_OBSERVE_BIT(4U, !r->install_admission_bound && !r->install_reset_pending);
    COTA_OBSERVE_BIT(5U, !r->rollback_restricted && !r->rollback_reset_pending &&
                             !r->rollback_reset_attempted);
    COTA_OBSERVE_BIT(6U,
                     !r->admit_read_pending && r->admit.progress.state != U5_COTA_ADMIT_CHECKING);
    COTA_OBSERVE_BIT(7U, r->owner.reader.state == U5_COTA_READER_IDLE);
    COTA_OBSERVE_BIT(8U, !r->owner.outgoing.pending);
    COTA_OBSERVE_BIT(9U, r->owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE);
    COTA_OBSERVE_BIT(10U,
                     companion_u5_pair_uart_generation() != 0U &&
                         atomic_load_explicit(&g_pair_runtime_quiesced, memory_order_acquire) ==
                             companion_u5_pair_uart_generation());
    COTA_OBSERVE_BIT(
        11U, !atomic_load_explicit(&g_cota_persistence_fault_latched, memory_order_acquire));
    COTA_OBSERVE_BIT(12U,
                     !companion_u5_runtime_fault_publisher_storage_dirty(&g_u5_fault_publisher));
    COTA_OBSERVE_BIT(13U, huart3.gState == HAL_UART_STATE_READY);
    COTA_OBSERVE_BIT(14U, !r->tx_active && r->tx_count == 0U);
    COTA_OBSERVE_BIT(15U, cota_usb_motion_inhibited());
    COTA_OBSERVE_BIT(16U, COMPANION_COTA_USB_BOARD_ONLY);
    COTA_OBSERVE_BIT(17U, g_cota_rng_ready);
    COTA_OBSERVE_BIT(18U, r->initialized);
    COTA_OBSERVE_BIT(19U, !r->recovery);
#undef COTA_OBSERVE_BIT
    /* Upper bits are nonsecret dispatch diagnostics, never safety authority. */
    return flags | ((r->trust_observation & 0xfffU) << 20U);
}
static bool cota_pair_local_ready(void *context) {
    (void)context;
    return COMPANION_COTA_USB_BOARD_ONLY && companion_u5_pair_uart_generation() != 0U &&
           atomic_load_explicit(&g_pair_runtime_quiesced, memory_order_acquire) ==
               companion_u5_pair_uart_generation() &&
           !atomic_load_explicit(&g_cota_persistence_fault_latched, memory_order_acquire) &&
           !companion_u5_runtime_fault_publisher_storage_dirty(&g_u5_fault_publisher) &&
           huart3.gState == HAL_UART_STATE_READY && !g_cota_runtime.tx_active &&
           g_cota_runtime.tx_count == 0U && cota_local_maintenance_allowed(NULL, HAL_GetTick());
}
static int cota_pair_random(void *context, uint8_t *output, size_t bytes) {
    (void)context;
    if (output == NULL || bytes > 128U || !cota_pair_local_ready(NULL))
        return 0;
    size_t used = 0U;
    /* Existing initialized RNG, single owner while runtime is quiesced. Bound
     * register probes; never block the runtime/UI tasks for entropy recovery. */
    for (unsigned attempts = 0U; used < bytes && attempts < 1024U; ++attempts) {
        uint32_t word;
        const companion_cota_rng_result_t result = read_cota_rng_word(NULL, &word);
        if (result == COMPANION_COTA_RNG_FAILED)
            return 0;
        if (result != COMPANION_COTA_RNG_WORD)
            continue;
        for (unsigned i = 0U; i < 4U && used < bytes; ++i)
            output[used++] = (uint8_t)(word >> (8U * i));
    }
    return used == bytes && cota_pair_local_ready(NULL);
}
#endif
static void initialize_pair_uart(void) {
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
    static bool attempted;
    if (!attempted) {
        attempted = true;
        (void)companion_u5_pair_uart_init(cota_pair_local_ready, cota_pair_random, NULL);
    }
#endif
}

static bool run_u5_runtime_task(void *context, uint32_t now_ms) {
    companion_uart_frame_t accepted_intent;
    companion_uart_movement_frame_t accepted_movement;
    (void)context;
    g_u5_runtime_task_cycles++;
    const uint32_t pre_target_started_tick = HAL_GetTick();
    const uint32_t recovery_started_tick = HAL_GetTick();
    service_local_touch_recovery(now_ms);
    service_local_i2c1_recovery(now_ms);
    record_target_stage_ticks(&g_u5_runtime_recovery_service_ticks_last,
                              &g_u5_runtime_recovery_service_ticks_max, recovery_started_tick,
                              HAL_GetTick());
    const uint32_t peripheral_init_started_tick = HAL_GetTick();
    /* Boot the connected ToF before probing optional devices on shared I2C2.
     * This keeps an absent actuator controller from contaminating the sensor's
     * identity/configuration transaction. The USB desktop profile services
     * ToF in the low-priority task instead, with PCA9685 still disabled. */
    if (!COMPANION_COTA_USB_BOARD_ONLY && !g_u5_vl53l1x_boot_attempted) {
        g_u5_vl53l1x_boot_attempted = true;
        const uint32_t started_tick = HAL_GetTick();
        g_vl53l1x_available = companion_u5_vl53l1x_target_boot(&g_vl53l1x_target_backend, now_ms);
        record_target_stage_ticks(&g_u5_runtime_tof_boot_ticks_last,
                                  &g_u5_runtime_tof_boot_ticks_max, started_tick, HAL_GetTick());
    }
    /* PCA9685 is deliberately absent until the servo subsystem is installed.
     * Probe it once after the scheduler supplies a live HAL timeout. Failure
     * remains fail-closed: OE stays high and the adapter latches its fault. */
    if (!COMPANION_COTA_USB_BOARD_ONLY && !g_u5_pca9685_attach_attempted) {
        g_u5_pca9685_attach_attempted = true;
        const uint32_t started_tick = HAL_GetTick();
        (void)companion_u5_quadruped_runtime_attach_pca9685_hardware(
            &g_u5_quadruped_runtime, companion_u5_pca9685_hal_write, companion_u5_pca9685_hal_read,
            companion_u5_pca9685_hal_delay_us, NULL);
        record_target_stage_ticks(&g_u5_runtime_pca9685_attach_ticks_last,
                                  &g_u5_runtime_pca9685_attach_ticks_max, started_tick,
                                  HAL_GetTick());
    }
    if (!COMPANION_COTA_USB_BOARD_ONLY && !g_u5_power_adc_init_attempted) {
        g_u5_power_adc_init_attempted = true;
        const uint32_t started_tick = HAL_GetTick();
        g_u5_power_adc_target_ready =
            MX_ADC1_Init() &&
            companion_u5_power_adc_target_init(
                &g_u5_power_adc_target, companion_u5_power_adc_hal_read_raw, NULL,
                &(const companion_u5_power_adc_target_config_t){.adc_full_scale = 16383U,
                                                                .adc_reference_mv = 3300U,
                                                                .voltage_divider_numerator = 2U,
                                                                .voltage_divider_denominator = 1U,
                                                                .current_zero_raw = 0U,
                                                                .current_ma_per_mv = 1U,
                                                                .maximum_sample_age_ms = 250U});
        record_target_stage_ticks(&g_u5_runtime_power_adc_init_ticks_last,
                                  &g_u5_runtime_power_adc_init_ticks_max, started_tick,
                                  HAL_GetTick());
    }
    /* Do not probe an optional external flash device on the pre-LVGL boot
     * path.  A missing
     * W25Q128 must not hold the MCU before the display and
     * diagnostics are alive; the
     * bounded target call is isolated to the
     * runtime task and attempted only once. */
    if (!g_u5_storage_init_attempted) {
        g_u5_storage_init_attempted = true;
        const uint32_t started_tick = HAL_GetTick();
        if (companion_u5_w25q128_target_backend_init(&g_u5_w25q128)) {
            (void)companion_u5_fault_log_storage_restore(
                companion_u5_w25q128_target_backend_storage(&g_u5_w25q128), &g_u5_fault_log);
            (void)companion_u5_runtime_fault_publisher_bind_storage(
                &g_u5_fault_publisher, companion_u5_w25q128_target_backend_storage(&g_u5_w25q128));
            (void)companion_u5_runtime_fault_publish_reset(
                &g_u5_fault_publisher, companion_u5_target_reset_reason_read(), now_ms);
        } else {
            g_u5_runtime_task_fault = 1U;
            g_u5_runtime_failure_stage = 5U;
        }
        record_target_stage_ticks(&g_u5_runtime_storage_init_ticks_last,
                                  &g_u5_runtime_storage_init_ticks_max, started_tick,
                                  HAL_GetTick());
    }
    record_target_stage_ticks(&g_u5_runtime_peripheral_init_ticks_last,
                              &g_u5_runtime_peripheral_init_ticks_max, peripheral_init_started_tick,
                              HAL_GetTick());
    record_target_stage_ticks(&g_u5_runtime_pre_target_ticks_last,
                              &g_u5_runtime_pre_target_ticks_max, pre_target_started_tick,
                              HAL_GetTick());
    {
        const uint32_t started_tick = HAL_GetTick();
        const bool target_step_ok = companion_u5_target_runtime_step(&g_u5_runtime, now_ms);
        record_target_stage_ticks(&g_u5_runtime_target_step_ticks_last,
                                  &g_u5_runtime_target_step_ticks_max, started_tick, HAL_GetTick());
        if (!target_step_ok) {
            companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
            g_u5_runtime_task_fault = 1U;
            if (g_u5_runtime_failure_stage == 0U) {
                g_u5_runtime_failure_stage = 10U;
            }
            return false;
        }
    }
    /* Motion authority is refreshed from the local authorization state on
     * every task period.
     * Only the target-runtime accepted projection can
     * start or stop the quadruped binding.
     */
#if COMPANION_COTA_USB_BOARD_ONLY == 1
    (void)companion_u5_motion_target_binding_set_authorized(&g_u5_motion_binding, false);
    /* Drain accepted requests without starting or servicing actuators. */
    (void)companion_u5_target_runtime_take_accepted_movement(&g_u5_runtime, &accepted_movement);
    (void)companion_u5_target_runtime_take_accepted_intent(&g_u5_runtime, &accepted_intent);
    if (!cota_usb_motion_inhibited()) {
        g_u5_runtime_task_fault = 1U;
        g_u5_runtime_failure_stage = 11U;
        return false;
    }
#else
    {
        const bool locally_authorized = read_local_authorization();
        const bool revoke_active_motion =
            !locally_authorized && g_u5_motion_binding.active && !g_u5_motion_binding.stopping;
        (void)companion_u5_motion_target_binding_set_authorized(&g_u5_motion_binding,
                                                                locally_authorized);
        if (revoke_active_motion &&
            !companion_u5_motion_target_binding_request_stop(&g_u5_motion_binding, now_ms)) {
            companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
            g_u5_runtime_task_fault = 1U;
            g_u5_runtime_failure_stage = 11U;
            return false;
        }
    }
    if (companion_u5_target_runtime_take_accepted_movement(&g_u5_runtime, &accepted_movement)) {
        if (accepted_movement.direction == COMPANION_UART_MOVEMENT_STOP) {
            if (!companion_u5_motion_target_binding_start_movement(&g_u5_motion_binding,
                                                                   &accepted_movement, now_ms)) {
                companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
                g_u5_runtime_task_fault = 1U;
                g_u5_runtime_failure_stage = 11U;
                return false;
            }
        } else if (g_u5_motion_binding.authorized &&
                   !companion_u5_motion_target_binding_start_movement(&g_u5_motion_binding,
                                                                      &accepted_movement, now_ms)) {
            companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
            g_u5_runtime_task_fault = 1U;
            g_u5_runtime_failure_stage = 11U;
            return false;
        }
    } else if (companion_u5_target_runtime_take_accepted_intent(&g_u5_runtime, &accepted_intent)) {
        if (accepted_intent.intent == COMPANION_INTENT_STOP) {
            if (!companion_u5_motion_target_binding_start_intent(&g_u5_motion_binding,
                                                                 &accepted_intent, now_ms)) {
                g_u5_runtime_task_fault = 1U;
                g_u5_runtime_failure_stage = 11U;
                return false;
            }
        } else if (g_u5_motion_binding.authorized &&
                   companion_u5_motion_target_binding_supports_intent(accepted_intent.intent) &&
                   !companion_u5_motion_target_binding_start_intent(&g_u5_motion_binding,
                                                                    &accepted_intent, now_ms)) {
            companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
            g_u5_runtime_task_fault = 1U;
            g_u5_runtime_failure_stage = 11U;
            return false;
        }
    } else if (g_u5_motion_binding.active) {
        const uint32_t started_tick = HAL_GetTick();
        const bool motion_ok =
            companion_u5_motion_target_binding_cycle(&g_u5_motion_binding, 0, 1000000.0F, now_ms);
        record_target_stage_ticks(&g_u5_runtime_motion_binding_ticks_last,
                                  &g_u5_runtime_motion_binding_ticks_max, started_tick,
                                  HAL_GetTick());
        if (!motion_ok) {
            companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
            g_u5_runtime_task_fault = 1U;
            g_u5_runtime_failure_stage = 12U;
            return false;
        }
    }
    if (g_u5_quadruped_runtime.service_required &&
        !companion_u5_quadruped_runtime_service(&g_u5_quadruped_runtime)) {
        companion_u5_motion_target_binding_stop(&g_u5_motion_binding);
        g_u5_runtime_task_fault = 1U;
        g_u5_runtime_failure_stage = 13U;
        return false;
    }
#endif
    return true;
}

/* UART5 is interrupt-owned only for byte capture.  AT parsing stays in the
 * U5 runtime task so the ISR never scans text, blocks, or mutates protocol
 * state.  The ring is fixed-size and drops the newest byte on overflow; the
 * link then remains unavailable until the AT transport is restarted. */
static bool esp12f_ring_push(uint8_t byte) {
    const uint16_t write_index = g_esp12f_rx_write_index;
    const uint16_t next_index =
        (uint16_t)((write_index + 1U) % COMPANION_U5_ESP12F_RX_RING_CAPACITY);

    if (next_index == g_esp12f_rx_read_index) {
        ++g_esp12f_rx_overrun_count;
        g_esp12f_uart_fault = true;
        return false;
    }
    g_esp12f_rx_ring[write_index] = byte;
    __DMB();
    g_esp12f_rx_write_index = next_index;
    return true;
}

static bool esp12f_ring_pop(uint8_t *byte) {
    const uint16_t read_index = g_esp12f_rx_read_index;

    if (byte == NULL || read_index == g_esp12f_rx_write_index) {
        return false;
    }
    *byte = g_esp12f_rx_ring[read_index];
    __DMB();
    g_esp12f_rx_read_index = (uint16_t)((read_index + 1U) % COMPANION_U5_ESP12F_RX_RING_CAPACITY);
    return true;
}

static bool send_esp12f_at(void *context, const uint8_t *data, size_t length) {
    (void)context;
    if (data == NULL || length == 0U || length > UINT16_MAX) {
        return false;
    }
    return HAL_UART_Transmit(&huart5, (uint8_t *)data, (uint16_t)length,
                             COMPANION_U5_ESP12F_UART_TX_TIMEOUT_MS) == HAL_OK;
}

static bool arm_esp12f_uart_rx(void) {
    if (g_esp12f_uart_rx_armed) {
        return true;
    }
    g_esp12f_uart_rx_armed = true;
    if (HAL_UART_Receive_IT(&huart5, &g_esp12f_uart_rx_byte, 1U) != HAL_OK) {
        g_esp12f_uart_rx_armed = false;
        g_esp12f_uart_fault = true;
        return false;
    }
    return true;
}

static bool refresh_esp12f_link(uint32_t now_ms, companion_u5_link_snapshot_t *links) {
    uint8_t byte;
    size_t consumed = 0U;
    const bool query_due = g_esp12f_next_status_query_ms == 0U ||
                           (int32_t)(now_ms - g_esp12f_next_status_query_ms) >= 0;

    if (links == NULL) {
        return false;
    }
    if (g_esp12f_uart_fault) {
        g_esp12f_uart_fault = false;
        g_esp12f_rx_read_index = g_esp12f_rx_write_index;
        companion_esp12f_at_transport_init(&g_esp12f_at_transport, send_esp12f_at, NULL, 250U, 2U);
        (void)companion_esp12f_at_transport_start(&g_esp12f_at_transport, now_ms);
        g_esp12f_next_status_query_ms = now_ms + COMPANION_U5_ESP12F_STATUS_QUERY_PERIOD_MS;
    }
    (void)arm_esp12f_uart_rx();
    while (consumed < COMPANION_U5_ESP12F_UART_RX_BUDGET_BYTES && esp12f_ring_pop(&byte)) {
        companion_esp12f_at_transport_receive(&g_esp12f_at_transport, &byte, 1U, now_ms);
        ++consumed;
    }
    companion_esp12f_at_transport_step(&g_esp12f_at_transport, now_ms);
    if (g_esp12f_at_transport.state != COMPANION_ESP12F_AT_WAITING && query_due) {
        (void)companion_esp12f_at_transport_start(&g_esp12f_at_transport, now_ms);
        g_esp12f_next_status_query_ms = now_ms + COMPANION_U5_ESP12F_STATUS_QUERY_PERIOD_MS;
    }
    links->esp12f_observed = g_esp12f_at_transport.state == COMPANION_ESP12F_AT_READY &&
                             g_esp12f_at_transport.network_status_valid;
    links->esp12f_network_available =
        links->esp12f_observed && g_esp12f_at_transport.network_available;
    return links->esp12f_observed;
}

static bool start_local_display_flush(void *context, const companion_u5_display_area_t *area,
                                      const uint16_t *pixels, uint32_t byte_count) {
    g_u5_lcd_flush_started++;
    companion_u5_lvgl_render_attribution_record_flush(
        &g_u5_lvgl_view.render_attribution,
        g_u5_lvgl.ui.frame.valid ? g_u5_lvgl.ui.frame.page : COMPANION_U5_LVGL_PAGE_COUNT);
    /* A preceding pixel transfer (including the optional boot probe) leaves
     * SPI1 in 16-bit
     * mode. ILI9341 command/window bytes must always be sent as
     * 8-bit frames before the
     * pixel phase switches back to 16-bit. */
    hspi1.Instance->CFG1 &= ~SPI_CFG1_DSIZE;
    hspi1.Instance->CFG1 |= SPI_DATASIZE_8BIT;
    hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
    /* This is a terminal-interrupt counter, not a packed area diagnostic.
     * The area is
     * already validated by the display port and is deliberately
     * not encoded into a runtime
     * counter. */
    (void)area;
    if (!companion_u5_ili9341_transport_start(&g_ili9341, area, pixels, byte_count)) {
        /* Preserve the existing diagnostic symbol: 2 means the LCD
         * transport rejected
         * its command/window phase. A pixel-send failure
         * is reported as 3 by
         * start_local_display_dma. */
        if (g_u5_lcd_spi_error == 0U) {
            g_u5_lcd_spi_error = 2U;
        }
        return false;
    }
    return true;
}

static bool set_local_display_data_mode(void *context, bool data_mode) {
    (void)context;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, data_mode ? GPIO_PIN_SET : GPIO_PIN_RESET);
    return true;
}

static bool write_local_display_blocking(void *context, const uint8_t *bytes, uint32_t byte_count) {
    (void)context;
    if (bytes == NULL || byte_count == 0U || byte_count > UINT16_MAX) {
        return false;
    }
    if (HAL_SPI_Transmit(&hspi1, (uint8_t *)bytes, (uint16_t)byte_count, 10U) != HAL_OK) {
        g_u5_lcd_spi_error = 4U;
        return false;
    }
    return true;
}

static void clear_local_display_irq_state(void);
static void recover_local_display_dma_start_failure(void);

static bool start_local_display_dma(void *context, const uint16_t *pixels, uint32_t byte_count) {
    const uint32_t pixel_count = byte_count / sizeof(uint16_t);
    const uint32_t transaction_id =
        companion_u5_display_port_current_transaction_id(&g_u5_lvgl_port.core.display);
    (void)context;
    g_u5_lcd_dma_armed = false;
    g_u5_lcd_dma_starting = true;
    g_u5_lcd_dma_transaction_id = transaction_id;
    g_u5_lcd_spi_irq_count = 0U;
    /* HAL enables the DMA and SPI interrupt sources before it returns. Mask
     * both NVIC lines around the start so a very short transfer cannot call
     * back before the ownership bit and transaction identity are published. */
    HAL_NVIC_DisableIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_DisableIRQ(SPI1_IRQn);
    clear_local_display_irq_state();
    if (pixels == NULL || byte_count == 0U || (byte_count & 1U) != 0U || byte_count > UINT16_MAX ||
        transaction_id == 0U) {
        g_u5_lcd_spi_irq_count = 1U;
        goto start_failure;
    }
    if (!companion_u5_dma_cache_prepare_tx(pixels, byte_count)) {
        g_u5_lcd_spi_irq_count = 2U;
        goto start_failure;
    }
    /* LV_COLOR_16_SWAP=0 leaves each RGB565 value as a native 16-bit color.
     * SPI1 is
     * MSB-first and GPDMA transfers half-words, so the peripheral
     * emits the required RGB565
     * high byte followed by low byte. */
    hspi1.Instance->CFG1 &= ~SPI_CFG1_DSIZE;
    hspi1.Instance->CFG1 |= SPI_DATASIZE_16BIT;
    hspi1.Init.DataSize = SPI_DATASIZE_16BIT;
    if (HAL_SPI_Transmit_DMA(&hspi1, (uint8_t *)pixels, (uint16_t)pixel_count) != HAL_OK) {
        g_u5_lcd_spi_irq_count = 3U;
        g_u5_lcd_dma_error_count++;
        g_u5_lcd_spi_error = 3U;
        goto start_failure;
    }
    /* The HAL leaves a normal DMA transfer BUSY_TX until the SPI EOT
     * interrupt closes it. If that invariant is not true, do not arm a
     * callback whose state cannot be tied to this transaction. */
    if (HAL_SPI_GetState(&hspi1) != HAL_SPI_STATE_BUSY_TX) {
        g_u5_lcd_spi_irq_count = 7U;
        g_u5_lcd_dma_error_count++;
        g_u5_lcd_spi_error = 3U;
        goto start_failure;
    }
    g_u5_lcd_dma_armed = true;
    g_u5_lcd_dma_starting = false;
    /* The draw buffer and transport remain owned by DMA until the terminal
     * callback
     * publishes completion.  The UI task consumes that result. */
    g_u5_lcd_spi_irq_count = 4U;
    __DMB();
    HAL_NVIC_EnableIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_EnableIRQ(SPI1_IRQn);
    return true;

start_failure:
    recover_local_display_dma_start_failure();
    g_u5_lcd_dma_armed = false;
    g_u5_lcd_dma_starting = false;
    g_u5_lcd_dma_transaction_id = 0U;
    __DMB();
    HAL_NVIC_EnableIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_EnableIRQ(SPI1_IRQn);
    return false;
}

static uint32_t read_local_display_wait_clock(void *context) {
    (void)context;
    return HAL_GetTick();
}

static void yield_local_display_wait(void *context) {
    (void)context;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    /* The wait callback runs in the sole LVGL task. Let the DMA IRQ and the
     * higher-priority runtime task progress without burning the entire CPU
     * while the largest legal RGB565 transfer is on the wire. */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(1U));
    } else {
        __NOP();
    }
#endif
}

static void clear_local_display_irq_state(void) {
    const uint32_t dma_flags = DMA_FLAG_TC | DMA_FLAG_HT | DMA_FLAG_DTE | DMA_FLAG_ULE |
                               DMA_FLAG_USE | DMA_FLAG_SUSP | DMA_FLAG_TO;
    const uint32_t spi_interrupts = SPI_IT_EOT | SPI_IT_TXP | SPI_IT_RXP | SPI_IT_DXP | SPI_IT_UDR |
                                    SPI_IT_OVR | SPI_IT_FRE | SPI_IT_MODF;

    if (hspi1.hdmatx != NULL) {
        __HAL_DMA_DISABLE(hspi1.hdmatx);
        __HAL_DMA_CLEAR_FLAG(hspi1.hdmatx, dma_flags);
    }
    __HAL_SPI_DISABLE(&hspi1);
    __HAL_SPI_DISABLE_IT(&hspi1, spi_interrupts);
    __HAL_SPI_CLEAR_EOTFLAG(&hspi1);
    __HAL_SPI_CLEAR_TXTFFLAG(&hspi1);
    __HAL_SPI_CLEAR_SUSPFLAG(&hspi1);
    __HAL_SPI_CLEAR_UDRFLAG(&hspi1);
    __HAL_SPI_CLEAR_OVRFLAG(&hspi1);
    __HAL_SPI_CLEAR_FREFLAG(&hspi1);
    __HAL_SPI_CLEAR_MODFFLAG(&hspi1);
    HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_ClearPendingIRQ(SPI1_IRQn);
}

static void recover_local_display_dma_start_failure(void) {
    HAL_StatusTypeDef abort_status = HAL_OK;

    /* HAL_SPI_Transmit_DMA can fail after it has made the SPI/DMA handles
     * busy. Stop that partial transaction while both NVIC lines are still
     * masked, then restore the handles to a known reusable state. */
    if (HAL_SPI_GetState(&hspi1) == HAL_SPI_STATE_BUSY_TX ||
        (hspi1.Instance != NULL && HAL_IS_BIT_SET(hspi1.Instance->CR1, SPI_CR1_CSTART)) ||
        (hspi1.hdmatx != NULL && hspi1.hdmatx->State == HAL_DMA_STATE_BUSY)) {
        abort_status = HAL_SPI_Abort(&hspi1);
        if (abort_status == HAL_BUSY) {
            hspi1.Lock = HAL_UNLOCKED;
            abort_status = HAL_SPI_Abort(&hspi1);
        }
    }
    (void)abort_status;
    if (hspi1.hdmatx != NULL) {
        if (hspi1.hdmatx->State == HAL_DMA_STATE_BUSY) {
            (void)HAL_DMA_Abort(hspi1.hdmatx);
        }
        __HAL_DMA_DISABLE(hspi1.hdmatx);
        __HAL_DMA_CLEAR_FLAG(hspi1.hdmatx, DMA_FLAG_TC | DMA_FLAG_HT | DMA_FLAG_DTE | DMA_FLAG_ULE |
                                               DMA_FLAG_USE | DMA_FLAG_SUSP | DMA_FLAG_TO);
        hspi1.hdmatx->State = HAL_DMA_STATE_READY;
        hspi1.hdmatx->ErrorCode = HAL_DMA_ERROR_NONE;
        hspi1.hdmatx->Lock = HAL_UNLOCKED;
    }
    if (hspi1.Instance != NULL) {
        CLEAR_BIT(hspi1.Instance->CFG1, SPI_CFG1_TXDMAEN | SPI_CFG1_RXDMAEN);
        __HAL_SPI_DISABLE(&hspi1);
    }
    hspi1.State = HAL_SPI_STATE_READY;
    hspi1.Lock = HAL_UNLOCKED;
    clear_local_display_irq_state();
}

static void delay_local_display(void *context, uint32_t delay_ms) {
    (void)context;
    pre_scheduler_delay_ms(delay_ms);
}

static void increment_runtime_counter(volatile uint32_t *counter) {
    if (counter != NULL && *counter != UINT32_MAX) {
        ++(*counter);
    }
}

static void record_local_touch_hal_error(uint32_t error_code) {
    const uint32_t classified_mask = HAL_I2C_ERROR_TIMEOUT | HAL_I2C_ERROR_AF | HAL_I2C_ERROR_BERR |
                                     HAL_I2C_ERROR_ARLO | HAL_I2C_ERROR_OVR;

    g_u5_touch_last_hal_error = error_code;
    if ((error_code & HAL_I2C_ERROR_TIMEOUT) != 0U) {
        g_i2c1_timeout_observed = true;
        increment_runtime_counter(&g_u5_touch_hal_timeouts);
    }
    if ((error_code & HAL_I2C_ERROR_AF) != 0U) {
        increment_runtime_counter(&g_u5_touch_hal_nacks);
    }
    if ((error_code & HAL_I2C_ERROR_BERR) != 0U) {
        increment_runtime_counter(&g_u5_touch_hal_bus_errors);
    }
    if ((error_code & HAL_I2C_ERROR_ARLO) != 0U) {
        increment_runtime_counter(&g_u5_touch_hal_arbitration_lost);
    }
    if ((error_code & HAL_I2C_ERROR_OVR) != 0U) {
        increment_runtime_counter(&g_u5_touch_hal_overruns);
    }
    if (error_code == HAL_I2C_ERROR_NONE || (error_code & ~classified_mask) != 0U) {
        increment_runtime_counter(&g_u5_touch_hal_other_errors);
    }
}

enum {
    COMPANION_U5_I2C1_TIMEOUT_SOURCE_TOUCH = 1U,
    COMPANION_U5_I2C1_TIMEOUT_SOURCE_MPU_WRITE = 2U,
    COMPANION_U5_I2C1_TIMEOUT_SOURCE_MPU_READ = 3U
};

static void latch_first_i2c1_timeout(uint32_t source, uint32_t started_ms, HAL_StatusTypeDef status,
                                     uint32_t error_code) {
    if (g_i2c1_first_timeout_source != 0U ||
        (status != HAL_TIMEOUT && (error_code & HAL_I2C_ERROR_TIMEOUT) == 0U)) {
        return;
    }
    g_i2c1_first_timeout_elapsed_ms = HAL_GetTick() - started_ms;
    g_i2c1_first_timeout_scl_high = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_6) == GPIO_PIN_SET ? 1U : 0U;
    g_i2c1_first_timeout_sda_high = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_SET ? 1U : 0U;
    g_i2c1_first_timeout_isr = hi2c1.Instance->ISR;
    g_i2c1_first_timeout_source = source;
}

static bool read_local_touch_registers(void *context, uint8_t register_address, uint8_t *bytes,
                                       uint32_t byte_count) {
    HAL_StatusTypeDef status;
    uint32_t error_code;
    uint32_t started_ms;

    (void)context;
    if (bytes == NULL || byte_count == 0U || byte_count > UINT16_MAX) {
        return false;
    }
    if (local_touch_recovery_active() || local_i2c1_recovery_active()) {
        if (g_u5_touch_recovery_suppressions != UINT32_MAX) {
            ++g_u5_touch_recovery_suppressions;
        }
        g_touch_read_deferred = true;
        return false;
    }
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL &&
        xSemaphoreTake(g_i2c1_mutex, pdMS_TO_TICKS(COMPANION_U5_TOUCH_I2C_MUTEX_WAIT_MS)) !=
            pdTRUE) {
        if (g_u5_touch_lock_timeouts != UINT32_MAX) {
            ++g_u5_touch_lock_timeouts;
        }
        g_touch_read_deferred = true;
        return false;
    }
    /* Keep the controller address on the call line so the generated-entrypoint
     * contract can audit the exact I2C1/FT6336 binding. */
    // clang-format off
    started_ms = HAL_GetTick();
    status = HAL_I2C_Mem_Read(&hi2c1, 0x70U, register_address, I2C_MEMADD_SIZE_8BIT, bytes,
                              (uint16_t)byte_count, 3U);
    // clang-format on
    error_code = status == HAL_OK ? HAL_I2C_ERROR_NONE : hi2c1.ErrorCode;
    latch_first_i2c1_timeout(COMPANION_U5_I2C1_TIMEOUT_SOURCE_TOUCH, started_ms, status,
                             error_code);
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL) {
        (void)xSemaphoreGive(g_i2c1_mutex);
    }
    if (status != HAL_OK) {
        g_touch_read_bus_recovery_handoff =
            status == HAL_TIMEOUT || (error_code & HAL_I2C_ERROR_TIMEOUT) != 0U;
        record_local_touch_hal_error(error_code);
    }
    return status == HAL_OK;
}

static bool recover_local_touch_controller(void *context) {
    (void)context;
    /* Called by the LVGL-owned UI task.  It must only request recovery: reset
     * pulse and
     * settling time are progressed by the runtime task. */
    return request_local_touch_recovery();
}

static bool write_local_mpu6050_register(void *context, uint8_t register_address, uint8_t value) {
    HAL_StatusTypeDef status;
    uint32_t error_code;
    uint32_t started_ms;

    (void)context;
    if (local_i2c1_recovery_active()) {
        return false;
    }
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL && xSemaphoreTake(g_i2c1_mutex, 0U) != pdTRUE) {
        return false;
    }
    started_ms = HAL_GetTick();
    status = HAL_I2C_Mem_Write(&hi2c1, 0xD2U, register_address, I2C_MEMADD_SIZE_8BIT, &value, 1U,
                               COMPANION_U5_MPU6050_I2C_TIMEOUT_MS);
    error_code = status == HAL_OK ? HAL_I2C_ERROR_NONE : hi2c1.ErrorCode;
    latch_first_i2c1_timeout(COMPANION_U5_I2C1_TIMEOUT_SOURCE_MPU_WRITE, started_ms, status,
                             error_code);
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL) {
        (void)xSemaphoreGive(g_i2c1_mutex);
    }
    if (status == HAL_TIMEOUT || (error_code & HAL_I2C_ERROR_TIMEOUT) != 0U) {
        g_i2c1_timeout_observed = true;
    }
    return status == HAL_OK;
}

static void delay_local_mpu6050(void *context, uint32_t delay_ms) {
    (void)context;
    pre_scheduler_delay_ms(delay_ms);
}

static bool read_local_mpu6050_registers(void *context, uint8_t register_address, uint8_t *bytes,
                                         uint32_t byte_count) {
    HAL_StatusTypeDef status;
    uint32_t error_code;
    uint32_t started_ms;

    (void)context;
    if (bytes == NULL || byte_count == 0U || byte_count > UINT16_MAX) {
        return false;
    }
    if (local_i2c1_recovery_active()) {
        return false;
    }
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL && xSemaphoreTake(g_i2c1_mutex, 0U) != pdTRUE) {
        return false;
    }
    started_ms = HAL_GetTick();
    status = HAL_I2C_Mem_Read(&hi2c1, 0xD2U, register_address, I2C_MEMADD_SIZE_8BIT, bytes,
                              (uint16_t)byte_count, COMPANION_U5_MPU6050_I2C_TIMEOUT_MS);
    error_code = status == HAL_OK ? HAL_I2C_ERROR_NONE : hi2c1.ErrorCode;
    latch_first_i2c1_timeout(COMPANION_U5_I2C1_TIMEOUT_SOURCE_MPU_READ, started_ms, status,
                             error_code);
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL) {
        (void)xSemaphoreGive(g_i2c1_mutex);
    }
    if (status == HAL_TIMEOUT || (error_code & HAL_I2C_ERROR_TIMEOUT) != 0U) {
        g_i2c1_timeout_observed = true;
    }
    return status == HAL_OK;
}

static bool complete_local_i2c1_reinitialize(void) {
    HAL_StatusTypeDef status = HAL_I2C_Init(&hi2c1);

    if (status == HAL_OK) {
        status = HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE);
    }
    if (status == HAL_OK) {
        status = HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0U);
    }
    return status == HAL_OK;
}

static void release_local_i2c1_recovery_bus(void) {
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    if (g_i2c1_recovery_bus_owned && g_i2c1_lock_enabled && g_i2c1_mutex != NULL) {
        (void)xSemaphoreGive(g_i2c1_mutex);
    }
#endif
    g_i2c1_recovery_bus_owned = false;
}

static void apply_local_i2c1_recovery_action(companion_u5_i2c1_recovery_action_t action) {
    GPIO_InitTypeDef pins = {0};

    switch (action) {
    case COMPANION_U5_I2C1_RECOVERY_ACTION_ASSERT_RESET:
        HAL_GPIO_WritePin(TP_RST_GPIO_Port, TP_RST_Pin, GPIO_PIN_RESET);
        break;
    case COMPANION_U5_I2C1_RECOVERY_ACTION_RELEASE_RESET:
        HAL_GPIO_WritePin(TP_RST_GPIO_Port, TP_RST_Pin, GPIO_PIN_SET);
        break;
    case COMPANION_U5_I2C1_RECOVERY_ACTION_CONFIGURE_BUS_CLEAR:
        (void)HAL_I2C_DeInit(&hi2c1);
        pins.Pin = GPIO_PIN_6 | GPIO_PIN_7;
        pins.Mode = GPIO_MODE_OUTPUT_OD;
        pins.Pull = GPIO_NOPULL;
        pins.Speed = GPIO_SPEED_FREQ_LOW;
        HAL_GPIO_Init(GPIOB, &pins);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6 | GPIO_PIN_7, GPIO_PIN_SET);
        break;
    case COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_LOW:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET);
        break;
    case COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_CLOCK_HIGH:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET);
        break;
    case COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_LOW:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET);
        break;
    case COMPANION_U5_I2C1_RECOVERY_ACTION_DRIVE_DATA_HIGH:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET);
        break;
    default:
        break;
    }
}

static void service_local_i2c1_recovery(uint32_t now_ms) {
    companion_u5_i2c1_recovery_action_t action;

    if (local_i2c1_recovery_active()) {
        action = companion_u5_i2c1_recovery_step(
            &g_i2c1_recovery, now_ms, HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_RESET);
        if (action == COMPANION_U5_I2C1_RECOVERY_ACTION_REINITIALIZE) {
            const bool reinitialized = complete_local_i2c1_reinitialize();
            (void)companion_u5_i2c1_recovery_complete_reinitialize(&g_i2c1_recovery, reinitialized);
            release_local_i2c1_recovery_bus();
            if (!reinitialized) {
                g_i2c1_timeout_observed = true;
            }
        } else {
            apply_local_i2c1_recovery_action(action);
        }
        return;
    }
    if (local_touch_recovery_active() || !g_i2c1_timeout_observed) {
        return;
    }
    g_i2c1_timeout_observed = false;
    if (!companion_u5_i2c1_recovery_take_due(&g_i2c1_recovery, now_ms, HAL_I2C_ERROR_TIMEOUT)) {
        return;
    }
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    if (g_i2c1_lock_enabled && g_i2c1_mutex != NULL &&
        xSemaphoreTake(g_i2c1_mutex, pdMS_TO_TICKS(3U)) != pdTRUE) {
        g_i2c1_timeout_observed = true;
        return;
    }
#endif
    g_i2c1_recovery_bus_owned = true;
    action = companion_u5_i2c1_recovery_start(&g_i2c1_recovery, now_ms);
    apply_local_i2c1_recovery_action(action);
    /* The recovery state is the bus gate.  Do not retain the RTOS mutex while
     * the bounded reset/settle/clock-clear sequence advances across runtime
     * periods: consumers observe recovery_active and defer without waiting. */
    release_local_i2c1_recovery_bus();
}

static void project_local_mpu6050(uint32_t now_ms, companion_u5_sensor_snapshot_t *sensors) {
    companion_u5_imu_sample_t sample;
    companion_u5_imu_projection_t projection;
    companion_u5_imu_result_t result;
    bool use_cached_projection = false;

    if (sensors == NULL || !g_mpu6050_available) {
        g_u5_mpu6050_last_result = COMPANION_U5_IMU_RESULT_INVALID_ARGUMENT;
        g_u5_mpu6050_valid = 0U;
        g_u5_mpu6050_stable = 0U;
        return;
    }
    /* The sampling deadline gates I2C1 independently of cache freshness.
     * An expired cache remains fail-closed until the bounded retry is due. */
    if (!companion_u5_mpu6050_sampling_should_acquire(
            now_ms, g_mpu6050_next_sample_ms, g_mpu6050_cached_state, g_mpu6050_cached_at_ms,
            g_mpu6050_motion_adapter.config.maximum_sample_age_ms, &use_cached_projection)) {
        if (use_cached_projection) {
            sensors->imu_valid = g_mpu6050_cached_valid;
            sensors->imu_stable = g_mpu6050_cached_stable;
            sensors->pitch_deg100 = g_mpu6050_cached_pitch_deg100;
            sensors->roll_deg100 = g_mpu6050_cached_roll_deg100;
            g_u5_mpu6050_valid = g_mpu6050_cached_valid ? 1U : 0U;
            g_u5_mpu6050_stable = g_mpu6050_cached_stable ? 1U : 0U;
        } else {
            g_u5_mpu6050_valid = 0U;
            g_u5_mpu6050_stable = 0U;
        }
        return;
    }
    if (local_i2c1_recovery_active()) {
        if (g_u5_mpu6050_recovery_suppressions != UINT32_MAX) {
            ++g_u5_mpu6050_recovery_suppressions;
        }
        g_u5_mpu6050_last_result = COMPANION_U5_IMU_RESULT_INVALID_ARGUMENT;
        g_mpu6050_next_sample_ms = now_ms + 100U;
        g_u5_mpu6050_valid = 0U;
        g_u5_mpu6050_stable = 0U;
        return;
    }
    if (!companion_u5_mpu6050_target_backend_read(&g_mpu6050_target_backend, now_ms, &sample)) {
        service_local_i2c1_recovery(now_ms);
        increment_runtime_counter(&g_u5_mpu6050_direct_read_failures);
        g_u5_mpu6050_last_result = COMPANION_U5_IMU_RESULT_SAMPLE_INVALID;
        g_mpu6050_next_sample_ms = now_ms + 100U;
        g_u5_mpu6050_valid = 0U;
        g_u5_mpu6050_stable = 0U;
        return;
    }
    result = companion_u5_mpu6050_motion_project(&g_mpu6050_motion_adapter, now_ms, &sample,
                                                 &projection);
    g_u5_mpu6050_last_result = (uint32_t)result;
    if (result != COMPANION_U5_IMU_RESULT_OK) {
        g_u5_mpu6050_valid = 0U;
        g_u5_mpu6050_stable = 0U;
        return;
    }
    sensors->imu_valid = projection.valid;
    sensors->imu_stable = projection.stable;
    sensors->pitch_deg100 = projection.pitch_deg100;
    sensors->roll_deg100 = projection.roll_deg100;
    g_mpu6050_cached_state = true;
    g_mpu6050_cached_valid = projection.valid;
    g_mpu6050_cached_stable = projection.stable;
    g_mpu6050_cached_at_ms = projection.sampled_at_ms;
    g_mpu6050_cached_pitch_deg100 = projection.pitch_deg100;
    g_mpu6050_cached_roll_deg100 = projection.roll_deg100;
    g_mpu6050_next_sample_ms = now_ms + 100U;
    g_u5_mpu6050_valid = projection.valid ? 1U : 0U;
    g_u5_mpu6050_stable = projection.stable ? 1U : 0U;
}

#if COMPANION_U5_USB_DESKTOP_TOF == 1
static void service_usb_desktop_tof(uint32_t now_ms) {
    companion_u5_tof_measurement_t measurement;
    bool available = companion_u5_vl53l1x_target_ensure_active(&g_vl53l1x_target_backend, now_ms);
    const bool sampled = available && companion_u5_vl53l1x_target_poll(&g_vl53l1x_target_backend,
                                                                       now_ms, &measurement);
    const bool fault =
        g_vl53l1x_target_backend.last_poll_outcome == COMPANION_U5_VL53L1X_POLL_FAULT;
    if (available && fault) {
        if (g_u5_vl53l1x_poll_failures != UINT32_MAX) {
            ++g_u5_vl53l1x_poll_failures;
        }
        available = false;
    }

    /* I2C and XSHUT may block this lower-priority task, never the readers. */
    taskENTER_CRITICAL();
    g_vl53l1x_available = available;
    if (sampled) {
        companion_u5_tof_sample_cache_update(&g_u5_tof_sample_cache, measurement.valid,
                                             measurement.distance_mm, measurement.measured_at_ms);
        if (g_u5_vl53l1x_poll_successes != UINT32_MAX) {
            ++g_u5_vl53l1x_poll_successes;
        }
    } else if (!available) {
        companion_u5_tof_sample_cache_invalidate(&g_u5_tof_sample_cache);
    }
    taskEXIT_CRITICAL();
}
#endif

static void project_local_vl53l1x(uint32_t now_ms, companion_u5_sensor_snapshot_t *sensors) {
#if COMPANION_U5_USB_DESKTOP_TOF == 1
    uint16_t distance_mm = 0U;
    taskENTER_CRITICAL();
    const companion_u5_tof_sample_cache_t cached_sample = g_u5_tof_sample_cache;
    taskEXIT_CRITICAL();
    const bool valid =
        sensors != NULL &&
        companion_u5_tof_sample_cache_project(
            &cached_sample, now_ms, COMPANION_U5_VL53L1X_RUNTIME_CACHE_MAX_AGE_MS, &distance_mm);
    g_u5_vl53l1x_valid = valid ? 1U : 0U;
    g_u5_vl53l1x_distance_mm = distance_mm;
    if (sensors != NULL) {
        sensors->tof_valid = valid;
        sensors->tof_distance_mm = distance_mm;
        sensors->tof_clear = valid && distance_mm >= COMPANION_U5_VL53L1X_CLEAR_DISTANCE_MM;
    }
#elif COMPANION_COTA_USB_BOARD_ONLY == 1
    /* Maintenance images have no ToF owner. */
    (void)now_ms;
    (void)sensors;
#else
    companion_u5_tof_measurement_t measurement = {0};
    uint16_t cached_distance_mm = 0U;

    if (sensors == NULL) {
        companion_u5_tof_sample_cache_invalidate(&g_u5_tof_sample_cache);
        g_u5_vl53l1x_valid = 0U;
        g_u5_vl53l1x_distance_mm = 0U;
        return;
    }
    g_vl53l1x_available =
        companion_u5_vl53l1x_target_ensure_active(&g_vl53l1x_target_backend, now_ms);
    if (!g_vl53l1x_available) {
        companion_u5_tof_sample_cache_invalidate(&g_u5_tof_sample_cache);
        g_u5_vl53l1x_valid = 0U;
        g_u5_vl53l1x_distance_mm = 0U;
        return;
    }
    if (!companion_u5_vl53l1x_target_poll(&g_vl53l1x_target_backend, now_ms, &measurement)) {
        if (g_vl53l1x_target_backend.last_poll_outcome == COMPANION_U5_VL53L1X_POLL_FAULT &&
            g_u5_vl53l1x_poll_failures != UINT32_MAX) {
            ++g_u5_vl53l1x_poll_failures;
        }
        /* A not-ready poll is normal between ranging cycles. Keep the last
         * accepted
         * sample visible until a new sample arrives; clear it only
         * after the backend
         * enters its fail-closed state. */
        if (g_vl53l1x_target_backend.state == COMPANION_U5_VL53L1X_TARGET_FAULT ||
            g_vl53l1x_target_backend.state == COMPANION_U5_VL53L1X_TARGET_UNAVAILABLE) {
            g_vl53l1x_available = false;
            companion_u5_tof_sample_cache_invalidate(&g_u5_tof_sample_cache);
            g_u5_vl53l1x_valid = 0U;
            g_u5_vl53l1x_distance_mm = 0U;
        } else if (companion_u5_tof_sample_cache_project(
                       &g_u5_tof_sample_cache, now_ms,
                       COMPANION_U5_VL53L1X_RUNTIME_CACHE_MAX_AGE_MS, &cached_distance_mm)) {
            sensors->tof_valid = true;
            sensors->tof_distance_mm = cached_distance_mm;
            sensors->tof_clear = cached_distance_mm >= COMPANION_U5_VL53L1X_CLEAR_DISTANCE_MM;
            g_u5_vl53l1x_valid = 1U;
            g_u5_vl53l1x_distance_mm = cached_distance_mm;
        } else {
            companion_u5_tof_sample_cache_invalidate(&g_u5_tof_sample_cache);
            g_u5_vl53l1x_valid = 0U;
            g_u5_vl53l1x_distance_mm = 0U;
        }
        return;
    }
    g_u5_vl53l1x_poll_successes++;
    sensors->tof_valid = measurement.valid;
    sensors->tof_distance_mm = measurement.valid ? measurement.distance_mm : 0U;
    g_u5_vl53l1x_valid = measurement.valid ? 1U : 0U;
    g_u5_vl53l1x_distance_mm = measurement.valid ? measurement.distance_mm : 0U;
    companion_u5_tof_sample_cache_update(&g_u5_tof_sample_cache, measurement.valid,
                                         measurement.distance_mm, now_ms);
    sensors->tof_clear =
        measurement.valid && measurement.distance_mm >= COMPANION_U5_VL53L1X_CLEAR_DISTANCE_MM;
#endif
}

static void refresh_local_touch(uint32_t now_ms) {
    companion_u5_touch_sample_t sample;
    companion_u5_touch_state_t logical_touch;
    companion_u5_touch_read_status_t status;
    uint32_t retry_delay_ms;
    bool touch_sample_accepted;
    bool touch_recovered = false;
    bool idle_probe = false;
    bool idle_confirmation;

    if ((int32_t)(now_ms - g_touch_next_sample_ms) < 0) {
        return;
    }
    if (local_touch_recovery_active() || local_i2c1_recovery_active()) {
        g_touch_next_sample_ms = now_ms + COMPANION_U5_TOUCH_SAMPLE_PERIOD_MS;
        return;
    }
    idle_confirmation = g_touch_idle_candidate_samples != 0U;
    if (!g_touch_irq_pending && !g_u5_gesture_input.active && !idle_confirmation) {
        if ((int32_t)(now_ms - g_touch_idle_probe_ms) < 0) {
            return;
        }
        idle_probe = true;
        g_touch_idle_probe_ms = now_ms + COMPANION_U5_TOUCH_IDLE_PROBE_MS;
        increment_runtime_counter(&g_u5_touch_samples_idle_probe);
    }
    if (g_touch_irq_pending) {
        g_touch_idle_candidate_samples = 0U;
        increment_runtime_counter(&g_u5_touch_samples_irq);
    } else if (g_u5_gesture_input.active) {
        increment_runtime_counter(&g_u5_touch_samples_gesture);
    }
    g_touch_read_deferred = false;
    g_touch_read_bus_recovery_handoff = false;
    status = companion_u5_ft6336_read(&g_ft6336, &sample);
    if (g_touch_read_deferred) {
        companion_u5_ft6336_note_deferred_read(&g_ft6336);
        g_touch_next_sample_ms = now_ms + COMPANION_U5_TOUCH_SAMPLE_PERIOD_MS;
        return;
    }
    g_u5_touch_samples++;
    if (status == COMPANION_U5_TOUCH_READ_CURRENT) {
        g_u5_touch_read_current++;
        g_u5_touch_raw_pressed = sample.pressed ? 1U : 0U;
        g_u5_touch_raw_x = sample.x;
        g_u5_touch_raw_y = sample.y;
    } else {
        g_u5_touch_read_failed++;
        if (g_u5_touch_transport_failures != UINT32_MAX) {
            ++g_u5_touch_transport_failures;
        }
    }
    if (g_touch_read_bus_recovery_handoff) {
        companion_u5_ft6336_note_bus_fault_handoff(&g_ft6336);
    }
    if (status == COMPANION_U5_TOUCH_READ_CURRENT && idle_probe && sample.pressed) {
        const bool at_guarded_edge =
            sample.x <= COMPANION_U5_TOUCH_IDLE_EDGE_GUARD ||
            sample.y <= COMPANION_U5_TOUCH_IDLE_EDGE_GUARD ||
            sample.x >= COMPANION_U5_DISPLAY_HEIGHT - 1U - COMPANION_U5_TOUCH_IDLE_EDGE_GUARD ||
            sample.y >= COMPANION_U5_DISPLAY_WIDTH - 1U - COMPANION_U5_TOUCH_IDLE_EDGE_GUARD;

        if (!at_guarded_edge) {
            g_touch_idle_candidate_x = sample.x;
            g_touch_idle_candidate_y = sample.y;
            g_touch_idle_candidate_samples = 1U;
        } else {
            g_touch_idle_candidate_samples = 0U;
        }
        sample.pressed = false;
    } else if (idle_confirmation) {
        if (status == COMPANION_U5_TOUCH_READ_CURRENT && sample.pressed) {
            const uint16_t delta_x = sample.x >= g_touch_idle_candidate_x
                                         ? sample.x - g_touch_idle_candidate_x
                                         : g_touch_idle_candidate_x - sample.x;
            const uint16_t delta_y = sample.y >= g_touch_idle_candidate_y
                                         ? sample.y - g_touch_idle_candidate_y
                                         : g_touch_idle_candidate_y - sample.y;
            const bool at_guarded_edge =
                sample.x <= COMPANION_U5_TOUCH_IDLE_EDGE_GUARD ||
                sample.y <= COMPANION_U5_TOUCH_IDLE_EDGE_GUARD ||
                sample.x >= COMPANION_U5_DISPLAY_HEIGHT - 1U - COMPANION_U5_TOUCH_IDLE_EDGE_GUARD ||
                sample.y >= COMPANION_U5_DISPLAY_WIDTH - 1U - COMPANION_U5_TOUCH_IDLE_EDGE_GUARD;
            const bool coherent = !at_guarded_edge &&
                                  delta_x <= COMPANION_U5_TOUCH_IDLE_COHERENCE_DELTA &&
                                  delta_y <= COMPANION_U5_TOUCH_IDLE_COHERENCE_DELTA;

            if (at_guarded_edge) {
                g_touch_idle_candidate_samples = 0U;
            } else if (coherent && g_touch_idle_candidate_samples < UINT8_MAX) {
                ++g_touch_idle_candidate_samples;
            } else {
                g_touch_idle_candidate_x = sample.x;
                g_touch_idle_candidate_y = sample.y;
                g_touch_idle_candidate_samples = 1U;
            }
            if (g_touch_idle_candidate_samples < COMPANION_U5_TOUCH_IDLE_CONFIRM_SAMPLES) {
                sample.pressed = false;
            } else {
                g_touch_idle_candidate_samples = 0U;
            }
        } else {
            g_touch_idle_candidate_samples = 0U;
        }
    }
    /* Gesture recognition must use the same logical coordinate space LVGL
     * receives. The
     * board reference maps FT6336 raw (x,y) to landscape
     * display coordinates as (320 -
     * raw_y, raw_x). */
    touch_sample_accepted =
        companion_u5_lvgl_target_port_accept_touch(&g_u5_lvgl_port, status, &sample);
    if (status == COMPANION_U5_TOUCH_READ_CURRENT) {
        if (sample.pressed && !touch_sample_accepted) {
            /* An I2C ACK with a coordinate outside this panel's rotated
             * range is not
             * a usable touch sample. Count it toward recovery
             * so a controller stuck
             * reporting a ghost press cannot suppress
             * every later gesture
             * indefinitely. */
            companion_u5_ft6336_note_invalid_sample(&g_ft6336);
            status = COMPANION_U5_TOUCH_READ_FAILED;
            g_u5_touch_read_failed++;
            if (g_u5_touch_semantic_rejections != UINT32_MAX) {
                ++g_u5_touch_semantic_rejections;
            }
        } else {
            companion_u5_ft6336_note_valid_sample(&g_ft6336);
        }
    }
    if (status == COMPANION_U5_TOUCH_READ_FAILED && companion_u5_ft6336_needs_recovery(&g_ft6336)) {
        touch_recovered = companion_u5_ft6336_recover(&g_ft6336);
    }
    if (!companion_u5_touch_port_read(&g_u5_lvgl_port.core.touch, &logical_touch)) {
        logical_touch = (companion_u5_touch_state_t){0};
    }
    g_u5_touch_logical_pressed = logical_touch.pressed ? 1U : 0U;
    g_u5_touch_logical_x = logical_touch.x;
    g_u5_touch_logical_y = logical_touch.y;
    {
        companion_u5_lvgl_touch_event_t event;
        if (companion_u5_lvgl_gesture_input_update(&g_u5_gesture_input, &logical_touch,
                                                   g_u5_lvgl.ui.frame.page, &event)) {
            g_u5_touch_gesture_events_generated++;
            if (g_pending_gesture_event == COMPANION_U5_LVGL_TOUCH_NONE) {
                g_pending_gesture_event = event;
                g_u5_touch_gesture_events_queued++;
            } else {
                g_u5_touch_gesture_events_coalesced++;
            }
        }
        g_u5_touch_gesture_active = g_u5_gesture_input.active ? 1U : 0U;
    }
    if (status == COMPANION_U5_TOUCH_READ_CURRENT) {
        g_touch_retry_count = 0U;
        g_touch_next_sample_ms = now_ms + COMPANION_U5_TOUCH_SAMPLE_PERIOD_MS;
        /* The EXTI edge starts sampling. While a finger or an unfinalized
         * gesture
         * remains active, retain bounded polling so release is never
         * lost on controllers
         * that only interrupt on touch-down. */
        g_touch_irq_pending = logical_touch.pressed || sample.pressed || g_u5_gesture_input.active;
        if (!g_touch_irq_pending && g_touch_idle_candidate_samples == 0U) {
            g_touch_idle_probe_ms = now_ms + COMPANION_U5_TOUCH_IDLE_PROBE_MS;
        }
    } else {
        if (g_touch_retry_count < 3U) {
            ++g_touch_retry_count;
        }
        retry_delay_ms = COMPANION_U5_TOUCH_SAMPLE_PERIOD_MS << (g_touch_retry_count - 1U);
        if (retry_delay_ms > COMPANION_U5_TOUCH_RETRY_MAX_MS) {
            retry_delay_ms = COMPANION_U5_TOUCH_RETRY_MAX_MS;
        }
        g_touch_next_sample_ms = touch_recovered ? now_ms + 100U : now_ms + retry_delay_ms;
        /* Preserve a real IRQ/gesture request through transient bus failure.
         * An idle-probe failure returns to bounded discovery and cannot
         * authorize the next sample. */
        g_touch_irq_pending =
            !idle_probe && !idle_confirmation && !g_touch_read_bus_recovery_handoff;
    }
}

static void wipe_local_pin(char pin[COMPANION_UART_PIN_DIGITS]) {
    volatile char *bytes = pin;
    for (size_t index = 0U; index < COMPANION_UART_PIN_DIGITS; ++index)
        bytes[index] = '\0';
}

static bool service_local_pin_ui(uint32_t now_ms) {
    companion_uart_pin_verify_frame_t request;
    companion_u5_local_pin_reply_t reply;
    bool has_reply;
    bool changed = companion_u5_lvgl_ui_expire_pin(&g_u5_lvgl.ui, now_ms);

    /* Only the UI task accesses semantic state. The runtime exchanges bounded
     * copies under a short critical section and never calls LVGL. */
    taskENTER_CRITICAL();
    has_reply = g_local_pin_reply_pending;
    reply = g_local_pin_reply;
    g_local_pin_reply_pending = false;
    taskEXIT_CRITICAL();
    if (has_reply)
        changed |= companion_u5_lvgl_ui_pin_result(&g_u5_lvgl.ui, reply.sequence, reply.status);
    atomic_store_explicit(&g_local_pin_active_sequence, g_u5_lvgl.ui.pin_request.sequence,
                          memory_order_release);
    if (companion_u5_lvgl_ui_take_pin_request(&g_u5_lvgl.ui, &request, now_ms)) {
        bool queued;
        taskENTER_CRITICAL();
        queued = !g_local_pin_request_pending;
        if (queued) {
            g_local_pin_request = request;
            g_local_pin_request_pending = true;
        }
        taskEXIT_CRITICAL();
        wipe_local_pin(request.pin);
        if (!queued) {
            changed |= companion_u5_lvgl_ui_pin_result(&g_u5_lvgl.ui, request.sequence,
                                                       COMPANION_UART_PIN_UNAVAILABLE);
            atomic_store_explicit(&g_local_pin_active_sequence, 0U, memory_order_release);
        }
    }
    changed |= companion_u5_lvgl_binding_sample_confirmation(
        &g_u5_lvgl, HAL_GPIO_ReadPin(ADMIN_CONFIRM_GPIO_Port, ADMIN_CONFIRM_Pin) == GPIO_PIN_RESET,
        now_ms);
    atomic_store_explicit(&g_local_management_authorized,
                          g_u5_lvgl.ui.pin_authenticated && g_u5_lvgl.administrator_authorized &&
                              g_u5_lvgl.ui.frame.console_authorized,
                          memory_order_release);
    return changed;
}

static bool run_u5_ui_task(void *context, uint32_t now_ms) {
    companion_u5_target_output_t output;
    companion_u5_lvgl_status_snapshot_t status;
    uint32_t gesture_events_before;
    bool gesture_created_this_cycle;
    bool has_output;
    bool assistant_affect_changed = false;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    static companion_u5_assistant_affect_message_t assistant_affect_state;
    static bool assistant_affect_state_valid;
#endif

    (void)context;
    companion_u5_lvgl_render_attribution_begin_cycle(&g_u5_lvgl_view.render_attribution);
    companion_u5_lvgl_target_port_tick(&g_u5_lvgl_port, COMPANION_U5_UI_PERIOD_MS);
    gesture_events_before = g_u5_touch_gesture_events_generated;
    refresh_local_touch(now_ms);
    gesture_created_this_cycle = g_u5_touch_gesture_events_generated != gesture_events_before;
    output = (companion_u5_target_output_t){0};
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
    has_output = g_u5_output_pending;
    if (has_output) {
        output = g_u5_pending_output;
        g_u5_output_pending = false;
    }
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
    if (has_output) {
        if (!companion_u5_lvgl_binding_update(&g_u5_lvgl, &output.runtime.ui,
                                              &output.runtime.device)) {
            g_u5_ui_task_fault = 1U;
            g_u5_runtime_failure_stage = 21U;
            return false;
        }
        status = companion_u5_target_runtime_status_snapshot(&output);
        if (!companion_u5_lvgl_binding_update_status(&g_u5_lvgl, &status)) {
            g_u5_ui_task_fault = 1U;
            g_u5_runtime_failure_stage = 22U;
            return false;
        }
    }
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    if (g_assistant_affect_queue != NULL) {
        companion_u5_assistant_affect_message_t next_affect;

        if (xQueueReceive(g_assistant_affect_queue, &next_affect, 0U) == pdPASS) {
            assistant_affect_state = next_affect;
            assistant_affect_state_valid = true;
        }
    }
    if (g_u5_lvgl.ui.frame.valid) {
        const bool affect_fresh =
            assistant_affect_state_valid &&
            companion_u5_assistant_affect_is_fresh(assistant_affect_state.received_at_ms, now_ms,
                                                   assistant_affect_state.affect.ttl_ms);
        const bool previous_assistant_emotion_valid = g_u5_lvgl.ui.frame.assistant_emotion_valid;
        const companion_uart_assistant_emotion_t previous_assistant_emotion =
            g_u5_lvgl.ui.frame.assistant_emotion;

        if (!companion_u5_lvgl_ui_update_assistant_affect(
                &g_u5_lvgl.ui, affect_fresh ? &assistant_affect_state.affect : NULL,
                affect_fresh)) {
            g_u5_ui_task_fault = 1U;
            g_u5_runtime_failure_stage = 32U;
            return false;
        }
        assistant_affect_changed =
            previous_assistant_emotion_valid != g_u5_lvgl.ui.frame.assistant_emotion_valid ||
            (g_u5_lvgl.ui.frame.assistant_emotion_valid &&
             previous_assistant_emotion != g_u5_lvgl.ui.frame.assistant_emotion);
    }
#endif
    if ((has_output || assistant_affect_changed) &&
        (!publish_game_view() ||
         !companion_u5_lvgl_target_view_update(&g_u5_lvgl_view, &g_u5_lvgl.ui.frame))) {
        g_u5_ui_task_fault = 1U;
        g_u5_runtime_failure_stage = 23U;
        return false;
    }
    if (!gesture_created_this_cycle) {
        companion_u5_lvgl_touch_event_t view_event = COMPANION_U5_LVGL_TOUCH_NONE;
        companion_u5_lvgl_touch_event_t event;
        const companion_u5_lvgl_touch_event_t gesture_event = g_pending_gesture_event;
        const bool has_view_event =
            companion_u5_lvgl_target_view_take_event(&g_u5_lvgl_view, &view_event);

        if (gesture_event != COMPANION_U5_LVGL_TOUCH_NONE) {
            g_pending_gesture_event = COMPANION_U5_LVGL_TOUCH_NONE;
        }
        if (has_view_event) {
            g_u5_touch_view_events++;
        }
        if (companion_u5_lvgl_ui_resolve_touch_event(false, gesture_event, view_event, &event)) {
            const companion_u5_lvgl_page_t page_before = g_u5_lvgl.ui.frame.page;
            const companion_u5_lvgl_game_t game_before = g_u5_lvgl.ui.frame.game;
            bool accepted = companion_u5_lvgl_binding_touch(&g_u5_lvgl, event);
            if (accepted) {
                accepted = handle_game_ui_event(event, page_before, game_before);
            }
            if (!accepted) {
                g_u5_touch_events_rejected++;
            } else {
                g_u5_touch_events_accepted++;
            }
            if (g_u5_lvgl.ui.frame.valid &&
                (!publish_game_view() ||
                 !companion_u5_lvgl_target_view_update(&g_u5_lvgl_view, &g_u5_lvgl.ui.frame))) {
                g_u5_ui_task_fault = 1U;
                g_u5_runtime_failure_stage = has_view_event ? 27U : 25U;
                return false;
            }
        }
    }
    if (!tick_game_controller()) {
        g_u5_ui_task_fault = 1U;
        g_u5_runtime_failure_stage = 28U;
        return false;
    }
    if (!companion_u5_lvgl_binding_tick(&g_u5_lvgl, now_ms)) {
        g_u5_ui_task_fault = 1U;
        g_u5_runtime_failure_stage = 24U;
        return false;
    }
    if (service_local_pin_ui(now_ms) &&
        !companion_u5_lvgl_target_view_update(&g_u5_lvgl_view, &g_u5_lvgl.ui.frame)) {
        g_u5_ui_task_fault = 1U;
        g_u5_runtime_failure_stage = 33U;
        return false;
    }
    {
        const bool request_was_pending =
            g_u5_lvgl.ui.frame.pending_request != COMPANION_U5_LVGL_REQUEST_NONE;
        if (!companion_u5_lvgl_binding_service_request(&g_u5_lvgl, service_local_lvgl_request,
                                                       NULL)) {
            g_u5_ui_task_fault = 1U;
            g_u5_runtime_failure_stage = 29U;
            return false;
        }
        if (request_was_pending && g_u5_lvgl.ui.frame.valid &&
            !companion_u5_lvgl_target_view_update(&g_u5_lvgl_view, &g_u5_lvgl.ui.frame)) {
            g_u5_ui_task_fault = 1U;
            g_u5_runtime_failure_stage = 29U;
            return false;
        }
    }
    if (!companion_u5_lvgl_target_view_animate(&g_u5_lvgl_view, &g_u5_lvgl.ui.frame, now_ms)) {
        g_u5_ui_task_fault = 1U;
        g_u5_runtime_failure_stage = 26U;
        return false;
    }
    {
        const uint32_t telemetry_started_tick = HAL_GetTick();
        emit_u5_runtime_telemetry(now_ms);
        record_target_stage_ticks(&g_u5_ui_telemetry_ticks_last, &g_u5_ui_telemetry_ticks_max,
                                  telemetry_started_tick, HAL_GetTick());
    }
    return true;
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *spi_handle) {
    /* HAL marks the handle READY before invoking this callback, so the HAL
     * state is not a transaction identity.  Only an armed transfer may
     * publish completion; abort/start windows quarantine late IRQs. */
    if (spi_handle == &hspi1 && g_u5_lcd_dma_armed && !g_u5_lcd_dma_starting &&
        spi_handle->State == HAL_SPI_STATE_READY) {
        g_u5_lcd_dma_irq_count++;
        g_u5_lcd_spi_irq_count = 5U;
        g_u5_lcd_flush_completed++;
        companion_u5_ili9341_transport_complete(&g_ili9341);
        g_u5_lcd_dma_armed = false;
        companion_u5_lvgl_target_port_complete_flush(&g_u5_lvgl_port, g_u5_lcd_dma_transaction_id,
                                                     true);
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *spi_handle) {
    /* See HAL_SPI_TxCpltCallback: a ready state only says that some terminal
     * path closed the handle.  The software armed bit and transaction ID keep
     * an old error from completing a later frame. */
    if (spi_handle == &hspi1 && g_u5_lcd_dma_armed && !g_u5_lcd_dma_starting &&
        spi_handle->State == HAL_SPI_STATE_READY) {
        g_u5_lcd_dma_irq_count++;
        g_u5_lcd_spi_irq_count = 6U;
        g_u5_lcd_dma_error_count++;
        g_u5_lcd_spi_error = 1U;
        companion_u5_ili9341_transport_complete(&g_ili9341);
        g_u5_lcd_dma_armed = false;
        companion_u5_lvgl_target_port_complete_flush(&g_u5_lvgl_port, g_u5_lcd_dma_transaction_id,
                                                     false);
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart_handle) {
    if (uart_handle == &huart1 && companion_u5_pair_uart_reserved())
        companion_u5_pair_uart_rx_complete();
    if (uart_handle == &huart5) {
        g_esp12f_uart_rx_armed = false;
        (void)esp12f_ring_push(g_esp12f_uart_rx_byte);
        (void)arm_esp12f_uart_rx();
    }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart_handle) {
    if (uart_handle == &huart3) {
        companion_cota_runtime_tx_complete(&g_cota_runtime);
    }
    if (uart_handle == &huart1) {
        if (companion_u5_pair_uart_reserved()) {
            companion_u5_pair_uart_tx_complete();
            return;
        }
        g_u5_telemetry_tx_busy = false;
        companion_u5_runtime_telemetry_tx_complete(&g_u5_telemetry_tx);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart_handle) {
    if (uart_handle == &huart3) {
        companion_cota_runtime_tx_fault(&g_cota_runtime);
        g_s3_uart_dma_fault = true;
        companion_u5_s3_uart_adapter_irq_fault(&g_s3_uart_adapter);
    }
    if (uart_handle == &huart5) {
        g_esp12f_uart_rx_armed = false;
        g_esp12f_uart_fault = true;
        (void)arm_esp12f_uart_rx();
    }
    if (uart_handle == &huart1) {
        if (companion_u5_pair_uart_reserved()) {
            companion_u5_pair_uart_fault();
            return;
        }
        g_u5_telemetry_tx_busy = false;
        companion_u5_runtime_telemetry_tx_record_hal_error(&g_u5_telemetry_tx);
        companion_u5_runtime_telemetry_tx_abort(&g_u5_telemetry_tx);
    }
}

void USART3_IRQHandler(void) { HAL_UART_IRQHandler(&huart3); }

void UART5_IRQHandler(void) { HAL_UART_IRQHandler(&huart5); }

void USART1_IRQHandler(void) { HAL_UART_IRQHandler(&huart1); }

void HAL_GPIO_EXTI_Falling_Callback(uint16_t gpio_pin) {
    if (gpio_pin == GPIO_PIN_5) {
        increment_runtime_counter(&g_u5_touch_irq_callbacks);
        g_touch_irq_pending = true;
    }
}

static bool read_local_authorization(void) {
    return atomic_load_explicit(&g_local_management_authorized, memory_order_acquire);
}

static void dht22_set_output(void *context, bool drive_low) {
    GPIO_InitTypeDef gpio = {0};
    (void)context;
    gpio.Pin = GPIO_PIN_0;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_0, drive_low ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void dht22_set_input(void *context) {
    GPIO_InitTypeDef gpio = {0};
    (void)context;
    gpio.Pin = GPIO_PIN_0;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);
}

static bool dht22_read_level(void *context) {
    (void)context;
    return HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0) == GPIO_PIN_SET;
}

static void dht22_delay_us(void *context, uint32_t microseconds) {
    const uint32_t cycles_per_us = SystemCoreClock / 1000000U;
    const uint32_t start = DWT->CYCCNT;
    const uint32_t start_tick = HAL_GetTick();
    const uint32_t delay_ms = microseconds / 1000U + ((microseconds % 1000U) != 0U ? 1U : 0U);
    const uint32_t max_polls =
        microseconds > (UINT32_MAX - 1000U) / 16U ? UINT32_MAX : microseconds * 16U + 1000U;
    uint32_t polls = 0U;
    (void)context;
    if (cycles_per_us == 0U) {
        return;
    }
    while ((uint64_t)(uint32_t)(DWT->CYCCNT - start) < (uint64_t)microseconds * cycles_per_us &&
           (delay_ms == 0U || (uint32_t)(HAL_GetTick() - start_tick) < delay_ms) &&
           polls++ < max_polls) {
    }
}

static uint32_t dht22_micros(void *context) {
    const uint32_t cycles_per_us = SystemCoreClock / 1000000U;
    (void)context;
    if (cycles_per_us == 0U) {
        return 0U;
    }
    return DWT->CYCCNT / cycles_per_us;
}

static void dht22_enter_capture_critical(void *context) {
    (void)context;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskENTER_CRITICAL();
#endif
}

static void dht22_exit_capture_critical(void *context) {
    (void)context;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    taskEXIT_CRITICAL();
#endif
}

static bool start_s3_uart_dma(void) {
    if (g_s3_uart_dma_started) {
        return true;
    }
    /* A failed rearm requires the quiet, IRQ-excluded recovery below. Do not
     * repeatedly overwrite the DMA fault or reopen a revoked session. */
    if (g_s3_uart_dma_fault) {
        return false;
    }
    memset(g_s3_uart_dma_buffer, 0, sizeof(g_s3_uart_dma_buffer));
    g_s3_uart_dma_wrap_count = 0U;
    companion_u5_cota_dma_ring_init(&g_s3_uart_dma_ring);
    if (HAL_UARTEx_ReceiveToIdle_DMA(&huart3, g_s3_uart_dma_buffer,
                                     (uint16_t)sizeof(g_s3_uart_dma_buffer)) != HAL_OK) {
        g_s3_uart_dma_fault = true;
        companion_u5_s3_uart_adapter_irq_fault(&g_s3_uart_adapter);
        return false;
    }
    g_s3_uart_dma_fault = false;
    g_s3_uart_dma_started = true;
    return true;
}

static void service_s3_uart_dma(uint32_t now_ms) {
    uint32_t callback_wraps;
    uint32_t position;
    uint32_t producer_total;
    companion_u5_cota_dma_ring_result_t cursor_result;

    if (!g_s3_uart_dma_started || g_s3_uart_dma_fault) {
        return;
    }
    callback_wraps = g_s3_uart_dma_wrap_count;
    position = COMPANION_U5_S3_UART_DMA_CAPACITY - __HAL_DMA_GET_COUNTER(&handle_GPDMA1_Channel1);
    if (position >= COMPANION_U5_S3_UART_DMA_CAPACITY) {
        position = 0U;
    }
    cursor_result =
        companion_u5_cota_dma_ring_observe(&g_s3_uart_dma_ring, position, callback_wraps,
                                           COMPANION_U5_S3_UART_DMA_CAPACITY, &producer_total);
    if (cursor_result != COMPANION_U5_COTA_DMA_RING_OK) {
        g_s3_uart_dma_fault = true;
        companion_u5_s3_uart_adapter_irq_fault(&g_s3_uart_adapter);
        return;
    }
    while (g_s3_uart_dma_ring.consumed_total < producer_total) {
        const uint32_t buffer_offset =
            g_s3_uart_dma_ring.consumed_total % COMPANION_U5_S3_UART_DMA_CAPACITY;
        const uint32_t available = producer_total - g_s3_uart_dma_ring.consumed_total;
        const uint32_t contiguous = COMPANION_U5_S3_UART_DMA_CAPACITY - buffer_offset;
        const size_t chunk = available < contiguous ? (size_t)available : (size_t)contiguous;
        const size_t pushed = companion_u5_s3_uart_adapter_dma_push(
            &g_s3_uart_adapter, g_s3_uart_dma_buffer + buffer_offset, chunk);
        if (pushed != chunk ||
            companion_u5_cota_dma_ring_consume(&g_s3_uart_dma_ring, (uint32_t)pushed,
                                               producer_total) != COMPANION_U5_COTA_DMA_RING_OK) {
            g_s3_uart_dma_fault = true;
            companion_u5_s3_uart_adapter_irq_fault(&g_s3_uart_adapter);
            return;
        }
    }
}

static void recover_s3_uart_receive(uint32_t now_ms) {
    static uint32_t last_position, last_wraps;
    const bool irq_enabled = NVIC_GetEnableIRQ(USART3_IRQn) != 0U;
    const bool dma_irq_enabled = NVIC_GetEnableIRQ(GPDMA1_Channel1_IRQn) != 0U;
    if (g_s3_uart_dma_fault && !g_cota_runtime.recovery) {
        /* Even an initial/repeated start failure must revoke delivery before
         * recovery_due can authorize a new physical receive boundary. */
        companion_cota_runtime_invalidate(&g_cota_runtime);
    }
    /* Abort a timed-out asynchronous transmitter before testing for idle.
     * Session was invalidated first; queued bytes are retained until stopped. */
    if (g_cota_runtime.recovery && huart3.gState != HAL_UART_STATE_READY &&
        HAL_UART_AbortTransmit(&huart3) != HAL_OK)
        return;
    HAL_NVIC_DisableIRQ(USART3_IRQn);
    HAL_NVIC_DisableIRQ(GPDMA1_Channel1_IRQn);
    uint32_t position = __HAL_DMA_GET_COUNTER(&handle_GPDMA1_Channel1);
    uint32_t wraps = g_s3_uart_dma_wrap_count;
    const bool producer_quiet = position == last_position && wraps == last_wraps;
    last_position = position;
    last_wraps = wraps;
    const bool dma_channel_stopped = (handle_GPDMA1_Channel1.Instance->CCR & DMA_CCR_EN) == 0U;
    const bool stale_rx_pending =
        __HAL_UART_GET_FLAG(&huart3, UART_FLAG_RXNE) != RESET && dma_channel_stopped &&
        (g_s3_uart_dma_fault || g_cota_runtime.recovery || g_s3_uart_adapter.cota_quarantined);
    const bool idle = producer_quiet && huart3.gState == HAL_UART_STATE_READY &&
                      __HAL_UART_GET_FLAG(&huart3, UART_FLAG_BUSY) == RESET &&
                      (__HAL_UART_GET_FLAG(&huart3, UART_FLAG_RXNE) == RESET || stale_rx_pending) &&
                      __HAL_UART_GET_FLAG(&huart3, UART_FLAG_TC) != RESET;
    if ((g_s3_uart_dma_fault || g_cota_runtime.recovery || g_s3_uart_adapter.cota_quarantined) &&
        companion_u5_s3_uart_adapter_recovery_due(&g_s3_uart_adapter, now_ms, idle) &&
        HAL_UART_AbortReceive(&huart3) == HAL_OK) {
        g_s3_uart_dma_started = false;
        if (__HAL_UART_GET_FLAG(&huart3, UART_FLAG_RXNE) != RESET) {
            if ((handle_GPDMA1_Channel1.Instance->CCR & DMA_CCR_EN) == 0U &&
                (g_s3_uart_dma_fault || g_cota_runtime.recovery ||
                 g_s3_uart_adapter.cota_quarantined)) {
                /* DMA is stopped and COTA is quarantined; discard the orphaned
                 * byte, then require a new complete quiet interval before rearm. */
                volatile uint32_t discarded = huart3.Instance->RDR;
                (void)discarded;
                __HAL_UART_CLEAR_FLAG(&huart3, UART_CLEAR_OREF | UART_CLEAR_NEF | UART_CLEAR_PEF |
                                                   UART_CLEAR_FEF);
                companion_u5_s3_uart_adapter_irq_fault(&g_s3_uart_adapter);
            }
        } else {
            /* UART abort can return OK after DMAR was already cleared while its
             * linked-list DMA handle remains ERROR. List_Start_IT rejects that
             * state. Reinitialize only an actually disabled channel: the HAL's
             * disable wait cannot block here and no live transfer is relabeled. */
            bool dma_ready = handle_GPDMA1_Channel1.State == HAL_DMA_STATE_READY;
            if (handle_GPDMA1_Channel1.State == HAL_DMA_STATE_ERROR &&
                (handle_GPDMA1_Channel1.Instance->CCR & DMA_CCR_EN) == 0U) {
                dma_ready = HAL_DMAEx_List_Init(&handle_GPDMA1_Channel1) == HAL_OK;
            }
            if (dma_ready && (handle_GPDMA1_Channel1.Instance->CCR & DMA_CCR_EN) == 0U) {
                __HAL_DMA_CLEAR_FLAG(&handle_GPDMA1_Channel1,
                                     DMA_FLAG_TC | DMA_FLAG_HT | DMA_FLAG_DTE | DMA_FLAG_ULE |
                                         DMA_FLAG_USE | DMA_FLAG_SUSP | DMA_FLAG_TO);
                HAL_NVIC_ClearPendingIRQ(USART3_IRQn);
                HAL_NVIC_ClearPendingIRQ(GPDMA1_Channel1_IRQn);
                g_s3_uart_dma_fault = false;
                if (start_s3_uart_dma()) {
                    /* Failed starts retain quarantine, revoked generation and
                     * runtime recovery. Rearm only after physical RX is active. */
                    companion_u5_s3_uart_adapter_reset_receive(&g_s3_uart_adapter);
                    if (g_cota_runtime.recovery)
                        (void)companion_cota_runtime_recovered(&g_cota_runtime);
                } else {
                    g_s3_uart_dma_fault = true;
                }
            }
        }
    }
    if (dma_irq_enabled)
        HAL_NVIC_EnableIRQ(GPDMA1_Channel1_IRQn);
    if (irq_enabled)
        HAL_NVIC_EnableIRQ(USART3_IRQn);
}
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *uart_handle, uint16_t size) {
    (void)size;
    if (uart_handle == &huart3 && HAL_UARTEx_GetRxEventType(uart_handle) == HAL_UART_RXEVENT_TC) {
        ++g_s3_uart_dma_wrap_count;
    }
}

static bool start_cota_tx(void *context, const uint8_t *wire, size_t length) {
    (void)context;
    if (length == 0U || length > U5_COTA_MAX_FRAME_BYTES)
        return false;
    return HAL_UART_Transmit_IT(&huart3, wire, (uint16_t)length) == HAL_OK;
}

static companion_cota_rng_result_t read_cota_rng_word(void *context, uint32_t *word) {
    (void)context;
    if (!g_cota_rng_ready || word == NULL)
        return COMPANION_COTA_RNG_FAILED;
    /* Never enter HAL's blocking seed-recovery/DRDY wait inside control task.
     * Check seed AND clock health around the single ready-register read. */
    const uint32_t errors = RNG_SR_SEIS | RNG_SR_CEIS | RNG_SR_SECS | RNG_SR_CECS;
    if ((hrng.Instance->SR & errors) != 0U)
        return COMPANION_COTA_RNG_FAILED;
    if ((hrng.Instance->SR & RNG_SR_DRDY) == 0U)
        return COMPANION_COTA_RNG_WAIT;
    const uint32_t sample = hrng.Instance->DR;
    if ((hrng.Instance->SR & errors) != 0U)
        return COMPANION_COTA_RNG_FAILED;
    *word = sample;
    return COMPANION_COTA_RNG_WORD;
}
static void refresh_s3_uart_link(uint32_t now_ms, companion_u5_link_snapshot_t *links) {
    companion_u5_s3_link_heartbeat_t heartbeat;

    if (links == NULL) {
        return;
    }
    companion_u5_cota_peer_facts_set_now(&g_cota_peer_facts, now_ms);
    if (g_cota_runtime.owner.state == U5_COTA_OWNER_ACTIVE) {
        uint8_t session[U5_COTA_SESSION_BYTES];
        if (!u5_cota_session_owner_session(&g_cota_runtime.owner, session)) {
            companion_u5_cota_peer_facts_clear_active_session(&g_cota_peer_facts);
        } else {
            (void)companion_u5_cota_peer_facts_set_active_session(&g_cota_peer_facts, session);
        }
    } else {
        companion_u5_cota_peer_facts_clear_active_session(&g_cota_peer_facts);
    }
    if (!g_cota_rng_attempted) {
        g_cota_rng_attempted = true;
        g_cota_rng_ready = MX_RNG_Init();
    }
    (void)start_s3_uart_dma();
    service_s3_uart_dma(now_ms);
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
    if (companion_u5_pair_uart_busy()) {
        const bool drained = companion_cota_runtime_drain_tx(&g_cota_runtime, now_ms);
        atomic_store_explicit(&g_pair_runtime_quiesced,
                              drained ? companion_u5_pair_uart_generation() : 0U,
                              memory_order_release);
    } else {
        atomic_store_explicit(&g_pair_runtime_quiesced, 0U, memory_order_release);
#endif
        /* DMA is the producer and the runtime task is the parser consumer.
         * Drain before polling so HELLO and subsequent COTA frames are visible
         * to the session owner in the same serialized cycle. Recovery keeps a
         * larger budget to discard an already ambiguous stream promptly. */
        (void)companion_u5_s3_uart_adapter_drain(
            &g_s3_uart_adapter, now_ms,
            (g_cota_runtime.recovery || !g_cota_runtime.initialized)
                ? COMPANION_U5_S3_UART_RX_BUDGET_BYTES * 32U
                : COMPANION_U5_S3_UART_RX_BUDGET_BYTES);
        companion_u5_cota_snapshot_target_step(&g_cota_snapshot_target);
        companion_cota_runtime_poll(&g_cota_runtime, now_ms);
        if (g_cota_decision_target.initialized &&
            !companion_u5_cota_decision_target_step(&g_cota_decision_target, now_ms)) {
            g_u5_runtime_task_fault = 1U;
        }
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
        const volatile uint8_t *uid = (const volatile uint8_t *)(uintptr_t)UID_BASE;
        static const char hex[] = "0123456789abcdef";
        static const char recovery_uid[] = COMPANION_U5_USB_RECOVERY_UID;
        bool recovery_board = true;
        for (size_t i = 0U; i < 12U; ++i) {
            const uint8_t byte = uid[i];
            if (hex[byte >> 4U] != recovery_uid[2U * i] ||
                hex[byte & 15U] != recovery_uid[2U * i + 1U]) {
                recovery_board = false;
                break;
            }
        }
        const bool local_trial_safe =
            cota_install_stable_power(NULL) && cota_install_safety_ok(NULL) &&
            g_u5_ui_task_fault == 0U && g_u5_ui_runtime_fault == 0U && g_u5_lcd_init_complete &&
            g_u5_ui_task_cycles != 0U && g_u5_vl53l1x_valid &&
            companion_u5_task_watchdog_target_started(&g_u5_task_watchdog_target) &&
            !atomic_load_explicit(&g_cota_persistence_fault_latched, memory_order_acquire) &&
            g_cota_runtime.install.state == COMPANION_U5_COTA_INSTALL_IDLE &&
            !g_cota_runtime.install_faulted && !g_cota_runtime.install_admission_bound &&
            !g_cota_runtime.install_reset_pending && !g_cota_runtime.rollback_restricted &&
            !g_cota_runtime.rollback_reset_pending && !g_cota_runtime.admit_bound &&
            !g_cota_runtime.admit_read_pending;
        if (recovery_board) {
            companion_u5_cota_usb_recovery_step(
                &g_cota_snapshot_target, COMPANION_U5_USB_RECOVERY_FROM_SHA256, now_ms,
                local_trial_safe);
            const bool reset_required =
                g_cota_snapshot_target.usb_recovery_status == COMPANION_U5_USB_RECOVERY_RESET_REQUIRED;
            /* Let USB telemetry report confirmation before MCUboot reconciles the floor. */
            if (local_trial_safe && reset_required &&
                now_ms - g_cota_snapshot_target.usb_recovery_last_sample_at_ms >= 1200U) {
                NVIC_SystemReset();
            }
        }
#endif
        recover_s3_uart_receive(now_ms);
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
    }
#endif
    (void)companion_u5_s3_uart_adapter_heartbeat(&g_s3_uart_adapter, &heartbeat);
    links->s3_heartbeat = heartbeat;
    links->s3_network_available = heartbeat.verified;
    if (heartbeat.present) {
        g_u5_s3_heartbeat_present = 1U;
        g_u5_s3_heartbeat_verified = heartbeat.verified ? 1U : 0U;
        g_u5_s3_heartbeat_sequence = heartbeat.sequence;
        g_u5_s3_heartbeat_received_at_ms = heartbeat.received_at_ms;
    }
}

static bool abort_local_display_flush(void *context) {
    HAL_StatusTypeDef abort_status;
    (void)context;
    /* This path runs in the UI task only after a terminal DMA callback did
     * not arrive within
     * the port's bounded wait budget.  Do not release LVGL
     * until the peripheral transaction
     * is synchronously stopped. */
    /* Quarantine callbacks while the old transfer is being stopped. The
     * pending bits and NVIC requests are cleared below before another frame
     * can arm the shared SPI/DMA handle. */
    HAL_NVIC_DisableIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_DisableIRQ(SPI1_IRQn);
    g_u5_lcd_dma_armed = false;
    g_u5_lcd_dma_starting = true;
    abort_status = HAL_SPI_Abort(&hspi1);
    if (abort_status == HAL_BUSY) {
        /* SPI1 has one owner (the LVGL task). A stale HAL lock must not turn
         * a bounded DMA recovery into a permanent display wait. */
        hspi1.Lock = HAL_UNLOCKED;
        abort_status = HAL_SPI_Abort(&hspi1);
    }
    if (abort_status != HAL_OK) {
        /* HAL_SPI_Abort already attempts the normal DMA abort, but its timeout
         * result can leave the channel in ERROR. Reset the channel and clear
         * the request bits before publishing the terminal frame failure so a
         * later frame cannot share hardware with the timed-out transaction. */
        if (hspi1.hdmatx != NULL) {
            (void)HAL_DMA_Abort(hspi1.hdmatx);
            __HAL_DMA_DISABLE(hspi1.hdmatx);
            hspi1.hdmatx->State = HAL_DMA_STATE_READY;
            hspi1.hdmatx->ErrorCode = HAL_DMA_ERROR_NONE;
            hspi1.hdmatx->Lock = HAL_UNLOCKED;
        }
        CLEAR_BIT(hspi1.Instance->CFG1, SPI_CFG1_TXDMAEN | SPI_CFG1_RXDMAEN);
        __HAL_SPI_DISABLE(&hspi1);
        hspi1.State = HAL_SPI_STATE_READY;
        hspi1.Lock = HAL_UNLOCKED;
    }
    clear_local_display_irq_state();
    g_u5_lcd_dma_starting = false;
    g_u5_lcd_dma_transaction_id = 0U;
    __DMB();
    HAL_NVIC_EnableIRQ(GPDMA1_Channel0_IRQn);
    HAL_NVIC_EnableIRQ(SPI1_IRQn);
    companion_u5_ili9341_transport_complete(&g_ili9341);
    g_u5_lcd_dma_error_count++;
    g_u5_lcd_spi_error = 7U;
    return true;
}

static void queue_s3_uart_intent(const companion_safety_inputs_t *safety_inputs) {
    const companion_validation_context_t validation_context = {
        /* Software capability is present when the binding initialized; power,
         *
           authorization and sensor gates still decide whether motion starts. */
        .mobility_installed = g_u5_motion_binding.initialized,
        .home_configured = false,
    };
    uint8_t intent[COMPANION_UART_INTENT_FRAME_SIZE];
    size_t intent_length = 0U;
    companion_uart_movement_frame_t movement;

    if (safety_inputs == NULL || g_u5_runtime.has_pending_intent ||
        g_u5_runtime.pending_movement_present) {
        return;
    }
    if (companion_u5_s3_uart_adapter_take_movement(&g_s3_uart_adapter, &movement)) {
        (void)companion_u5_target_runtime_queue_movement(&g_u5_runtime, &movement,
                                                         &validation_context, safety_inputs);
    } else if (companion_u5_s3_uart_adapter_take_intent(&g_s3_uart_adapter, intent, sizeof(intent),
                                                        &intent_length)) {
        (void)companion_u5_target_runtime_queue_intent(&g_u5_runtime, intent, intent_length,
                                                       &validation_context, safety_inputs);
    }
}

static void queue_s3_uart_assistant_affect(void) {
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    companion_uart_assistant_affect_frame_t affect;
    uint32_t received_at_ms;

    if (g_assistant_affect_queue == NULL || !companion_u5_s3_uart_adapter_take_assistant_affect(
                                                &g_s3_uart_adapter, &affect, &received_at_ms)) {
        return;
    }
    companion_u5_assistant_affect_message_t message = {
        .affect = affect,
        .received_at_ms = received_at_ms,
    };
    if (xQueueOverwrite(g_assistant_affect_queue, &message) != pdPASS) {
        g_u5_runtime_task_fault = 1U;
        g_u5_runtime_failure_stage = 31U;
    }
#endif
}

static void queue_s3_uart_observation(void) {
    companion_observation_frame_t observation;

    if (g_u5_runtime.has_pending_observation) {
        return;
    }
    if (companion_u5_s3_uart_adapter_take_observation(&g_s3_uart_adapter, &observation)) {
        /* U5 revalidates source/kind, privacy, TTL, replay and profile
         * admission in task context. The observation has no action authority. */
        (void)companion_u5_target_runtime_queue_observation(&g_u5_runtime, &observation);
    }
}

static void queue_s3_uart_owner(uint32_t now_ms) {
    companion_uart_owner_provision_frame_t request;
    if (g_owner_result_pending || !companion_cota_runtime_application_available(&g_cota_runtime) ||
        companion_u5_pair_uart_busy()) {
        return;
    }
    if (companion_u5_s3_uart_adapter_take_owner(&g_s3_uart_adapter, &request)) {
        g_owner_result =
            companion_u5_target_runtime_provision_owner(&g_u5_runtime, &request, now_ms);
        g_owner_result_pending = true;
    }
}

static void service_local_pin_auth(uint32_t now_ms) {
    static uint32_t published_sequence;
    static companion_uart_pin_status_t published_status;
    companion_uart_pin_verify_frame_t request;
    companion_uart_pin_result_frame_t result;
    bool has_request;
    taskENTER_CRITICAL();
    has_request = g_local_pin_request_pending;
    request = g_local_pin_request;
    wipe_local_pin(g_local_pin_request.pin);
    g_local_pin_request_pending = false;
    taskEXIT_CRITICAL();
    const uint32_t sequence =
        atomic_load_explicit(&g_local_pin_active_sequence, memory_order_acquire);
    const uint32_t generation =
        atomic_load_explicit(&g_s3_uart_adapter.rx_discontinuity_sequence, memory_order_acquire);
    const bool available = companion_cota_runtime_application_available(&g_cota_runtime) &&
                           !companion_u5_pair_uart_busy();
    if (g_local_pin_auth.request.sequence != sequence)
        companion_u5_local_pin_auth_cancel(&g_local_pin_auth);
    if (has_request && sequence != 0U && request.sequence == sequence)
        companion_u5_local_pin_auth_begin(&g_local_pin_auth, sequence, request.pin,
                                          &g_u5_runtime.profile_emotion, now_ms, generation);
    wipe_local_pin(request.pin);
    companion_u5_local_pin_auth_poll(&g_local_pin_auth, &g_u5_runtime.profile_emotion, now_ms,
                                     generation, available);
    if (g_local_pin_auth.pending && !g_local_pin_auth.sent) {
        uint32_t word;
        const companion_cota_rng_result_t entropy = read_cota_rng_word(NULL, &word);
        if (entropy == COMPANION_COTA_RNG_WORD)
            companion_u5_local_pin_auth_add_entropy(&g_local_pin_auth, word);
        else if (entropy == COMPANION_COTA_RNG_FAILED)
            companion_u5_local_pin_auth_poll(&g_local_pin_auth, &g_u5_runtime.profile_emotion,
                                             now_ms, generation, false);
        if (companion_u5_local_pin_auth_request_ready(&g_local_pin_auth)) {
            uint8_t wire[COMPANION_UART_PIN_VERIFY_FRAME_SIZE];
            const size_t length =
                companion_uart_encode_pin_verify(&g_local_pin_auth.request, wire, sizeof(wire));
            if (length == sizeof(wire) &&
                companion_cota_runtime_queue(&g_cota_runtime, wire, length))
                companion_u5_local_pin_auth_mark_sent(&g_local_pin_auth);
            /* The bounded TX queue owns its copy until transmission completes. */
            volatile uint8_t *bytes = wire;
            for (size_t index = 0U; index < sizeof(wire); ++index)
                bytes[index] = 0U;
        }
    }
    if (companion_u5_s3_uart_adapter_take_pin_result(&g_s3_uart_adapter, &result)) {
        const uint32_t current_generation = atomic_load_explicit(
            &g_s3_uart_adapter.rx_discontinuity_sequence, memory_order_acquire);
        companion_u5_local_pin_auth_poll(&g_local_pin_auth, &g_u5_runtime.profile_emotion, now_ms,
                                         current_generation, available);
        (void)companion_u5_local_pin_auth_receive(&g_local_pin_auth, &result, now_ms);
    }
    if (sequence == 0U) {
        published_sequence = 0U;
    } else if (g_local_pin_auth.request.sequence == sequence && !g_local_pin_auth.pending &&
               (published_sequence != sequence || published_status != g_local_pin_auth.status)) {
        taskENTER_CRITICAL();
        g_local_pin_reply = (companion_u5_local_pin_reply_t){.sequence = sequence,
                                                             .status = g_local_pin_auth.status};
        g_local_pin_reply_pending = true;
        taskEXIT_CRITICAL();
        published_sequence = sequence;
        published_status = g_local_pin_auth.status;
    }
}

/* One acquisition callback owns all physical reads for a runtime period. It
 * writes both outputs completely or returns false; the acquisition runtime
 * publishes them together so context/safety never see a mixed-age sample. */
static bool read_local_power_sample(void *context, uint32_t now_ms,
                                    companion_u5_power_input_t *sample) {
    (void)context;
    if (!g_u5_power_adc_target_ready) {
        if (sample != NULL) {
            *sample = (companion_u5_power_input_t){0};
        }
        return false;
    }
    return companion_u5_power_adc_target_read(&g_u5_power_adc_target, now_ms, sample);
}

static bool acquire_local_peripherals(void *context, uint32_t now_ms,
                                      companion_u5_sensor_snapshot_t *sensors,
                                      companion_u5_link_snapshot_t *links) {
    if (sensors == NULL || links == NULL) {
        return false;
    }
    *sensors = (companion_u5_sensor_snapshot_t){
        .tof_valid = false,
        .tof_clear = false,
        .imu_valid = false,
        .imu_stable = false,
        .stop_requested = false,
        .environment = {.valid = false},
        .power = {.sample_valid = false},
        .camera_privacy_state = COMPANION_PHYSICAL_RESOURCE_DISABLED,
        .microphone_privacy_state = COMPANION_PHYSICAL_RESOURCE_DISABLED,
    };
    (void)companion_u5_power_adc_adapter_read((const companion_u5_power_adc_adapter_t *)context,
                                              now_ms, &sensors->power);
    *links = (companion_u5_link_snapshot_t){0};
    project_local_mpu6050(now_ms, sensors);
    project_local_vl53l1x(now_ms, sensors);
    if (g_dht22_available) {
        companion_u5_dht22_sample_t sample;
        if (companion_u5_dht22_target_backend_read(&g_dht22_target_backend, now_ms * 1000U,
                                                   &sample)) {
            sensors->environment = (companion_environment_sample_t){
                .valid = sample.valid,
                .temperature_centi_c = sample.temperature_centi_c,
                .humidity_centipercent = sample.humidity_centipercent,
            };
            g_u5_dht22_valid = sample.valid ? 1U : 0U;
            g_u5_dht22_temperature_centi_c = sample.temperature_centi_c;
            g_u5_dht22_humidity_centipercent = sample.humidity_centipercent;
        } else {
            g_u5_dht22_valid = 0U;
        }
    } else {
        g_u5_dht22_valid = 0U;
    }
    refresh_s3_uart_link(now_ms, links);
    links->esp12f_observed = refresh_esp12f_link(now_ms, links);
    return true;
}

/* Converts one complete, freshness-checked acquisition snapshot into the
 * runtime and safety inputs. This function performs no peripheral I/O. */
static bool read_local_input(void *context, uint32_t now_ms, companion_u5_runtime_input_t *input,
                             companion_safety_inputs_t *safety_inputs) {
    static const companion_u5_sensor_snapshot_config_t snapshot_config = {
        .environment_config = {.temperature_min_centi_c = -4000,
                               .temperature_max_centi_c = 8500,
                               .humidity_min_centipercent = 0U,
                               .humidity_max_centipercent = 10000U},
    };
    companion_u5_sensor_snapshot_t sensors;
    companion_u5_link_snapshot_t links = {0};
    companion_u5_s3_link_supervisor_t s3_link_preview;
    companion_u5_s3_link_result_t s3_link;
    uint32_t acquisition_sequence = 0U;
    uint32_t acquisition_started_tick;
    bool acquisition_ok;

    (void)context;
    if (!g_u5_sensor_acquisition_ready) {
        g_u5_runtime_failure_stage = 1U;
        return false;
    }
    acquisition_started_tick = HAL_GetTick();
    acquisition_ok = companion_u5_sensor_acquisition_runtime_step(&g_u5_sensor_acquisition, now_ms);
    record_target_stage_ticks(&g_u5_sensor_acquisition_ticks_last,
                              &g_u5_sensor_acquisition_ticks_max, acquisition_started_tick,
                              HAL_GetTick());
    if (!acquisition_ok) {
        g_u5_runtime_failure_stage = 2U;
        return false;
    }
    g_u5_source_valid_mask = 0U;
    for (companion_u5_sensor_source_t source = COMPANION_U5_SENSOR_SOURCE_DHT22;
         source < COMPANION_U5_SENSOR_SOURCE_COUNT; ++source) {
        companion_u5_sensor_source_metrics_t metrics;
        if (!companion_u5_sensor_acquisition_runtime_get_source_metrics(&g_u5_sensor_acquisition,
                                                                        source, now_ms, &metrics)) {
            continue;
        }
        g_u5_source_failures[source] = metrics.sample_failures;
        g_u5_source_age_ms[source] = metrics.sample_age_ms;
        if (metrics.valid) {
            g_u5_source_valid_mask |= (1UL << source);
        }
    }
    if (!companion_u5_sensor_acquisition_runtime_read(&g_u5_sensor_acquisition, now_ms, &sensors,
                                                      &links, &acquisition_sequence)) {
        g_u5_runtime_failure_stage = 3U;
        return false;
    }
    (void)acquisition_sequence;
    /* Preview this snapshot without consuming its sequence before the coordinator. */
    s3_link_preview = g_u5_runtime.coordinator.s3_link_state;
    s3_link = companion_u5_s3_link_supervise(&s3_link_preview, &links.s3_heartbeat, now_ms);
    {
        const companion_u5_movement_fault_input_t fault_input = {
            .sensor_valid = sensors.tof_valid && sensors.imu_valid,
            .link_valid = s3_link.healthy,
            .power_valid = sensors.power.sample_valid,
            .high_load_allowed = sensors.power.sample_valid &&
                                 sensors.power.battery_per_mille >= 200U &&
                                 !sensors.power.thermal_trip && !sensors.power.overcurrent_trip,
            .command_timed_out = false,
            .emergency_stop = false};
        g_u5_motion_power = companion_u5_power_evaluate(&sensors.power);
        g_u5_motion_fault = fault_input;
        const companion_u5_movement_fault_t movement_fault =
            companion_u5_movement_fault_evaluate(&fault_input);
        g_u5_movement_fault = (uint32_t)movement_fault;
    }
    if (!companion_u5_sensor_snapshot_build(&snapshot_config, &sensors, &links, now_ms, input,
                                            safety_inputs)) {
        g_u5_runtime_failure_stage = 4U;
        return false;
    }
    safety_inputs->heartbeat_present = s3_link.healthy;
    g_u5_uplink_telemetry = companion_u5_sensor_snapshot_to_telemetry(
        &sensors, input->safety_state, 1U, links.esp12f_observed, links.esp12f_network_available);
    g_u5_uplink_telemetry_valid = g_u5_uplink_telemetry.sequence != 0U;
    queue_s3_uart_intent(safety_inputs);
    queue_s3_uart_assistant_affect();
    queue_s3_uart_observation();
    queue_s3_uart_owner(now_ms);
    service_local_pin_auth(now_ms);
    if (g_u5_lvgl_handler_exits != g_cota_ui_handler_seen) {
        g_cota_ui_handler_seen = g_u5_lvgl_handler_exits;
        g_cota_ui_service_at_ms = now_ms;
    }
    if (g_u5_task_watchdog_target.refreshes != g_cota_watchdog_refresh_seen) {
        g_cota_watchdog_refresh_seen = g_u5_task_watchdog_target.refreshes;
        g_cota_watchdog_service_at_ms = now_ms;
    }
    if (!g_cota_health_target.baseline_frozen) {
        (void)companion_u5_cota_health_target_observe_baseline(&g_cota_health_target, now_ms);
    }
    return true;
}

/* W25Q128 erase/program/verify operations are isolated from the 20-ms
 * acquisition and safety
 * loop. The static low-priority worker retains the
 * existing atomic commit and retry semantics
 * without extending runtime work. */
static void u5_fault_publisher_lock(void *context) {
    (void)context;
    vTaskSuspendAll();
}

static void u5_fault_publisher_unlock(void *context) {
    (void)context;
    (void)xTaskResumeAll();
}

#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING == 1
static bool cota_first_trust_effect_allowed(void *context) {
    return cota_install_stable_power(context) && cota_install_safety_ok(context) &&
           g_cota_admission_target.status == COMPANION_U5_COTA_TARGET_TRUST_UNAVAILABLE &&
           !g_cota_runtime.admit_bound;
}

static void service_cota_first_trust(void) {
    static bool attempted;
    if (attempted || !cota_install_stable_power(NULL) || !cota_install_safety_ok(NULL))
        return;
    attempted = true;
    const companion_u5_cota_trust_commission_result_t result =
        companion_u5_cota_trust_commission_target(cota_first_trust_effect_allowed, NULL);
    if (result == COMPANION_U5_COTA_TRUST_COMMISSION_PROGRAMMED &&
        cota_first_trust_effect_allowed(NULL)) {
        NVIC_SystemReset();
    } else if (result != COMPANION_U5_COTA_TRUST_COMMISSION_PRESENT) {
        atomic_store_explicit(&g_cota_persistence_fault_latched, true, memory_order_release);
    }
    /* One immutable per-boot publication from the existing low-priority owner.
     * UART ownership stays with the existing coalesced telemetry sender. */
    if (companion_u5_cota_trust_commission_target_observe(&g_cota_commission_observation, result)) {
        atomic_store_explicit(&g_cota_commission_observation_ready, true, memory_order_release);
    }
}
#endif

static bool run_u5_fault_persistence_task(void *context, uint32_t now_ms) {
    companion_u5_pair_uart_poll(now_ms);
#if COMPANION_U5_COTA_FIRST_TRUST_COMMISSIONING == 1
    service_cota_first_trust();
#endif
#if COMPANION_U5_USB_DESKTOP_TOF == 1
    service_usb_desktop_tof(now_ms);
#endif
    companion_u5_movement_fault_t persistence_fault;
    const companion_u5_movement_fault_t movement_fault =
        (companion_u5_movement_fault_t)g_u5_movement_fault;
    bool movement_attempt;
    bool persistence_ok = true;
    (void)context;
    if (atomic_load_explicit(&g_u5_fault_storage_retry_pending, memory_order_acquire) &&
        (int32_t)(now_ms - g_u5_fault_storage_retry_at_ms) < 0)
        return true;
    movement_attempt = companion_u5_fault_persistence_retry_take_due(
        &g_u5_fault_persistence_retry, movement_fault, now_ms, &persistence_fault);
    if (movement_attempt && !companion_u5_runtime_fault_publish_movement(
                                &g_u5_fault_publisher, persistence_fault, now_ms)) {
        persistence_ok = false;
    }
    if (persistence_ok &&
        !companion_u5_runtime_fault_publisher_storage_dirty(&g_u5_fault_publisher)) {
        if (movement_attempt)
            companion_u5_fault_persistence_retry_record(&g_u5_fault_persistence_retry,
                                                        persistence_fault, now_ms, true);
        atomic_store_explicit(&g_cota_persistence_service_at_ms, now_ms, memory_order_release);
        return true;
    }
    {
        const uint32_t persistence_started_tick = HAL_GetTick();
        const uint32_t persistence_ui_cycles = g_u5_ui_task_cycles;
        increment_runtime_counter(&g_u5_fault_persistence_attempts);
        if (persistence_ok)
            persistence_ok =
                companion_u5_runtime_fault_publisher_flush_storage(&g_u5_fault_publisher);
        record_target_stage_ticks(&g_u5_fault_persistence_ticks_last,
                                  &g_u5_fault_persistence_ticks_max, persistence_started_tick,
                                  HAL_GetTick());
        {
            const uint32_t ui_cycles_during_persistence =
                g_u5_ui_task_cycles - persistence_ui_cycles;
            g_u5_fault_persistence_ui_cycles_last = ui_cycles_during_persistence;
            if (ui_cycles_during_persistence > g_u5_fault_persistence_ui_cycles_max)
                g_u5_fault_persistence_ui_cycles_max = ui_cycles_during_persistence;
        }
        if (movement_attempt)
            companion_u5_fault_persistence_retry_record(&g_u5_fault_persistence_retry,
                                                        persistence_fault, now_ms, persistence_ok);
        if (!persistence_ok) {
            increment_runtime_counter(&g_u5_fault_persistence_failures);
            atomic_store_explicit(&g_cota_persistence_fault_latched, true, memory_order_release);
            atomic_store_explicit(&g_u5_fault_storage_retry_pending, true, memory_order_release);
            g_u5_fault_storage_retry_at_ms = now_ms + 1000U;
            g_u5_runtime_task_fault = 1U;
            g_u5_runtime_failure_stage = 7U;
        } else {
            atomic_store_explicit(&g_u5_fault_storage_retry_pending, false, memory_order_release);
            atomic_store_explicit(&g_cota_persistence_service_at_ms, now_ms, memory_order_release);
        }
    }
    return true;
}

/* USER CODE END 0 */

/**
 * @brief  The application entry point.
 * @retval int
 */
int main(void) {
    /* USER CODE BEGIN 1 */

    /* USER CODE END 1 */

    /* MCU Configuration--------------------------------------------------------*/

    /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
    HAL_Init();

    /* USER CODE BEGIN Init */
    enable_cycle_counter();
    companion_u5_runtime_telemetry_tx_init(&g_u5_telemetry_tx);

    /* USER CODE END Init */

    /* Configure the System Power */
    SystemPower_Config();

    /* Configure the system clock */
    SystemClock_Config();

    /* USER CODE BEGIN SysInit */

    /* USER CODE END SysInit */

    /* Start diagnostics before the remaining peripheral initializers can
     * block or fail-stop, then retain monotonic checkpoints for boot triage. */
    g_u5_boot_stage = 1U;
    MX_GPIO_Init();
    MX_USART1_UART_Init();
    HAL_NVIC_SetPriority(USART1_IRQn, 7U, 0U);
    ensure_u5_runtime_telemetry_irq();
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_boot_stage = 2U;
    MX_GPDMA1_Init();
    g_u5_boot_stage = 3U;
    MX_ICACHE_Init();
    g_u5_boot_stage = 4U;
    MX_SPI1_Init();
    g_u5_boot_stage = 5U;
    MX_OCTOSPI1_Init();
    g_u5_boot_stage = 6U;
    MX_I2C1_Init();
    g_u5_boot_stage = 7U;
    MX_I2C2_Init();
    g_u5_boot_stage = 8U;
    initialize_pca9685_output();
    g_u5_boot_stage = 9U;
    MX_USART3_UART_Init();
    g_u5_boot_stage = 10U;
    MX_UART5_Init();
    g_u5_boot_stage = 11U;
    /* USER CODE BEGIN 2 */
    companion_u5_fault_log_init(&g_u5_fault_log);
    companion_u5_fault_persistence_retry_init(&g_u5_fault_persistence_retry);
    if (!companion_u5_runtime_fault_publisher_init(&g_u5_fault_publisher, &g_u5_fault_log) ||
        !companion_u5_runtime_fault_publisher_enable_deferred_storage(
            &g_u5_fault_publisher, u5_fault_publisher_lock, u5_fault_publisher_unlock, NULL)) {
        g_u5_runtime_task_fault = 1U;
    }
    HAL_NVIC_SetPriority(USART3_IRQn, 6U, 0U);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
    HAL_NVIC_SetPriority(UART5_IRQn, 6U, 0U);
    HAL_NVIC_EnableIRQ(UART5_IRQn);
    /* Keep a full-state startup checkpoint after the other UART owners start. */
    g_u5_boot_stage = 20U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_boot_stage = 101U;
    {
        static const companion_u5_dht22_target_bus_t dht22_bus = {
            .context = NULL,
            .set_output = dht22_set_output,
            .set_input = dht22_set_input,
            .read_level = dht22_read_level,
            .delay_us = dht22_delay_us,
            .micros = dht22_micros,
            .enter_capture_critical = dht22_enter_capture_critical,
            .exit_capture_critical = dht22_exit_capture_critical,
        };
        g_dht22_available =
            companion_u5_dht22_target_backend_init(&g_dht22_target_backend, &dht22_bus);
    }
    g_u5_boot_stage = 102U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    /* ToF discovery is performed after LCD startup; its real I2C1 binding is
     * retained, but
     * an absent sensor cannot prevent the display from booting. */
    g_u5_boot_stage = 103U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_boot_stage = 105U;
    /* The real MPU6050 bus binding is attached after LCD/LVGL startup. */
    g_u5_boot_stage = 106U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_boot_stage = 107U;
    companion_u5_s3_uart_adapter_init(&g_s3_uart_adapter);
    (void)companion_cota_runtime_init(&g_cota_runtime, &g_s3_uart_adapter, read_cota_rng_word,
                                      start_cota_tx, NULL);
    if (!companion_cota_runtime_bind_pair_record(&g_cota_runtime,
                                                 companion_u5_cota_pair_record_target_read, NULL)) {
        g_u5_runtime_task_fault = 1U;
    }
#if COMPANION_U5_COTA_INSTALL_ENABLED == 1
    {
        companion_u5_cota_install_owner_config_t install_config;
        const companion_u5_cota_install_target_config_t install_target_config = {
            .stable_power = cota_install_stable_power,
            .safety_ok = cota_install_safety_ok,
            .facts_context = NULL,
            .snapshot = &g_cota_snapshot_target,
        };
        if (!companion_u5_cota_install_target_init(&g_cota_install_target, &install_target_config,
                                                   &install_config) ||
            !companion_cota_runtime_bind_install(&g_cota_runtime, &install_config)) {
            g_u5_runtime_task_fault = 1U;
        } else {
            const companion_cota_runtime_trust_config_t trust_config = {
                .storage = companion_u5_cota_trust_target_storage(),
                .effect_allowed = cota_trust_effect_allowed,
                .peer_authenticated = companion_cota_runtime_trust_peer_authenticated,
                .context = &g_cota_runtime,
            };
            if (!companion_cota_runtime_bind_trust(&g_cota_runtime, &trust_config)) {
                g_u5_runtime_task_fault = 1U;
            }
        }
    }
#endif
    initialize_cota_admission_target();
    (void)start_s3_uart_dma();
    companion_esp12f_at_transport_init(&g_esp12f_at_transport, send_esp12f_at, NULL, 250U, 2U);
    {
        const uint32_t now_ms = HAL_GetTick();
        (void)companion_esp12f_at_transport_start(&g_esp12f_at_transport, now_ms);
        g_esp12f_next_status_query_ms = now_ms + COMPANION_U5_ESP12F_STATUS_QUERY_PERIOD_MS;
    }
    (void)arm_esp12f_uart_rx();
    g_u5_boot_stage = 108U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_boot_stage = 109U;
    /* The board schematic routes the LCD backlight enable to PB10. Keep it
     * asserted before the controller reset so a successful init is visible. */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_10, GPIO_PIN_SET);
    g_u5_boot_stage = 110U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_lcd_backlight_enabled = 1U;
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    pre_scheduler_delay_ms(1U);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_RESET);
    pre_scheduler_delay_ms(80U);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    /* FT6336 requires a settling interval after reset release.  The
     * board's reference LVGL
     * controller requires the datasheet Trsi interval before the first I2C
     * transaction;
     * shorter delays can leave it in a repeated recovery loop. */
    pre_scheduler_delay_ms(COMPANION_U5_TOUCH_RESET_SETTLE_MS);
    companion_u5_ft6336_init(&g_ft6336, read_local_touch_registers, NULL);
    companion_u5_ft6336_set_recovery(&g_ft6336, recover_local_touch_controller);
    companion_u5_touch_recovery_init(&g_touch_recovery, 10U, COMPANION_U5_TOUCH_RESET_SETTLE_MS);
    companion_u5_ili9341_transport_init(&g_ili9341, set_local_display_data_mode,
                                        write_local_display_blocking, start_local_display_dma,
                                        NULL);
    g_u5_boot_stage = 120U;
    emit_u5_runtime_telemetry(HAL_GetTick());
    if (!companion_u5_ili9341_initialize(&g_ili9341, delay_local_display)) {
        g_u5_ui_runtime_fault = true;
        g_u5_lcd_spi_error = 1U;
    } else {
        g_u5_lcd_init_complete = 1U;
    }
#if defined(COMPANION_LVGL_AVAILABLE) && COMPANION_LVGL_AVAILABLE
    lv_init();
#endif
    companion_u5_lvgl_gesture_input_init(&g_u5_gesture_input);
    companion_u5_ui_game_controller_init(&g_u5_ui_game_controller);
    if (!companion_u5_lvgl_target_port_init(&g_u5_lvgl_port, start_local_display_flush, NULL,
                                            COMPANION_U5_TOUCH_ROTATION_90) ||
        !companion_u5_lvgl_binding_startup(&g_u5_lvgl) ||
        !companion_u5_lvgl_target_view_init(&g_u5_lvgl_view)) {
        g_u5_ui_runtime_fault = true;
    }
    companion_u5_lvgl_target_port_set_abort(&g_u5_lvgl_port, abort_local_display_flush, NULL);
    companion_u5_lvgl_target_port_set_wait_hooks(&g_u5_lvgl_port, read_local_display_wait_clock,
                                                 yield_local_display_wait, NULL);
    /* Keep the read-only face and status gesture usable while the first
     * hardware sample is
     * pending. Unknown facts remain visibly unknown. */
    companion_u5_lvgl_ui_bootstrap(&g_u5_lvgl.ui);
    (void)companion_u5_lvgl_target_view_update(&g_u5_lvgl_view, &g_u5_lvgl.ui.frame);
    g_u5_boot_stage = 104U;
    {
        static const companion_u5_vl53l1x_target_config_t tof_config = {
            .tof =
                {
                    .minimum_distance_mm = 20U,
                    .maximum_distance_mm = 4000U,
                    .maximum_transaction_ms = COMPANION_U5_VL53L1X_RUNTIME_TRANSACTION_MS,
                },
            .xshut_low_delay_ms = 10U,
            .boot_delay_ms = 100U,
            .i2c_timeout_ms = COMPANION_U5_USB_DESKTOP_TOF ? 20U : 100U,
        };

        /* Configuration is hardware-free.  Its XSHUT/I2C boot transaction is
         * deliberately deferred to the runtime task, where the HAL polling
         * timeout has a live tick source and an absent ToF cannot trap
         * startup before UI/telemetry are available. */
        g_vl53l1x_available =
            companion_u5_vl53l1x_hal_backend_init(&g_vl53l1x_target_backend, &tof_config);
        g_vl53l1x_available = false;
    }
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_boot_stage = 105U;
    {
        static const companion_u5_mpu6050_target_bus_t mpu6050_bus = {
            .context = NULL,
            .write_register = write_local_mpu6050_register,
            .read_registers = read_local_mpu6050_registers,
            .delay_ms = delay_local_mpu6050,
        };
        static const companion_u5_imu_config_t mpu6050_motion_config = {
            .acceleration_min_mg = 800,
            .acceleration_max_mg = 1200,
            .maximum_gyro_rate_mdps = 2000000,
            .maximum_sample_age_ms = 100U,
        };

        g_mpu6050_available =
            companion_u5_mpu6050_motion_init(&g_mpu6050_motion_adapter, &mpu6050_motion_config) ==
                COMPANION_U5_IMU_RESULT_OK &&
            companion_u5_mpu6050_target_backend_init(&g_mpu6050_target_backend, &mpu6050_bus) &&
            companion_u5_mpu6050_motion_set_identity(&g_mpu6050_motion_adapter, true) ==
                COMPANION_U5_IMU_RESULT_OK;
    }
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    g_u5_sensor_acquisition_ready =
        companion_u5_power_adc_adapter_init(&g_u5_power_adc, read_local_power_sample, NULL) &&
        companion_u5_sensor_acquisition_runtime_init(
            &g_u5_sensor_acquisition, acquire_local_peripherals, &g_u5_power_adc, 100U);
    g_u5_boot_stage = 130U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    if (!g_u5_sensor_acquisition_ready) {
        g_u5_ui_runtime_fault = true;
    }
    companion_u5_lvgl_binding_set_authorization(&g_u5_lvgl, read_local_authorization(),
                                                HAL_GetTick());
    g_u5_boot_stage = 133U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    if (!companion_u5_target_runtime_init(&g_u5_runtime, read_local_input, queue_u5_output, NULL)) {
        g_u5_ui_runtime_fault = true;
    }
    g_u5_boot_stage = 131U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    if (!companion_u5_target_runtime_bind_fault_publisher(&g_u5_runtime, &g_u5_fault_publisher)) {
        g_u5_runtime_task_fault = 1U;
        g_u5_runtime_failure_stage = 6U;
    }
    g_u5_boot_stage = 134U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    /* Profile persistence is optional for the display/runtime safety path.
     * A missing or
     * unresponsive internal-Flash journal must be surfaced as a
     * runtime persistence fault,
     * but must not trap the MCU in Error_Handler
     * before LVGL and diagnostic telemetry can
     * start. */
    if (!companion_u5_profile_flash_backend_init(&g_u5_profile_journal) ||
        !companion_u5_target_runtime_bind_profile_journal(&g_u5_runtime, &g_u5_profile_journal)) {
        g_u5_runtime_task_fault = 1U;
        g_u5_runtime_failure_stage = 5U;
    }
    g_u5_boot_stage = 135U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    if (!companion_u5_freertos_runtime_init(&g_u5_freertos) ||
        !companion_u5_freertos_runtime_bind(&g_u5_freertos, run_u5_runtime_task, run_u5_ui_task,
                                            NULL) ||
        !companion_u5_freertos_runtime_bind_persistence(&g_u5_freertos,
                                                        run_u5_fault_persistence_task) ||
        !companion_u5_task_watchdog_target_init(
            &g_u5_task_watchdog_target,
            &(const companion_u5_task_watchdog_target_config_t){
                .reload = 999U, .prescaler = 3U, .maximum_configuration_polls = 10U}) ||
        !companion_u5_freertos_runtime_bind_watchdog(&g_u5_freertos,
                                                     companion_u5_task_watchdog_target_refresh,
                                                     &g_u5_task_watchdog_target)) {
        g_u5_ui_runtime_fault = true;
    }
    g_u5_boot_stage = 132U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
    /* All peripheral discovery above is complete and no pre-scheduler path
     * will take a

     * * blocking mutex. From this point I2C1 is task-serialized. */
    g_i2c1_mutex = xSemaphoreCreateMutexStatic(&g_i2c1_mutex_storage);
    if (g_i2c1_mutex == NULL) {
        g_u5_ui_runtime_fault = true;
    }
    g_i2c1_lock_enabled = true;
    g_assistant_affect_queue =
        xQueueCreateStatic(1U, sizeof(companion_u5_assistant_affect_message_t),
                           g_assistant_affect_queue_buffer, &g_assistant_affect_queue_storage);
    if (g_assistant_affect_queue == NULL) {
        g_u5_runtime_task_fault = 1U;
        g_u5_runtime_failure_stage = 31U;
    }
#endif
    if (!companion_u5_i2c1_recovery_init(&g_i2c1_recovery,
                                         &(const companion_u5_i2c1_recovery_config_t){
                                             HAL_I2C_ERROR_TIMEOUT, 1000U, 30000U, 2U, 3U})) {
        g_u5_runtime_task_fault = 1U;
    }
    g_u5_boot_stage = 136U;
    emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());
    if (g_u5_ui_runtime_fault) {
        Error_Handler();
    }
    if (!companion_u5_freertos_runtime_start(&g_u5_freertos)) {
        /* A scheduler start failure must not turn a valid LCD initialization
         * into a permanent black screen. Keep the safety/runtime fault
         * latched, then service the same bounded callbacks cooperatively so
         * the display and diagnostics remain observable. */
        g_u5_runtime_task_fault = 1U;
        if (g_u5_runtime_failure_stage == 0U) {
            g_u5_runtime_failure_stage = 30U;
        }
        for (;;) {
            const uint32_t now_ms = HAL_GetTick();
            /* Keep the display responsive even when a peripheral-backed
             * runtime step is the reason the kernel could not start. */
            (void)run_u5_ui_task(NULL, now_ms);
            /* Motion remains fail-closed in this degraded mode. Runtime
             * acquisition is intentionally not retried because it may touch
             * an absent bus device and starve the UI again. */
            pre_scheduler_delay_ms(COMPANION_U5_UI_PERIOD_MS);
        }
    }

    /* USER CODE END 2 */

    /* Infinite loop */
    /* USER CODE BEGIN WHILE */
    while (1) {
        /* USER CODE END WHILE */

        /* USER CODE BEGIN 3 */
    }
    /* USER CODE END 3 */
}

/**
 * @brief System Clock Configuration
 * @retval None
 */
void SystemClock_Config(void) {
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    /** Configure the main internal regulator output voltage
     */
    if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK) {
        Error_Handler();
    }

    /** Initializes the CPU, AHB and APB buses clocks
     */
    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_MSI;
    RCC_OscInitStruct.MSIState = RCC_MSI_ON;
    RCC_OscInitStruct.MSICalibrationValue = RCC_MSICALIBRATION_DEFAULT;
    RCC_OscInitStruct.MSIClockRange = RCC_MSIRANGE_0;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_MSI;
    RCC_OscInitStruct.PLL.PLLMBOOST = RCC_PLLMBOOST_DIV4;
    RCC_OscInitStruct.PLL.PLLM = 3;
    RCC_OscInitStruct.PLL.PLLN = 10;
    RCC_OscInitStruct.PLL.PLLP = 2;
    RCC_OscInitStruct.PLL.PLLQ = 2;
    RCC_OscInitStruct.PLL.PLLR = 1;
    RCC_OscInitStruct.PLL.PLLRGE = RCC_PLLVCIRANGE_1;
    RCC_OscInitStruct.PLL.PLLFRACN = 0;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        Error_Handler();
    }

    /** Initializes the CPU, AHB and APB buses clocks
     */
    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                                  RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_PCLK3;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
    RCC_ClkInitStruct.APB3CLKDivider = RCC_HCLK_DIV1;

    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK) {
        Error_Handler();
    }
}

/**
 * @brief Power Configuration
 * @retval None
 */
static void SystemPower_Config(void) {

    /*
     * Disable the internal Pull-Up in Dead Battery pins of UCPD peripheral
     */
    HAL_PWREx_DisableUCPDDeadBattery();
    /* USER CODE BEGIN PWR */
    /* USER CODE END PWR */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
 * @brief  This function is executed in case of error occurrence.
 * @retval None
 */
void Error_Handler(void) {
    /* USER CODE BEGIN Error_Handler_Debug */
    /* User can add his own implementation to report the HAL error return state */
    g_u5_runtime_task_fault = 1U;
    g_u5_runtime_failure_stage =
        companion_u5_fatal_fault_stage(COMPANION_U5_FATAL_FAULT_ERROR_HANDLER);
    __disable_irq();
    /* A scheduler-owned target must never fall back to an application loop. */
    for (;;) {
        __WFI();
    }
    /* USER CODE END Error_Handler_Debug */
}

#ifdef USE_FULL_ASSERT
/**
 * @brief  Reports the name of the source file and the source line number
 *         where the assert_param error has occurred.
 * @param  file: pointer to the source file name
 * @param  line: assert_param error line source number
 * @retval None
 */
void assert_failed(uint8_t *file, uint32_t line) {
    /* USER CODE BEGIN 6 */
    /* User can add his own implementation to report the file name and line number,
       ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
    /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
