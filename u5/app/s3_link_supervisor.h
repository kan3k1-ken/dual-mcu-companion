#ifndef COMPANION_U5_S3_LINK_SUPERVISOR_H
#define COMPANION_U5_S3_LINK_SUPERVISOR_H

#include <stdbool.h>
#include <stdint.h>

#include "companion_contracts.h"

#define COMPANION_U5_S3_LINK_HEARTBEAT_TIMEOUT_MS (5000U)

typedef enum {
    COMPANION_U5_S3_LINK_UNKNOWN = 0,
    COMPANION_U5_S3_LINK_HEALTHY,
    COMPANION_U5_S3_LINK_UNAVAILABLE
} companion_u5_s3_link_state_t;

typedef struct {
    bool present;
    bool verified;
    /* True only when the adapter observed a new CRC-verified frame since the
     * previous snapshot. A retained heartbeat is represented by present=false
     * at the adapter boundary so it cannot be mistaken for a replay. */
    bool updated;
    uint32_t sequence;
    uint32_t received_at_ms;
} companion_u5_s3_link_heartbeat_t;

typedef struct {
    bool has_heartbeat;
    bool recovery_required;
    uint32_t last_sequence;
    uint32_t last_seen_ms;
    companion_u5_s3_link_state_t state;
} companion_u5_s3_link_supervisor_t;

typedef struct {
    bool valid;
    bool healthy;
    companion_u5_s3_link_state_t state;
} companion_u5_s3_link_result_t;

/*
 * Owner: U5 runtime task. The caller serializes the supervisor state and
 * supplies facts already verified by a future UART adapter. Valid heartbeat
 * facts are strictly newer, verified, and fresh under modulo-2^32 time. This
 * function performs no UART parsing, CRC, I/O, allocation, blocking, or
 * physical action. It is not an ISR interface.
 */
companion_u5_s3_link_result_t
companion_u5_s3_link_supervise(companion_u5_s3_link_supervisor_t *state,
                               const companion_u5_s3_link_heartbeat_t *heartbeat, uint32_t now_ms);

#endif
