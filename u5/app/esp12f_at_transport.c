#include "esp12f_at_transport.h"

#include <string.h>

static bool is_due(uint32_t now_ms, uint32_t deadline_ms) {
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

static void fail(companion_esp12f_at_transport_t *transport, companion_esp12f_at_reason_t reason) {
    transport->state = COMPANION_ESP12F_AT_FAILED;
    transport->reason = reason;
    transport->network_status_valid = false;
    transport->network_available = false;
    transport->line_length = 0U;
    transport->line[0] = '\0';
}

static bool send_status_query(companion_esp12f_at_transport_t *transport, uint32_t now_ms) {
    const size_t command_length = strlen(transport->command);
    transport->network_status_valid = false;
    transport->network_available = false;
    if (!transport->send(transport->send_context, (const uint8_t *)transport->command,
                         command_length)) {
        fail(transport, COMPANION_ESP12F_AT_REASON_SEND_FAILED);
        return false;
    }
    transport->deadline_ms = now_ms + transport->timeout_ms;
    transport->state = COMPANION_ESP12F_AT_WAITING;
    return true;
}

static bool parse_status_code(const char *line, uint8_t *status) {
    static const char prefix[] = "STATUS:";
    const char *value;

    if (line == NULL || status == NULL || strncmp(line, prefix, sizeof(prefix) - 1U) != 0) {
        return false;
    }
    value = line + sizeof(prefix) - 1U;
    if (value[0] < '0' || value[0] > '5' || value[1] != '\0') {
        return false;
    }
    *status = (uint8_t)(value[0] - '0');
    return true;
}

static void process_line(companion_esp12f_at_transport_t *transport, uint32_t now_ms) {
    static const char status_prefix[] = "STATUS:";
    if (strstr(transport->line, "ACTION_") != NULL) {
        fail(transport, COMPANION_ESP12F_AT_REASON_ACTION_FORBIDDEN);
    } else if (strncmp(transport->line, status_prefix, sizeof(status_prefix) - 1U) == 0) {
        uint8_t status;
        if (!parse_status_code(transport->line, &status)) {
            fail(transport, COMPANION_ESP12F_AT_REASON_INVALID_STATUS);
            return;
        }
        /* CIPSTATUS 4 describes disconnected TCP sessions, not Wi-Fi state. */
        transport->network_status_valid = status != 4U;
        transport->network_available = status == 2U || status == 3U;
        transport->deadline_ms = now_ms + transport->timeout_ms;
    } else if (strcmp(transport->line, "OK") == 0) {
        transport->state = COMPANION_ESP12F_AT_READY;
        transport->reason = COMPANION_ESP12F_AT_REASON_OK;
    } else if (strstr(transport->line, "ERROR") != NULL ||
               strstr(transport->line, "CLOSED") != NULL) {
        fail(transport, COMPANION_ESP12F_AT_REASON_MODULE_ERROR);
    } else if (transport->state == COMPANION_ESP12F_AT_WAITING) {
        transport->deadline_ms = now_ms + transport->timeout_ms;
    }
    transport->line_length = 0U;
    transport->line[0] = '\0';
}

void companion_esp12f_at_transport_init(companion_esp12f_at_transport_t *transport,
                                        companion_esp12f_at_send_fn send, void *send_context,
                                        uint32_t timeout_ms, uint32_t retry_limit) {
    if (transport == NULL) {
        return;
    }
    *transport = (companion_esp12f_at_transport_t){.send = send,
                                                   .send_context = send_context,
                                                   .timeout_ms = timeout_ms,
                                                   .retry_limit = retry_limit,
                                                   .state = COMPANION_ESP12F_AT_IDLE,
                                                   .reason = COMPANION_ESP12F_AT_REASON_NONE};
    (void)strcpy(transport->command, "AT+CIPSTATUS\r\n");
}

bool companion_esp12f_at_transport_start(companion_esp12f_at_transport_t *transport,
                                         uint32_t now_ms) {
    if (transport == NULL || transport->send == NULL || transport->timeout_ms == 0U) {
        if (transport != NULL) {
            fail(transport, COMPANION_ESP12F_AT_REASON_INVALID_CONFIGURATION);
        }
        return false;
    }
    transport->retries_used = 0U;
    transport->reason = COMPANION_ESP12F_AT_REASON_NONE;
    transport->line_length = 0U;
    transport->line[0] = '\0';
    return send_status_query(transport, now_ms);
}

void companion_esp12f_at_transport_step(companion_esp12f_at_transport_t *transport,
                                        uint32_t now_ms) {
    if (transport == NULL || transport->state != COMPANION_ESP12F_AT_WAITING ||
        !is_due(now_ms, transport->deadline_ms)) {
        return;
    }
    if (transport->retries_used >= transport->retry_limit) {
        fail(transport, COMPANION_ESP12F_AT_REASON_TIMEOUT);
        return;
    }
    transport->retries_used++;
    (void)send_status_query(transport, now_ms);
}

void companion_esp12f_at_transport_receive(companion_esp12f_at_transport_t *transport,
                                           const uint8_t *bytes, size_t length, uint32_t now_ms) {
    size_t index;
    if (transport == NULL || bytes == NULL || transport->state != COMPANION_ESP12F_AT_WAITING) {
        return;
    }
    for (index = 0U; index < length && transport->state == COMPANION_ESP12F_AT_WAITING; ++index) {
        const char byte = (char)bytes[index];
        if (byte == '\r') {
            continue;
        }
        if (byte == '\n') {
            if (transport->line_length > 0U) {
                process_line(transport, now_ms);
            }
            continue;
        }
        if (transport->line_length + 1U >= sizeof(transport->line)) {
            fail(transport, COMPANION_ESP12F_AT_REASON_LINE_OVERFLOW);
            continue;
        }
        transport->line[transport->line_length++] = byte;
        transport->line[transport->line_length] = '\0';
        if (strstr(transport->line, "ACTION_") != NULL) {
            fail(transport, COMPANION_ESP12F_AT_REASON_ACTION_FORBIDDEN);
        }
    }
}
