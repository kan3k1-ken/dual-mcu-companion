#include "u5_runtime_telemetry.h"

#include <stdio.h>

static void hex_bytes(const uint8_t *bytes, size_t count, char *text) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0U; i < count; ++i) {
        text[2U * i] = digits[bytes[i] >> 4U];
        text[2U * i + 1U] = digits[bytes[i] & 15U];
    }
    text[2U * count] = '\0';
}

static size_t format_commissioning(const companion_u5_runtime_telemetry_snapshot_t *snapshot,
                                   char *buffer, size_t capacity) {
    const companion_u5_cota_commission_observation_t *o = &snapshot->commissioning;
    char uid[25], boot[65], boot_root[65], cota_root[65], trust0[65], trust1[65], image[65];
    hex_bytes(o->uid, sizeof(o->uid), uid);
    hex_bytes(o->boot_hash, sizeof(o->boot_hash), boot);
    hex_bytes(o->boot_root, sizeof(o->boot_root), boot_root);
    hex_bytes(o->cota_root, sizeof(o->cota_root), cota_root);
    hex_bytes(o->trust_hash[0], sizeof(o->trust_hash[0]), trust0);
    hex_bytes(o->trust_hash[1], sizeof(o->trust_hash[1]), trust1);
    hex_bytes(o->image_hash, sizeof(o->image_hash), image);
    int written = snprintf(
        buffer, capacity,
        "{\"ts_ms\":%lu,\"level\":\"info\",\"event\":\"u5_cota_maintenance\","
        "\"schema\":1,\"result\":%lu,\"native\":[%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"source\":[%lu,%lu,%lu,%lu,%lu],\"trust\":[%lu,%lu,%lu,%lu],\"uid\":\"%s\","
        "\"bootHash\":\"%s\",\"bootRoot\":\"%s\",\"cotaRoot\":\"%s\","
        "\"trustHashes\":[\"%s\",\"%s\"],\"imageHash\":\"%s\"}\n",
        (unsigned long)snapshot->timestamp_ms, (unsigned long)o->result,
        (unsigned long)o->native[0], (unsigned long)o->native[1], (unsigned long)o->native[2],
        (unsigned long)o->native[3], (unsigned long)o->native[4], (unsigned long)o->native[5],
        (unsigned long)o->native[6], (unsigned long)o->native[7], (unsigned long)o->native[8],
        (unsigned long)o->native[9], (unsigned long)o->source[0], (unsigned long)o->source[1],
        (unsigned long)o->source[2], (unsigned long)o->source[3], (unsigned long)o->source[4],
        (unsigned long)o->trust[0], (unsigned long)o->trust[1], (unsigned long)o->trust[2],
        (unsigned long)o->trust[3], uid, boot, boot_root, cota_root, trust0, trust1, image);
    return written < 0 || (size_t)written >= capacity ? 0U : (size_t)written;
}

