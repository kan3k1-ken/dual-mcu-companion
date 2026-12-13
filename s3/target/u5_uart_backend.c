#include "u5_uart_backend.h"

#include "esp_log.h"
#include "esp_timer.h"

#include <stddef.h>

static const char *TAG = "s3_u5_uart";

static void increment_saturated(uint32_t *count) {
    if (*count != UINT32_MAX) {
        (*count)++;
    }
}

static void log_rx_summary(companion_s3_u5_uart_backend_t *backend) {
    const int64_t now_us = esp_timer_get_time();

    if (now_us - backend->last_rx_summary_us < 5000000) {
        return;
    }
    backend->last_rx_summary_us = now_us;
    ESP_LOGI(TAG,
             "U5 UART RX summary bytes=%lu query_fail=%lu read_fail=%lu overflow=%lu "
             "frames=%lu cota=%lu discarded=%lu invalid=%lu unknown=%lu",
             (unsigned long)backend->rx_byte_count,
             (unsigned long)backend->rx_buffer_query_failures,
             (unsigned long)backend->rx_read_failures, (unsigned long)backend->rx_buffer_overflows,
             (unsigned long)backend->multiplexer.accepted_frame_count,
             (unsigned long)backend->multiplexer.accepted_cota_frame_count,
             (unsigned long)backend->multiplexer.discarded_byte_count,
             (unsigned long)backend->multiplexer.invalid_frame_count,
             (unsigned long)backend->multiplexer.unknown_type_count);
}

static bool poll_rx(companion_s3_u5_uart_backend_t *backend) {
    /* One authenticated PACKAGE_READ request is 96 bytes. Keep it within
     * one bounded receive turn instead of adding another main-loop delay. */
    uint8_t bytes[128U];
    size_t buffered = 0U;
    size_t available;
    int received;
    uint32_t discarded_before;
    uint32_t invalid_before;
    uint32_t unknown_before;
    bool pushed;

    if (backend == NULL || !backend->initialized) {
        return false;
    }
    if (uart_get_buffered_data_len(backend->port, &buffered) != ESP_OK) {
        increment_saturated(&backend->rx_buffer_query_failures);
        log_rx_summary(backend);
        return false;
    }
    if (buffered == 0U) {
        log_rx_summary(backend);
        return true;
    }
    backend->last_rx_activity_us = esp_timer_get_time();
    available = sizeof(backend->multiplexer.bytes) - backend->multiplexer.bytes_length;
    if (available == 0U) {
        increment_saturated(&backend->rx_buffer_overflows);
        log_rx_summary(backend);
        return false;
    }
    if (buffered > available) {
        buffered = available;
    }
    if (buffered > sizeof(bytes)) {
        buffered = sizeof(bytes);
    }
    received = uart_read_bytes(backend->port, bytes, buffered, 0U);
    if (received <= 0) {
        increment_saturated(&backend->rx_read_failures);
        ESP_LOGW(TAG, "U5 UART RX read failed buffered=%u result=%d", (unsigned)buffered, received);
        log_rx_summary(backend);
        return false;
    }
    if ((uint32_t)received > UINT32_MAX - backend->rx_byte_count) {
        backend->rx_byte_count = UINT32_MAX;
    } else {
        backend->rx_byte_count += (uint32_t)received;
    }
    discarded_before = backend->multiplexer.discarded_byte_count;
    invalid_before = backend->multiplexer.invalid_frame_count;
    unknown_before = backend->multiplexer.unknown_type_count;
    pushed = companion_s3_u5_uart_multiplexer_push(&backend->multiplexer, bytes, (size_t)received);
    const uint32_t discarded_delta = backend->multiplexer.discarded_byte_count - discarded_before;
    const uint32_t invalid_delta = backend->multiplexer.invalid_frame_count - invalid_before;
    const uint32_t unknown_delta = backend->multiplexer.unknown_type_count - unknown_before;

    if (!pushed) {
        increment_saturated(&backend->rx_buffer_overflows);
    }

    if (!pushed || backend->multiplexer.decision_present ||
        backend->multiplexer.telemetry_present || backend->multiplexer.cota_present ||
        discarded_delta != 0U || invalid_delta != 0U || unknown_delta != 0U) {
        ESP_LOGI(TAG,
                 "U5 UART RX bytes=%d parser=%s buffered_after=%u decision=%u affect=%u "
                 "telemetry=%u cota=%u discarded_delta=%lu invalid_delta=%lu unknown_delta=%lu",
                 received, pushed ? "accepted" : "overflow",
                 (unsigned)backend->multiplexer.bytes_length,
                 backend->multiplexer.decision_present ? 1U : 0U,
                 backend->multiplexer.affect_context_present ? 1U : 0U,
                 backend->multiplexer.telemetry_present ? 1U : 0U,
                 backend->multiplexer.cota_present ? 1U : 0U, (unsigned long)discarded_delta,
                 (unsigned long)invalid_delta, (unsigned long)unknown_delta);
    }
    log_rx_summary(backend);
    /* Any dropped, malformed, or unknown byte makes the link state uncertain.
     * The sole
     * application poll owner turns this into COTA recovery before it
     * can process another
     * transaction frame. */
    return pushed && discarded_delta == 0U && invalid_delta == 0U && unknown_delta == 0U;
}

