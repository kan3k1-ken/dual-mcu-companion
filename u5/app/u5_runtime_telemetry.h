#ifndef COMPANION_U5_RUNTIME_TELEMETRY_H
#define COMPANION_U5_RUNTIME_TELEMETRY_H

#include <stddef.h>
#include <stdint.h>
#include "u5_actuator_task.h"
#include "u5_cota_commission_observation.h"

#define COMPANION_U5_RUNTIME_TELEMETRY_LINE_CAPACITY 8192U
#define COMPANION_U5_RUNTIME_SOURCE_COUNT 6U
#define COMPANION_U5_RUNTIME_UI_PAGE_COUNT 6U
#define COMPANION_U5_RUNTIME_UI_DIRTY_COUNT 6U

typedef struct {
    uint32_t timestamp_ms;
    uint32_t boot_stage;
    uint32_t scheduler_ready;
    uint32_t runtime_task_cycles;
    uint32_t ui_task_cycles;
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
    uint32_t usb_recovery_state;
    uint32_t usb_recovery_counter;
    uint32_t usb_recovery_floor;
    uint8_t usb_recovery_sha256[32];
#endif
    uint32_t runtime_stack_min_free_words;
    uint32_t ui_stack_min_free_words;
    uint32_t persistence_stack_min_free_words;
    uint32_t runtime_deadline_misses;
    uint32_t ui_deadline_misses;
    /* Last miss: start, step, handler, DMA-wait ms, release lateness, work,
     * completion. Tick
     * values use the existing scheduler tick units. */
    uint32_t ui_deadline_trace[7U];
    uint32_t runtime_work_ticks_last;
    uint32_t runtime_work_ticks_max;
    uint32_t ui_work_ticks_last;
    uint32_t ui_work_ticks_max;
    uint32_t runtime_release_lateness_ticks_last;
    uint32_t runtime_release_lateness_ticks_max;
    uint32_t ui_release_lateness_ticks_last;
    uint32_t ui_release_lateness_ticks_max;
    uint32_t runtime_work_overrun_ticks_last;
    uint32_t runtime_work_overrun_ticks_max;
    uint32_t ui_work_overrun_ticks_last;
    uint32_t ui_work_overrun_ticks_max;
    uint32_t runtime_target_step_ticks_last;
    uint32_t runtime_target_step_ticks_max;
    uint32_t runtime_motion_binding_ticks_last;
    uint32_t runtime_motion_binding_ticks_max;
    uint32_t runtime_pre_target_ticks_last;
    uint32_t runtime_pre_target_ticks_max;
    uint32_t runtime_peripheral_init_ticks_last;
    uint32_t runtime_peripheral_init_ticks_max;
    uint32_t runtime_recovery_service_ticks_last;
    uint32_t runtime_recovery_service_ticks_max;
    uint32_t runtime_tof_boot_ticks_last;
    uint32_t runtime_tof_boot_ticks_max;
    uint32_t runtime_pca9685_attach_ticks_last;
    uint32_t runtime_pca9685_attach_ticks_max;
    uint32_t runtime_power_adc_init_ticks_last;
    uint32_t runtime_power_adc_init_ticks_max;
    uint32_t runtime_storage_init_ticks_last;
    uint32_t runtime_storage_init_ticks_max;
    uint32_t lvgl_handler_ticks_last;
    uint32_t lvgl_handler_ticks_max;
    uint32_t sensor_acquisition_ticks_last;
    uint32_t sensor_acquisition_ticks_max;
    uint32_t ui_telemetry_ticks_last;
    uint32_t ui_telemetry_ticks_max;
    uint32_t watchdog_started;
    uint32_t watchdog_refreshes;
    uint32_t watchdog_starvations;
    uint32_t watchdog_initialization_failures;
    uint32_t watchdog_target_state;
    uint32_t watchdog_configuration_polls;
    uint32_t watchdog_failure_state;
    uint32_t lvgl_handler_entries;
    uint32_t lvgl_handler_exits;
    uint32_t touch_samples;
    uint32_t touch_read_current;
    uint32_t touch_read_failed;
    uint32_t touch_transport_failures;
    uint32_t touch_semantic_rejections;
    uint32_t touch_irq_callbacks;
    uint32_t touch_samples_irq;
    uint32_t touch_samples_gesture;
    uint32_t touch_samples_idle_probe;
    uint32_t touch_lock_timeouts;
    uint32_t touch_hal_timeouts;
    uint32_t touch_hal_nacks;
    uint32_t touch_hal_bus_errors;
    uint32_t touch_hal_arbitration_lost;
    uint32_t touch_hal_overruns;
    uint32_t touch_hal_other_errors;
    uint32_t touch_last_hal_error;
    uint32_t touch_recovery_suppressions;
    uint32_t touch_recovery_requests;
    uint32_t touch_recovery_completions;
    uint32_t touch_recovery_active;
    uint32_t touch_recovery_state;
    uint32_t touch_recovery_bus_owned;
    uint32_t touch_raw_pressed;
    uint32_t touch_raw_x;
    uint32_t touch_raw_y;
    uint32_t touch_logical_pressed;
    uint32_t touch_logical_x;
    uint32_t touch_logical_y;
    uint32_t touch_gesture_active;
    uint32_t i2c1_first_timeout_source;
    uint32_t i2c1_first_timeout_elapsed_ms;
    uint32_t i2c1_first_timeout_scl_high;
    uint32_t i2c1_first_timeout_sda_high;
    uint32_t i2c1_first_timeout_isr;
    uint32_t i2c1_error;
    uint32_t i2c1_state;
    uint32_t i2c2_error;
    uint32_t i2c2_state;
    uint32_t touch_gesture_events_generated;
    uint32_t touch_gesture_events_queued;
    uint32_t touch_gesture_events_coalesced;
    uint32_t touch_view_events;
    uint32_t touch_events_accepted;
    uint32_t touch_events_rejected;
    uint32_t lcd_init_complete;
    uint32_t lcd_backlight_enabled;
    uint32_t lcd_dma_errors;
    uint32_t lcd_spi_error;
    uint32_t lcd_flush_started;
    uint32_t lcd_flush_completed;
    uint32_t lcd_flush_wait_ticks_last;
    uint32_t lcd_flush_wait_ticks_max;
    uint32_t lcd_flush_wait_ticks_accum_last;
    uint32_t lcd_flush_wait_ticks_accum_max;
    uint32_t lcd_flush_wait_ticks_accum_current;
    uint32_t ui_current_page;
    uint32_t ui_current_menu_item;
    uint32_t ui_last_dirty_mask;
    uint32_t ui_view_update_calls;
    uint32_t ui_view_updates_applied;
    uint32_t ui_view_updates_unchanged;
    uint32_t ui_detail_content_updates;
    uint32_t ui_animation_updates;
    uint32_t ui_dirty_events[COMPANION_U5_RUNTIME_UI_DIRTY_COUNT];
    uint32_t lcd_flushes_by_page[COMPANION_U5_RUNTIME_UI_PAGE_COUNT];
    uint32_t lcd_flushes_by_dirty[COMPANION_U5_RUNTIME_UI_DIRTY_COUNT];
    uint32_t lcd_unattributed_flushes;
    uint32_t ui_fault;
    uint32_t runtime_fault;
    uint32_t runtime_failure_stage;
    uint32_t s3_heartbeat_present;
    uint32_t s3_heartbeat_verified;
    uint32_t s3_heartbeat_sequence;
    uint32_t s3_heartbeat_received_at_ms;
    uint32_t dht22_available;
    uint32_t dht22_valid;
    int32_t dht22_temperature_centi_c;
    uint32_t dht22_humidity_centipercent;
    uint32_t dht22_last_result;
    uint32_t dht22_last_decoder_result;
    uint32_t dht22_read_attempts;
    uint32_t dht22_valid_samples;
    uint32_t dht22_response_timeouts;
    uint32_t dht22_bit_timeouts;
    uint32_t dht22_bit_rise_timeouts;
    uint32_t dht22_bit_fall_timeouts;
    uint32_t dht22_decode_rejections;
    uint32_t vl53l1x_available;
    uint32_t vl53l1x_valid;
    uint32_t vl53l1x_distance_mm;
    uint32_t vl53l1x_last_range_status;
    uint32_t vl53l1x_poll_successes;
    uint32_t vl53l1x_poll_failures;
    uint32_t vl53l1x_last_data_ready;
    uint32_t vl53l1x_backend_state;
    uint32_t vl53l1x_fault_reason;
    uint32_t vl53l1x_last_adapter_result;
    uint32_t vl53l1x_fault_latched_ms;
    uint32_t vl53l1x_recovery_attempts;
    uint32_t vl53l1x_model_id;
    uint32_t vl53l1x_last_failed_model_id;
    uint32_t vl53l1x_failure_operation;
    uint32_t vl53l1x_hal_failure_status;
    uint32_t vl53l1x_hal_failure_error;
    uint32_t mpu6050_available;
    uint32_t mpu6050_valid;
    uint32_t mpu6050_stable;
    uint32_t mpu6050_init_stage;
    uint32_t mpu6050_last_identity;
    uint32_t mpu6050_last_result;
    uint32_t mpu6050_recovery_suppressions;
    uint32_t mpu6050_direct_read_failures;
    uint32_t esp12f_uart_rx_armed;
    uint32_t esp12f_uart_fault;
    uint32_t movement_fault;
    uint32_t fault_persistence_attempts;
    uint32_t fault_persistence_failures;
    uint32_t fault_persistence_ticks_last;
    uint32_t fault_persistence_ticks_max;
    uint32_t fault_persistence_ui_cycles_last;
    uint32_t fault_persistence_ui_cycles_max;
    uint32_t actuator_ticks;
    uint32_t actuator_sink_failures;
    uint32_t actuator_safe_stop_events;
    uint32_t pca9685_neutral_stop_events;
    uint32_t pca9685_neutral_stop_failures;
    uint32_t pca9685_faulted;
    uint32_t source_valid_mask;
    uint32_t source_failures[COMPANION_U5_RUNTIME_SOURCE_COUNT];
    uint32_t source_age_ms[COMPANION_U5_RUNTIME_SOURCE_COUNT];
    uint32_t telemetry_tx_start_attempts;
    uint32_t telemetry_tx_start_failures;
    uint32_t telemetry_tx_completions;
    uint32_t telemetry_tx_hal_errors;
    companion_u5_cota_commission_observation_t commissioning;
} companion_u5_runtime_telemetry_snapshot_t;

/* Formats one bounded JSONL record. Returns zero on invalid input or truncation. */
size_t
companion_u5_runtime_telemetry_format(const companion_u5_runtime_telemetry_snapshot_t *snapshot,
                                      char *buffer, size_t capacity);

/* Copies actuator and PCA9685 safety counters into an existing snapshot. */
bool companion_u5_runtime_telemetry_record_actuator(
    companion_u5_runtime_telemetry_snapshot_t *snapshot, const companion_u5_actuator_task_t *task);

#endif