size_t
companion_u5_runtime_telemetry_format(const companion_u5_runtime_telemetry_snapshot_t *snapshot,
                                      char *buffer, size_t capacity) {
    if (snapshot == NULL || buffer == NULL || capacity == 0U) {
        return 0U;
    }
    /* Maintenance replaces one existing 1 Hz slot out of five. It never adds
     * a UART producer, buffer, logging burst or a normal-image record. */
    if (snapshot->commissioning.schema == 1U && (snapshot->timestamp_ms / 1000U) % 5U == 0U) {
        return format_commissioning(snapshot, buffer, capacity);
    }

#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
    char recovery_sha256[65];
    hex_bytes(snapshot->usb_recovery_sha256, sizeof(snapshot->usb_recovery_sha256),
              recovery_sha256);
#endif
    const uint32_t fault = (snapshot->ui_fault != 0U || snapshot->runtime_fault != 0U) ? 1U : 0U;
    const int written = snprintf(
        buffer, capacity,
        "{\"ts_ms\":%lu,\"level\":\"%s\",\"event\":\"u5_runtime\","
        "\"boot_stage\":%lu,\"scheduler_ready\":%lu,"
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
        "\"usb_recovery_state\":%lu,\"usb_recovery_counter\":%lu,\"usb_"
        "recovery_floor\":%lu,"
        "\"usb_recovery_sha256\":\"%s\","
#endif
        "\"runtime_task_cycles\":%lu,\"ui_task_cycles\":%lu,"
        "\"runtime_stack_min_free_words\":%lu,\"ui_stack_min_free_words\":%lu,"
        "\"persistence_stack_min_free_words\":%lu,"
        "\"runtime_deadline_misses\":%lu,\"ui_deadline_misses\":%lu,"
        "\"ui_deadline_trace\":[%lu,%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"runtime_work_ticks_last\":%lu,\"runtime_work_ticks_max\":%lu,"
        "\"ui_work_ticks_last\":%lu,\"ui_work_ticks_max\":%lu,"
        "\"runtime_release_lateness_ticks_last\":%lu,\"runtime_release_lateness_ticks_max\":%lu,"
        "\"ui_release_lateness_ticks_last\":%lu,\"ui_release_lateness_ticks_max\":%lu,"
        "\"runtime_work_overrun_ticks_last\":%lu,\"runtime_work_overrun_ticks_max\":%lu,"
        "\"ui_work_overrun_ticks_last\":%lu,\"ui_work_overrun_ticks_max\":%lu,"
        "\"runtime_target_step_ticks_last\":%lu,\"runtime_target_step_ticks_max\":%lu,"
        "\"runtime_motion_binding_ticks_last\":%lu,\"runtime_motion_binding_ticks_max\":%lu,"
        "\"runtime_pre_target_ticks_last\":%lu,\"runtime_pre_target_ticks_max\":%lu,"
        "\"runtime_peripheral_init_ticks_last\":%lu,\"runtime_peripheral_init_ticks_max\":%lu,"
        "\"runtime_recovery_service_ticks_last\":%lu,\"runtime_recovery_service_ticks_max\":%lu,"
        "\"runtime_tof_boot_ticks_last\":%lu,\"runtime_tof_boot_ticks_max\":%lu,"
        "\"runtime_pca9685_attach_ticks_last\":%lu,\"runtime_pca9685_attach_ticks_max\":%lu,"
        "\"runtime_power_adc_init_ticks_last\":%lu,\"runtime_power_adc_init_ticks_max\":%lu,"
        "\"runtime_storage_init_ticks_last\":%lu,\"runtime_storage_init_ticks_max\":%lu,"
        "\"lvgl_handler_ticks_last\":%lu,\"lvgl_handler_ticks_max\":%lu,"
        "\"sensor_acquisition_ticks_last\":%lu,\"sensor_acquisition_ticks_max\":%lu,"
        "\"ui_telemetry_ticks_last\":%lu,\"ui_telemetry_ticks_max\":%lu,"
        "\"watchdog_started\":%lu,\"watchdog_refreshes\":%lu,"
        "\"watchdog_starvations\":%lu,\"watchdog_initialization_failures\":%lu,"
        "\"watchdog_target_state\":%lu,\"watchdog_configuration_polls\":%lu,"
        "\"watchdog_failure_state\":%lu,"
        "\"lvgl_handler_entries\":%lu,\"lvgl_handler_exits\":%lu,"
        "\"touch_samples\":%lu,\"touch_read_current\":%lu,"
        "\"touch_read_failed\":%lu,\"touch_transport_failures\":%lu,"
        "\"touch_semantic_rejections\":%lu,\"touch_irq_callbacks\":%lu,"
        "\"touch_samples_irq\":%lu,\"touch_samples_gesture\":%lu,"
        "\"touch_samples_idle_probe\":%lu,\"touch_lock_timeouts\":%lu,"
        "\"touch_hal_timeouts\":%lu,\"touch_hal_nacks\":%lu,"
        "\"touch_hal_bus_errors\":%lu,\"touch_hal_arbitration_lost\":%lu,"
        "\"touch_hal_overruns\":%lu,\"touch_hal_other_errors\":%lu,"
        "\"touch_last_hal_error\":%lu,\"touch_recovery_suppressions\":%lu,"
        "\"touch_recovery_requests\":%lu,\"touch_recovery_completions\":%lu,"
        "\"touch_recovery_active\":%lu,\"touch_recovery_state\":%lu,"
        "\"touch_recovery_bus_owned\":%lu,\"touch_raw_pressed\":%lu,"
        "\"touch_raw_x\":%lu,\"touch_raw_y\":%lu,"
        "\"touch_logical_pressed\":%lu,\"touch_logical_x\":%lu,"
        "\"touch_logical_y\":%lu,\"touch_gesture_active\":%lu,"
        "\"i2c1_first_timeout_source\":%lu,"
        "\"i2c1_first_timeout_elapsed_ms\":%lu,"
        "\"i2c1_first_timeout_scl_high\":%lu,"
        "\"i2c1_first_timeout_sda_high\":%lu,"
        "\"i2c1_first_timeout_isr\":%lu,\"i2c1_error\":%lu,"
        "\"i2c1_state\":%lu,\"i2c2_error\":%lu,\"i2c2_state\":%lu,"
        "\"touch_gesture_events_generated\":%lu,"
        "\"touch_gesture_events_queued\":%lu,\"touch_gesture_events_coalesced\":%lu,"
        "\"touch_view_events\":%lu,\"touch_events_accepted\":%lu,"
        "\"touch_events_rejected\":%lu,\"lcd_init_complete\":%lu,"
        "\"lcd_backlight_enabled\":%lu,\"lcd_dma_errors\":%lu,"
        "\"lcd_spi_error\":%lu,\"lcd_flush_started\":%lu,"
        "\"lcd_flush_completed\":%lu,\"lcd_flush_wait_ticks_last\":%lu,"
        "\"lcd_flush_wait_ticks_max\":%lu,\"lcd_flush_wait_ticks_accum_last\":%lu,"
        "\"lcd_flush_wait_ticks_accum_max\":%lu,\"lcd_flush_wait_ticks_accum_current\":%lu,"
        "\"ui_current_page\":%lu,\"ui_current_menu_item\":%lu,"
        "\"ui_last_dirty_mask\":%lu,\"ui_view_update_calls\":%lu,"
        "\"ui_view_updates_applied\":%lu,\"ui_view_updates_unchanged\":%lu,"
        "\"ui_detail_content_updates\":%lu,\"ui_animation_updates\":%lu,"
        "\"ui_dirty_events\":[%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"lcd_flushes_by_page\":[%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"lcd_flushes_by_dirty\":[%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"lcd_unattributed_flushes\":%lu,"
        "\"ui_fault\":%lu,"
        "\"runtime_fault\":%lu,\"runtime_failure_stage\":%lu,"
        "\"s3_heartbeat_present\":%lu,"
        "\"s3_heartbeat_verified\":%lu,\"s3_heartbeat_sequence\":%lu,"
        "\"s3_heartbeat_received_at_ms\":%lu,\"dht22_available\":%lu,"
        "\"dht22_valid\":%lu,\"dht22_temperature_centi_c\":%ld,"
        "\"dht22_humidity_centipercent\":%lu,\"dht22_last_result\":%lu,"
        "\"dht22_last_decoder_result\":%lu,\"dht22_read_attempts\":%lu,"
        "\"dht22_valid_samples\":%lu,\"dht22_response_timeouts\":%lu,"
        "\"dht22_bit_timeouts\":%lu,\"dht22_bit_rise_timeouts\":%lu,"
        "\"dht22_bit_fall_timeouts\":%lu,\"dht22_decode_rejections\":%lu,"
        "\"vl53l1x_available\":%lu,"
        "\"vl53l1x_valid\":%lu,\"vl53l1x_distance_mm\":%lu,"
        "\"vl53l1x_last_range_status\":%lu,"
        "\"vl53l1x_poll_successes\":%lu,\"vl53l1x_poll_failures\":%lu,"
        "\"vl53l1x_last_data_ready\":%lu,\"vl53l1x_backend_state\":%lu,"
        "\"vl53l1x_fault_reason\":%lu,\"vl53l1x_last_adapter_result\":%lu,"
        "\"vl53l1x_fault_latched_ms\":%lu,"
        "\"vl53l1x_recovery_attempts\":%lu,"
        "\"vl53l1x_model_id\":%lu,\"vl53l1x_last_failed_model_id\":%lu,"
        "\"vl53l1x_failure_operation\":%lu,\"vl53l1x_hal_failure_status\":%lu,"
        "\"vl53l1x_hal_failure_error\":%lu,"
        "\"mpu6050_available\":%lu,\"mpu6050_valid\":%lu,"
        "\"mpu6050_stable\":%lu,"
        "\"mpu6050_init_stage\":%lu,\"mpu6050_last_identity\":%lu,"
        "\"mpu6050_last_result\":%lu,\"mpu6050_recovery_suppressions\":%lu,"
        "\"mpu6050_direct_read_failures\":%lu,"
        "\"esp12f_uart_rx_armed\":%lu,\"esp12f_uart_fault\":%lu,"
        "\"movement_fault\":%lu,\"fault_persistence_attempts\":%lu,"
        "\"fault_persistence_failures\":%lu,\"fault_persistence_ticks_last\":%lu,"
        "\"fault_persistence_ticks_max\":%lu,\"fault_persistence_ui_cycles_last\":%lu,"
        "\"fault_persistence_ui_cycles_max\":%lu,\"actuator_ticks\":%lu,"
        "\"actuator_sink_failures\":%lu,\"actuator_safe_stop_events\":%lu,"
        "\"pca9685_neutral_stop_events\":%lu,\"pca9685_neutral_stop_failures\":%lu,"
        "\"pca9685_faulted\":%lu,"
        "\"source_valid_mask\":%lu,\"source_failures\":[%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"source_age_ms\":[%lu,%lu,%lu,%lu,%lu,%lu],"
        "\"telemetry_tx_start_attempts\":%lu,\"telemetry_tx_start_failures\":%lu,"
        "\"telemetry_tx_completions\":%lu,\"telemetry_tx_hal_errors\":%lu}\n",
        (unsigned long)snapshot->timestamp_ms, fault != 0U ? "error" : "info",
        (unsigned long)snapshot->boot_stage, (unsigned long)snapshot->scheduler_ready,
#ifdef COMPANION_U5_USB_RECOVERY_FROM_SHA256
        (unsigned long)snapshot->usb_recovery_state, (unsigned long)snapshot->usb_recovery_counter,
        (unsigned long)snapshot->usb_recovery_floor, recovery_sha256,
#endif
        (unsigned long)snapshot->runtime_task_cycles, (unsigned long)snapshot->ui_task_cycles,
        (unsigned long)snapshot->runtime_stack_min_free_words,
        (unsigned long)snapshot->ui_stack_min_free_words,
        (unsigned long)snapshot->persistence_stack_min_free_words,
        (unsigned long)snapshot->runtime_deadline_misses,
        (unsigned long)snapshot->ui_deadline_misses, (unsigned long)snapshot->ui_deadline_trace[0U],
        (unsigned long)snapshot->ui_deadline_trace[1U],
        (unsigned long)snapshot->ui_deadline_trace[2U],
        (unsigned long)snapshot->ui_deadline_trace[3U],
        (unsigned long)snapshot->ui_deadline_trace[4U],
        (unsigned long)snapshot->ui_deadline_trace[5U],
        (unsigned long)snapshot->ui_deadline_trace[6U],
        (unsigned long)snapshot->runtime_work_ticks_last,
        (unsigned long)snapshot->runtime_work_ticks_max,
        (unsigned long)snapshot->ui_work_ticks_last, (unsigned long)snapshot->ui_work_ticks_max,
        (unsigned long)snapshot->runtime_release_lateness_ticks_last,
        (unsigned long)snapshot->runtime_release_lateness_ticks_max,
        (unsigned long)snapshot->ui_release_lateness_ticks_last,
        (unsigned long)snapshot->ui_release_lateness_ticks_max,
        (unsigned long)snapshot->runtime_work_overrun_ticks_last,
        (unsigned long)snapshot->runtime_work_overrun_ticks_max,
        (unsigned long)snapshot->ui_work_overrun_ticks_last,
        (unsigned long)snapshot->ui_work_overrun_ticks_max,
        (unsigned long)snapshot->runtime_target_step_ticks_last,
        (unsigned long)snapshot->runtime_target_step_ticks_max,
        (unsigned long)snapshot->runtime_motion_binding_ticks_last,
        (unsigned long)snapshot->runtime_motion_binding_ticks_max,
        (unsigned long)snapshot->runtime_pre_target_ticks_last,
        (unsigned long)snapshot->runtime_pre_target_ticks_max,
        (unsigned long)snapshot->runtime_peripheral_init_ticks_last,
        (unsigned long)snapshot->runtime_peripheral_init_ticks_max,
        (unsigned long)snapshot->runtime_recovery_service_ticks_last,
        (unsigned long)snapshot->runtime_recovery_service_ticks_max,
        (unsigned long)snapshot->runtime_tof_boot_ticks_last,
        (unsigned long)snapshot->runtime_tof_boot_ticks_max,
        (unsigned long)snapshot->runtime_pca9685_attach_ticks_last,
        (unsigned long)snapshot->runtime_pca9685_attach_ticks_max,
        (unsigned long)snapshot->runtime_power_adc_init_ticks_last,
        (unsigned long)snapshot->runtime_power_adc_init_ticks_max,
        (unsigned long)snapshot->runtime_storage_init_ticks_last,
        (unsigned long)snapshot->runtime_storage_init_ticks_max,
        (unsigned long)snapshot->lvgl_handler_ticks_last,
        (unsigned long)snapshot->lvgl_handler_ticks_max,
        (unsigned long)snapshot->sensor_acquisition_ticks_last,
        (unsigned long)snapshot->sensor_acquisition_ticks_max,
        (unsigned long)snapshot->ui_telemetry_ticks_last,
        (unsigned long)snapshot->ui_telemetry_ticks_max, (unsigned long)snapshot->watchdog_started,
        (unsigned long)snapshot->watchdog_refreshes, (unsigned long)snapshot->watchdog_starvations,
        (unsigned long)snapshot->watchdog_initialization_failures,
        (unsigned long)snapshot->watchdog_target_state,
        (unsigned long)snapshot->watchdog_configuration_polls,
        (unsigned long)snapshot->watchdog_failure_state,
        (unsigned long)snapshot->lvgl_handler_entries, (unsigned long)snapshot->lvgl_handler_exits,
        (unsigned long)snapshot->touch_samples, (unsigned long)snapshot->touch_read_current,
        (unsigned long)snapshot->touch_read_failed,
        (unsigned long)snapshot->touch_transport_failures,
        (unsigned long)snapshot->touch_semantic_rejections,
        (unsigned long)snapshot->touch_irq_callbacks, (unsigned long)snapshot->touch_samples_irq,
        (unsigned long)snapshot->touch_samples_gesture,
        (unsigned long)snapshot->touch_samples_idle_probe,
        (unsigned long)snapshot->touch_lock_timeouts, (unsigned long)snapshot->touch_hal_timeouts,
        (unsigned long)snapshot->touch_hal_nacks, (unsigned long)snapshot->touch_hal_bus_errors,
        (unsigned long)snapshot->touch_hal_arbitration_lost,
        (unsigned long)snapshot->touch_hal_overruns,
        (unsigned long)snapshot->touch_hal_other_errors,
        (unsigned long)snapshot->touch_last_hal_error,
        (unsigned long)snapshot->touch_recovery_suppressions,
        (unsigned long)snapshot->touch_recovery_requests,
        (unsigned long)snapshot->touch_recovery_completions,
        (unsigned long)snapshot->touch_recovery_active,
        (unsigned long)snapshot->touch_recovery_state,
        (unsigned long)snapshot->touch_recovery_bus_owned,
        (unsigned long)snapshot->touch_raw_pressed, (unsigned long)snapshot->touch_raw_x,
        (unsigned long)snapshot->touch_raw_y, (unsigned long)snapshot->touch_logical_pressed,
        (unsigned long)snapshot->touch_logical_x, (unsigned long)snapshot->touch_logical_y,
        (unsigned long)snapshot->touch_gesture_active,
        (unsigned long)snapshot->i2c1_first_timeout_source,
        (unsigned long)snapshot->i2c1_first_timeout_elapsed_ms,
        (unsigned long)snapshot->i2c1_first_timeout_scl_high,
        (unsigned long)snapshot->i2c1_first_timeout_sda_high,
        (unsigned long)snapshot->i2c1_first_timeout_isr, (unsigned long)snapshot->i2c1_error,
        (unsigned long)snapshot->i2c1_state, (unsigned long)snapshot->i2c2_error,
        (unsigned long)snapshot->i2c2_state,
        (unsigned long)snapshot->touch_gesture_events_generated,
        (unsigned long)snapshot->touch_gesture_events_queued,
        (unsigned long)snapshot->touch_gesture_events_coalesced,
        (unsigned long)snapshot->touch_view_events, (unsigned long)snapshot->touch_events_accepted,
        (unsigned long)snapshot->touch_events_rejected, (unsigned long)snapshot->lcd_init_complete,
        (unsigned long)snapshot->lcd_backlight_enabled, (unsigned long)snapshot->lcd_dma_errors,
        (unsigned long)snapshot->lcd_spi_error, (unsigned long)snapshot->lcd_flush_started,
        (unsigned long)snapshot->lcd_flush_completed,
        (unsigned long)snapshot->lcd_flush_wait_ticks_last,
        (unsigned long)snapshot->lcd_flush_wait_ticks_max,
        (unsigned long)snapshot->lcd_flush_wait_ticks_accum_last,
        (unsigned long)snapshot->lcd_flush_wait_ticks_accum_max,
        (unsigned long)snapshot->lcd_flush_wait_ticks_accum_current,
        (unsigned long)snapshot->ui_current_page, (unsigned long)snapshot->ui_current_menu_item,
        (unsigned long)snapshot->ui_last_dirty_mask, (unsigned long)snapshot->ui_view_update_calls,
        (unsigned long)snapshot->ui_view_updates_applied,
        (unsigned long)snapshot->ui_view_updates_unchanged,
        (unsigned long)snapshot->ui_detail_content_updates,
        (unsigned long)snapshot->ui_animation_updates, (unsigned long)snapshot->ui_dirty_events[0],
        (unsigned long)snapshot->ui_dirty_events[1], (unsigned long)snapshot->ui_dirty_events[2],
        (unsigned long)snapshot->ui_dirty_events[3], (unsigned long)snapshot->ui_dirty_events[4],
        (unsigned long)snapshot->ui_dirty_events[5],
        (unsigned long)snapshot->lcd_flushes_by_page[0],
        (unsigned long)snapshot->lcd_flushes_by_page[1],
        (unsigned long)snapshot->lcd_flushes_by_page[2],
        (unsigned long)snapshot->lcd_flushes_by_page[3],
        (unsigned long)snapshot->lcd_flushes_by_page[4],
        (unsigned long)snapshot->lcd_flushes_by_page[5],
        (unsigned long)snapshot->lcd_flushes_by_dirty[0],
        (unsigned long)snapshot->lcd_flushes_by_dirty[1],
        (unsigned long)snapshot->lcd_flushes_by_dirty[2],
        (unsigned long)snapshot->lcd_flushes_by_dirty[3],
        (unsigned long)snapshot->lcd_flushes_by_dirty[4],
        (unsigned long)snapshot->lcd_flushes_by_dirty[5],
        (unsigned long)snapshot->lcd_unattributed_flushes, (unsigned long)snapshot->ui_fault,
        (unsigned long)snapshot->runtime_fault, (unsigned long)snapshot->runtime_failure_stage,
        (unsigned long)snapshot->s3_heartbeat_present,
        (unsigned long)snapshot->s3_heartbeat_verified,
        (unsigned long)snapshot->s3_heartbeat_sequence,
        (unsigned long)snapshot->s3_heartbeat_received_at_ms,
        (unsigned long)snapshot->dht22_available, (unsigned long)snapshot->dht22_valid,
        (long)snapshot->dht22_temperature_centi_c,
        (unsigned long)snapshot->dht22_humidity_centipercent,
        (unsigned long)snapshot->dht22_last_result,
        (unsigned long)snapshot->dht22_last_decoder_result,
        (unsigned long)snapshot->dht22_read_attempts, (unsigned long)snapshot->dht22_valid_samples,
        (unsigned long)snapshot->dht22_response_timeouts,
        (unsigned long)snapshot->dht22_bit_timeouts,
        (unsigned long)snapshot->dht22_bit_rise_timeouts,
        (unsigned long)snapshot->dht22_bit_fall_timeouts,
        (unsigned long)snapshot->dht22_decode_rejections,
        (unsigned long)snapshot->vl53l1x_available, (unsigned long)snapshot->vl53l1x_valid,
        (unsigned long)snapshot->vl53l1x_distance_mm,
        (unsigned long)snapshot->vl53l1x_last_range_status,
        (unsigned long)snapshot->vl53l1x_poll_successes,
        (unsigned long)snapshot->vl53l1x_poll_failures,
        (unsigned long)snapshot->vl53l1x_last_data_ready,
        (unsigned long)snapshot->vl53l1x_backend_state,
        (unsigned long)snapshot->vl53l1x_fault_reason,
        (unsigned long)snapshot->vl53l1x_last_adapter_result,
        (unsigned long)snapshot->vl53l1x_fault_latched_ms,
        (unsigned long)snapshot->vl53l1x_recovery_attempts,
        (unsigned long)snapshot->vl53l1x_model_id,
        (unsigned long)snapshot->vl53l1x_last_failed_model_id,
        (unsigned long)snapshot->vl53l1x_failure_operation,
        (unsigned long)snapshot->vl53l1x_hal_failure_status,
        (unsigned long)snapshot->vl53l1x_hal_failure_error,
        (unsigned long)snapshot->mpu6050_available, (unsigned long)snapshot->mpu6050_valid,
        (unsigned long)snapshot->mpu6050_stable, (unsigned long)snapshot->mpu6050_init_stage,
        (unsigned long)snapshot->mpu6050_last_identity,
        (unsigned long)snapshot->mpu6050_last_result,
        (unsigned long)snapshot->mpu6050_recovery_suppressions,
        (unsigned long)snapshot->mpu6050_direct_read_failures,
        (unsigned long)snapshot->esp12f_uart_rx_armed, (unsigned long)snapshot->esp12f_uart_fault,
        (unsigned long)snapshot->movement_fault,
        (unsigned long)snapshot->fault_persistence_attempts,
        (unsigned long)snapshot->fault_persistence_failures,
        (unsigned long)snapshot->fault_persistence_ticks_last,
        (unsigned long)snapshot->fault_persistence_ticks_max,
        (unsigned long)snapshot->fault_persistence_ui_cycles_last,
        (unsigned long)snapshot->fault_persistence_ui_cycles_max,
        (unsigned long)snapshot->actuator_ticks, (unsigned long)snapshot->actuator_sink_failures,
        (unsigned long)snapshot->actuator_safe_stop_events,
        (unsigned long)snapshot->pca9685_neutral_stop_events,
        (unsigned long)snapshot->pca9685_neutral_stop_failures,
        (unsigned long)snapshot->pca9685_faulted, (unsigned long)snapshot->source_valid_mask,
        (unsigned long)snapshot->source_failures[0], (unsigned long)snapshot->source_failures[1],
        (unsigned long)snapshot->source_failures[2], (unsigned long)snapshot->source_failures[3],
        (unsigned long)snapshot->source_failures[4], (unsigned long)snapshot->source_failures[5],
        (unsigned long)snapshot->source_age_ms[0], (unsigned long)snapshot->source_age_ms[1],
        (unsigned long)snapshot->source_age_ms[2], (unsigned long)snapshot->source_age_ms[3],
        (unsigned long)snapshot->source_age_ms[4], (unsigned long)snapshot->source_age_ms[5],
        (unsigned long)snapshot->telemetry_tx_start_attempts,
        (unsigned long)snapshot->telemetry_tx_start_failures,
        (unsigned long)snapshot->telemetry_tx_completions,
        (unsigned long)snapshot->telemetry_tx_hal_errors);

    if (written < 0 || (size_t)written >= capacity) {
        return 0U;
    }
    return (size_t)written;
}

bool companion_u5_runtime_telemetry_record_actuator(
    companion_u5_runtime_telemetry_snapshot_t *snapshot, const companion_u5_actuator_task_t *task) {
    companion_u5_actuator_task_metrics_t metrics;
    if (snapshot == NULL || task == NULL || !companion_u5_actuator_task_get_metrics(task, &metrics))
        return false;
    snapshot->actuator_ticks = metrics.ticks;
    snapshot->actuator_sink_failures = metrics.sink_failures;
    snapshot->actuator_safe_stop_events = metrics.safe_stop_events;
    if (task->pca9685_bridge != NULL) {
        snapshot->pca9685_neutral_stop_events = task->pca9685_bridge->neutral_stop_events;
        snapshot->pca9685_neutral_stop_failures = task->pca9685_bridge->neutral_stop_failures;
        snapshot->pca9685_faulted =
            (task->pca9685_bridge->adapter != NULL && task->pca9685_bridge->adapter->faulted) ? 1U
                                                                                              : 0U;
    }
    return true;
}