enum {
    COMPANION_S3_U5_UART_PORT = UART_NUM_1,
    COMPANION_S3_U5_UART_BAUD = 115200,
    COMPANION_S3_U5_UART_TX = 17,
    COMPANION_S3_U5_UART_RX = 18,
};

bool companion_s3_u5_uart_backend_init(companion_s3_u5_uart_backend_t *backend) {
    const uart_config_t config = {
        .baud_rate = COMPANION_S3_U5_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    if (backend == NULL) {
        return false;
    }
    *backend = (companion_s3_u5_uart_backend_t){
        .port = COMPANION_S3_U5_UART_PORT,
        .tx_pin = COMPANION_S3_U5_UART_TX,
        .rx_pin = COMPANION_S3_U5_UART_RX,
    };
    companion_s3_u5_uart_multiplexer_init(&backend->multiplexer);
    if (uart_driver_install(backend->port, 2048U, 0U, 0U, NULL, 0U) != ESP_OK) {
        return false;
    }
    /* Mark ownership immediately after installation so every later setup
     * failure releases the driver through the common deinit path. */
    backend->initialized = true;
    backend->tx_mutex = xSemaphoreCreateMutexStatic(&backend->tx_mutex_storage);
    if (backend->tx_mutex == NULL) {
        companion_s3_u5_uart_backend_deinit(backend);
        return false;
    }
    if (uart_param_config(backend->port, &config) != ESP_OK ||
        uart_set_pin(backend->port, backend->tx_pin, backend->rx_pin, UART_PIN_NO_CHANGE,
                     UART_PIN_NO_CHANGE) != ESP_OK) {
        companion_s3_u5_uart_backend_deinit(backend);
        return false;
    }
    return true;
}

bool companion_s3_u5_uart_backend_write(void *context, const uint8_t *frame, size_t frame_length) {
    companion_s3_u5_uart_backend_t *backend = context;
    int written;

    if (backend == NULL || !backend->initialized || frame == NULL || frame_length == 0U) {
        return false;
    }
    if (xSemaphoreTake(backend->tx_mutex, 0U) != pdTRUE) {
        return false;
    }
    written = uart_write_bytes(backend->port, frame, frame_length);
    const bool unlocked = xSemaphoreGive(backend->tx_mutex) == pdTRUE;
    const bool complete = unlocked && written == (int)frame_length;
    const unsigned int frame_type = frame_length > 3U ? frame[3] : 0U;

    if (frame_type != (unsigned int)COMPANION_UART_FRAME_HEARTBEAT || !complete) {
        ESP_LOGI(TAG, "U5 UART TX type=%u requested=%u written=%d complete=%u", frame_type,
                 (unsigned)frame_length, written, complete ? 1U : 0U);
    }
    return complete;
}

bool companion_s3_u5_uart_backend_read_decision(void *context, uint8_t *frame,
                                                size_t frame_capacity, size_t *frame_length) {
    companion_s3_u5_uart_backend_t *backend = context;
    if (!poll_rx(backend)) {
        return false;
    }
    return companion_s3_u5_uart_backend_take_decision(context, frame, frame_capacity, frame_length);
}

bool companion_s3_u5_uart_backend_take_decision(void *context, uint8_t *frame,
                                                size_t frame_capacity, size_t *frame_length) {
    companion_s3_u5_uart_backend_t *backend = context;
    companion_uart_decision_frame_t decision;

    if (frame == NULL || frame_length == NULL ||
        frame_capacity < COMPANION_UART_DECISION_FRAME_SIZE) {
        return false;
    }
    *frame_length = 0U;
    if (!companion_s3_u5_uart_multiplexer_take_decision(
            backend == NULL ? NULL : &backend->multiplexer, &decision)) {
        return true;
    }
    *frame_length = companion_uart_encode_decision(&decision, frame, frame_capacity);
    return *frame_length == COMPANION_UART_DECISION_FRAME_SIZE;
}

bool companion_s3_u5_uart_backend_poll(void *context) {
    return poll_rx((companion_s3_u5_uart_backend_t *)context);
}

bool companion_s3_u5_uart_backend_take_affect_context(
    void *context, companion_uart_affect_context_frame_t *affect_context) {
    companion_s3_u5_uart_backend_t *backend = context;

    if (backend == NULL || affect_context == NULL || !backend->initialized) {
        return false;
    }
    return companion_s3_u5_uart_multiplexer_take_affect(&backend->multiplexer, affect_context);
}

bool companion_s3_u5_uart_backend_take_telemetry(void *context,
                                                 companion_uart_u5_telemetry_frame_t *telemetry) {
    companion_s3_u5_uart_backend_t *backend = context;

    if (backend == NULL || telemetry == NULL || !backend->initialized) {
        return false;
    }
    return companion_s3_u5_uart_multiplexer_take_telemetry(&backend->multiplexer, telemetry);
}

bool companion_s3_u5_uart_backend_send_heartbeat(void *context, uint32_t sequence) {
    uint8_t frame[COMPANION_UART_HEARTBEAT_FRAME_SIZE];
    size_t frame_length;

    frame_length = companion_uart_encode_heartbeat(sequence, frame, sizeof(frame));
    return frame_length == COMPANION_UART_HEARTBEAT_FRAME_SIZE &&
           companion_s3_u5_uart_backend_write(context, frame, frame_length);
}

bool companion_s3_u5_uart_backend_send_owner(void *context,
                                             const companion_uart_owner_provision_frame_t *owner) {
    uint8_t wire[COMPANION_UART_OWNER_PROVISION_FRAME_SIZE];
    const size_t length = companion_uart_encode_owner_provision(owner, wire, sizeof(wire));
    return length != 0U && companion_s3_u5_uart_backend_write(context, wire, length);
}

bool companion_s3_u5_uart_backend_take_owner_result(void *context,
                                                    companion_uart_owner_result_frame_t *result) {
    companion_s3_u5_uart_backend_t *backend = context;
    return backend != NULL && backend->initialized &&
           companion_s3_u5_uart_multiplexer_take_owner_result(&backend->multiplexer, result);
}

bool companion_s3_u5_uart_backend_send_assistant_affect(
    void *context, const companion_uart_assistant_affect_frame_t *affect) {
    uint8_t frame[COMPANION_UART_ASSISTANT_AFFECT_FRAME_SIZE];
    const size_t frame_length =
        companion_uart_encode_assistant_affect(affect, frame, sizeof(frame));

    return frame_length == sizeof(frame) &&
           companion_s3_u5_uart_backend_write(context, frame, frame_length);
}

bool companion_s3_u5_uart_backend_take_pin_verify(void *context,
                                                  companion_uart_pin_verify_frame_t *request) {
    companion_s3_u5_uart_backend_t *backend = context;
    return backend != NULL && backend->initialized &&
           companion_s3_u5_uart_multiplexer_take_pin_verify(&backend->multiplexer, request);
}

bool companion_s3_u5_uart_backend_send_pin_result(void *context,
                                                  const companion_uart_pin_result_frame_t *result) {
    uint8_t wire[COMPANION_UART_PIN_RESULT_FRAME_SIZE];
    const size_t length = companion_uart_encode_pin_result(result, wire, sizeof(wire));
    return length != 0U && companion_s3_u5_uart_backend_write(context, wire, length);
}

bool companion_s3_u5_uart_backend_send_cota(void *context, const companion_s3_cota_frame_t *frame) {
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    const size_t frame_length = companion_s3_cota_encode(frame, wire, sizeof(wire));

    return frame_length != 0U && companion_s3_u5_uart_backend_write(context, wire, frame_length);
}

bool companion_s3_u5_uart_backend_read_cota(void *context, uint8_t *wire, size_t capacity,
                                            size_t *frame_length) {
    companion_s3_u5_uart_backend_t *backend = context;

    if (!poll_rx(backend)) {
        return false;
    }
    return companion_s3_u5_uart_backend_take_cota(context, wire, capacity, frame_length);
}

bool companion_s3_u5_uart_backend_take_cota(void *context, uint8_t *wire, size_t capacity,
                                            size_t *frame_length) {
    companion_s3_u5_uart_backend_t *backend = context;

    if (wire == NULL || frame_length == NULL || capacity < COMPANION_S3_COTA_FRAME_BYTES) {
        return false;
    }
    *frame_length = 0U;
    if (backend == NULL || !companion_s3_u5_uart_multiplexer_take_cota(&backend->multiplexer, wire,
                                                                       capacity, frame_length)) {
        return true;
    }
    return true;
}

bool companion_s3_u5_uart_backend_cota_boundary(void *context) {
    enum { COTA_RECOVERY_RX_QUIET_US = 500000 };
    companion_s3_u5_uart_backend_t *backend = context;
    if (backend == NULL || !backend->initialized ||
        xSemaphoreTake(backend->tx_mutex, 0U) != pdTRUE) {
        return false;
    }
    size_t buffered = 0U;
    bool ready = uart_wait_tx_done(backend->port, 0U) == ESP_OK &&
                 uart_get_buffered_data_len(backend->port, &buffered) == ESP_OK && buffered == 0U;
    if (ready && (backend->multiplexer.bytes_length != 0U || backend->multiplexer.cota_present)) {
        const int64_t now_us = esp_timer_get_time();
        ready = backend->last_rx_activity_us > 0 && now_us >= backend->last_rx_activity_us &&
                now_us - backend->last_rx_activity_us >= COTA_RECOVERY_RX_QUIET_US &&
                companion_s3_u5_uart_multiplexer_reconcile_cota(&backend->multiplexer);
    }
    bool unlocked = xSemaphoreGive(backend->tx_mutex) == pdTRUE;
    return ready && unlocked;
}
void companion_s3_u5_uart_backend_deinit(companion_s3_u5_uart_backend_t *backend) {
    if (backend == NULL) {
        return;
    }
    if (backend->initialized) {
        (void)uart_driver_delete(backend->port);
    }
    backend->tx_mutex = NULL;
    backend->initialized = false;
}
