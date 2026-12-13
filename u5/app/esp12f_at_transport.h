#ifndef COMPANION_U5_ESP12F_AT_TRANSPORT_H
#define COMPANION_U5_ESP12F_AT_TRANSPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_ESP12F_AT_COMMAND_CAPACITY (48U)
#define COMPANION_ESP12F_AT_LINE_CAPACITY (96U)

typedef bool (*companion_esp12f_at_send_fn)(void *context, const uint8_t *data, size_t length);

typedef enum {
    COMPANION_ESP12F_AT_IDLE = 0,
    COMPANION_ESP12F_AT_WAITING,
    COMPANION_ESP12F_AT_READY,
    COMPANION_ESP12F_AT_FAILED
} companion_esp12f_at_state_t;

typedef enum {
    COMPANION_ESP12F_AT_REASON_NONE = 0,
    COMPANION_ESP12F_AT_REASON_OK,
    COMPANION_ESP12F_AT_REASON_INVALID_CONFIGURATION,
    COMPANION_ESP12F_AT_REASON_SEND_FAILED,
    COMPANION_ESP12F_AT_REASON_TIMEOUT,
    COMPANION_ESP12F_AT_REASON_MODULE_ERROR,
    COMPANION_ESP12F_AT_REASON_ACTION_FORBIDDEN,
    COMPANION_ESP12F_AT_REASON_LINE_OVERFLOW,
    COMPANION_ESP12F_AT_REASON_INVALID_STATUS
} companion_esp12f_at_reason_t;

typedef struct {
    companion_esp12f_at_send_fn send;
    void *send_context;
    uint32_t timeout_ms;
    uint32_t retry_limit;
    uint32_t retries_used;
    uint32_t deadline_ms;
    companion_esp12f_at_state_t state;
    companion_esp12f_at_reason_t reason;
    bool network_status_valid;
    bool network_available;
    char command[COMPANION_ESP12F_AT_COMMAND_CAPACITY];
    char line[COMPANION_ESP12F_AT_LINE_CAPACITY];
    size_t line_length;
} companion_esp12f_at_transport_t;

void companion_esp12f_at_transport_init(companion_esp12f_at_transport_t *transport,
                                        companion_esp12f_at_send_fn send, void *send_context,
                                        uint32_t timeout_ms, uint32_t retry_limit);
bool companion_esp12f_at_transport_start(companion_esp12f_at_transport_t *transport,
                                         uint32_t now_ms);
void companion_esp12f_at_transport_step(companion_esp12f_at_transport_t *transport,
                                        uint32_t now_ms);
void companion_esp12f_at_transport_receive(companion_esp12f_at_transport_t *transport,
                                           const uint8_t *bytes, size_t length, uint32_t now_ms);

#endif
