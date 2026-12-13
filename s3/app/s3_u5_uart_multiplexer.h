#ifndef COMPANION_S3_U5_UART_MULTIPLEXER_H
#define COMPANION_S3_U5_UART_MULTIPLEXER_H

#include "s3_cota_link.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_U5_UART_MULTIPLEXER_BUFFER_SIZE (1024U)

/* Caller-owned, allocation-free UART stream reassembler. It accepts U5
 * decision, identity-free affect/telemetry projections, and structurally valid
 * COTA frames. Invalid bytes are discarded during resynchronization and never
 * become application state. COTA payloads remain opaque to this transport owner. */
typedef struct {
    uint8_t bytes[COMPANION_S3_U5_UART_MULTIPLEXER_BUFFER_SIZE];
    size_t bytes_length;
    companion_uart_decision_frame_t decision;
    companion_uart_affect_context_frame_t affect_context;
    companion_uart_u5_telemetry_frame_t telemetry;
    companion_uart_owner_result_frame_t owner_result;
    bool owner_result_present;
    companion_uart_pin_verify_frame_t pin_verify;
    bool pin_verify_present;
    uint8_t cota_frame[COMPANION_S3_COTA_FRAME_BYTES];
    size_t cota_frame_length;
    uint32_t discarded_byte_count;
    uint32_t invalid_frame_count;
    uint32_t unknown_type_count;
    uint32_t accepted_frame_count;
    uint32_t accepted_cota_frame_count;
    bool decision_present;
    bool affect_context_present;
    bool telemetry_present;
    bool cota_present;
} companion_s3_u5_uart_multiplexer_t;

void companion_s3_u5_uart_multiplexer_init(companion_s3_u5_uart_multiplexer_t *multiplexer);

/* Appends bounded raw UART bytes and dispatches complete validated frames.
 * It returns false only for invalid arguments or insufficient caller-owned
 * buffering; corrupt peer frames are discarded and do not fail the poll. */
bool companion_s3_u5_uart_multiplexer_push(companion_s3_u5_uart_multiplexer_t *multiplexer,
                                           const uint8_t *bytes, size_t bytes_length);

bool companion_s3_u5_uart_multiplexer_take_decision(companion_s3_u5_uart_multiplexer_t *multiplexer,
                                                    companion_uart_decision_frame_t *decision);

bool companion_s3_u5_uart_multiplexer_take_affect(
    companion_s3_u5_uart_multiplexer_t *multiplexer,
    companion_uart_affect_context_frame_t *affect_context);

bool companion_s3_u5_uart_multiplexer_take_telemetry(
    companion_s3_u5_uart_multiplexer_t *multiplexer,
    companion_uart_u5_telemetry_frame_t *telemetry);

bool companion_s3_u5_uart_multiplexer_take_owner_result(
    companion_s3_u5_uart_multiplexer_t *multiplexer, companion_uart_owner_result_frame_t *result);
bool companion_s3_u5_uart_multiplexer_take_pin_verify(
    companion_s3_u5_uart_multiplexer_t *multiplexer, companion_uart_pin_verify_frame_t *request);

/* Copies one complete COTA frame. V1 CRC and V2 envelope CRC are checked here;
 * authenticated V2 tags and replay state remain the session owner's job. */
bool companion_s3_u5_uart_multiplexer_take_cota(companion_s3_u5_uart_multiplexer_t *multiplexer,
                                                uint8_t *wire, size_t capacity,
                                                size_t *frame_length);

/* Only after session revocation and a quiet physical RX boundary. Drop stale
 * COTA input without delivering it, and preserve queued legacy frames. */
bool companion_s3_u5_uart_multiplexer_reconcile_cota(
    companion_s3_u5_uart_multiplexer_t *multiplexer);

#endif
