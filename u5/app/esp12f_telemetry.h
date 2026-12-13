#ifndef COMPANION_U5_ESP12F_TELEMETRY_H
#define COMPANION_U5_ESP12F_TELEMETRY_H
#include <stdbool.h>
#include <stdint.h>
#define COMPANION_ESP12F_MAX_PAYLOAD_BYTES (512U)
typedef enum {
    COMPANION_ESP12F_TELEMETRY = 0,
    COMPANION_ESP12F_DIAGNOSTIC,
    COMPANION_ESP12F_ACTION_REQUEST,
    COMPANION_ESP12F_KIND_COUNT
} companion_esp12f_kind_t;
typedef enum {
    COMPANION_ESP12F_REASON_OK = 0,
    COMPANION_ESP12F_REASON_INVALID_INPUT,
    COMPANION_ESP12F_REASON_AUTH_REQUIRED,
    COMPANION_ESP12F_REASON_PAYLOAD_INVALID,
    COMPANION_ESP12F_REASON_ACTION_FORBIDDEN
} companion_esp12f_reason_t;
typedef struct {
    companion_esp12f_kind_t kind;
    bool authenticated;
    uint32_t payload_bytes;
} companion_esp12f_request_t;
typedef struct {
    bool accepted;
    companion_esp12f_reason_t reason;
} companion_esp12f_result_t;
/* U5-side admission only; no network, UART, action, or safety-state side effect. */
companion_esp12f_result_t companion_esp12f_admit(const companion_esp12f_request_t *request);
#endif
