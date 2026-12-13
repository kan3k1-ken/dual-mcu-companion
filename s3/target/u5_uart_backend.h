#ifndef COMPANION_S3_U5_UART_BACKEND_H
#define COMPANION_S3_U5_UART_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "s3_cota_link.h"
#include "uart_protocol.h"
#include "s3_u5_uart_multiplexer.h"

typedef struct {
    uart_port_t port;
    int tx_pin;
    int rx_pin;
    SemaphoreHandle_t tx_mutex;
    StaticSemaphore_t tx_mutex_storage;
    companion_s3_u5_uart_multiplexer_t multiplexer;
    uint32_t rx_byte_count;
    uint32_t rx_buffer_query_failures;
    uint32_t rx_read_failures;
    uint32_t rx_buffer_overflows;
    int64_t last_rx_summary_us;
    int64_t last_rx_activity_us;
    bool initialized;
} companion_s3_u5_uart_backend_t;

/* UART1/GPIO17-18 is the project candidate link to the U5. The pin choice is
 * a target configuration fact and still requires the separately authorized
 * HIL wiring check before physical evidence can be recorded. */
bool companion_s3_u5_uart_backend_init(companion_s3_u5_uart_backend_t *backend);
bool companion_s3_u5_uart_backend_write(void *context, const uint8_t *frame, size_t frame_length);
bool companion_s3_u5_uart_backend_read_decision(void *context, uint8_t *frame,
                                                size_t frame_capacity, size_t *frame_length);
/* Pure take variants for the single main-loop UART owner. They never read the
 * driver; call poll() once before draining all pending frame classes. */
bool companion_s3_u5_uart_backend_take_decision(void *context, uint8_t *frame,
                                                size_t frame_capacity, size_t *frame_length);
bool companion_s3_u5_uart_backend_poll(void *context);
bool companion_s3_u5_uart_backend_take_affect_context(
    void *context, companion_uart_affect_context_frame_t *affect_context);
bool companion_s3_u5_uart_backend_take_telemetry(void *context,
                                                 companion_uart_u5_telemetry_frame_t *telemetry);
bool companion_s3_u5_uart_backend_send_heartbeat(void *context, uint32_t sequence);
bool companion_s3_u5_uart_backend_send_assistant_affect(
    void *context, const companion_uart_assistant_affect_frame_t *affect);
bool companion_s3_u5_uart_backend_send_owner(void *context,
                                             const companion_uart_owner_provision_frame_t *owner);
bool companion_s3_u5_uart_backend_take_owner_result(void *context,
                                                    companion_uart_owner_result_frame_t *result);
bool companion_s3_u5_uart_backend_take_pin_verify(void *context,
                                                  companion_uart_pin_verify_frame_t *request);
bool companion_s3_u5_uart_backend_send_pin_result(void *context,
                                                  const companion_uart_pin_result_frame_t *result);
bool companion_s3_u5_uart_backend_send_cota(void *context, const companion_s3_cota_frame_t *frame);
bool companion_s3_u5_uart_backend_read_cota(void *context, uint8_t *wire, size_t capacity,
                                            size_t *frame_length);
bool companion_s3_u5_uart_backend_take_cota(void *context, uint8_t *wire, size_t capacity,
                                            size_t *frame_length);
/* Sole RX owner after session revocation. Require physical TX completion and
 * empty driver RX. Buffered parser input may be reconciled only after RX quiet. */
bool companion_s3_u5_uart_backend_cota_boundary(void *context);
void companion_s3_u5_uart_backend_deinit(companion_s3_u5_uart_backend_t *backend);

#endif
