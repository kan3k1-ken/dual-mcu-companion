#ifndef COMPANION_S3_PWA_STATE_API_H
#define COMPANION_S3_PWA_STATE_API_H

#include "lan_http_runtime.h"
#include "mood_history.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_PWA_STATE_JSON_CAPACITY (1024U)
#define COMPANION_S3_PWA_U5_MAX_AGE_MS (5000U)
#define COMPANION_S3_PWA_ENVIRONMENT_MAX_AGE_MS (30000U)

typedef enum {
    COMPANION_S3_PWA_STATE_STATUS = 0,
    COMPANION_S3_PWA_STATE_ENVIRONMENT,
    COMPANION_S3_PWA_STATE_HOME,
    COMPANION_S3_PWA_STATE_MOOD_WEEK,
    COMPANION_S3_PWA_STATE_ENDPOINT_COUNT
} companion_s3_pwa_state_endpoint_t;

typedef enum {
    COMPANION_S3_PWA_STATE_OK = 0,
    COMPANION_S3_PWA_STATE_INVALID_REQUEST,
    COMPANION_S3_PWA_STATE_AUTH_REQUIRED,
    COMPANION_S3_PWA_STATE_TIME_NOT_READY,
    COMPANION_S3_PWA_STATE_PERSISTENCE_UNAVAILABLE,
    COMPANION_S3_PWA_STATE_OUTPUT_TOO_SMALL
} companion_s3_pwa_state_reason_t;

typedef struct {
    bool u5_link_observed;
    bool u5_link_available;
    uint32_t u5_observed_ms;
    bool u5_telemetry_observed;
    uint32_t u5_telemetry_received_ms;
    companion_uart_u5_telemetry_frame_t u5_telemetry;
    bool u5_affect_observed;
    uint32_t u5_affect_received_ms;
    companion_uart_affect_context_frame_t u5_affect;
    companion_s3_mood_history_t mood_history;
    uint32_t mood_current_utc_day;
    bool mood_clock_ready;
    bool mood_persistence_ready;
    bool mood_history_committed;
    bool environment_valid;
    bool environment_sample_seen;
    int32_t temperature_milli_c;
    uint32_t humidity_milli_percent;
    uint32_t environment_observed_ms;
    bool esp12f_observed;
    companion_s3_connectivity_t esp12f_connectivity;
} companion_s3_pwa_source_facts_t;

typedef struct {
    bool accepted;
    companion_s3_pwa_state_reason_t reason;
    size_t json_length;
} companion_s3_pwa_state_result_t;

/* Serializes one authenticated read-only PWA projection. Source facts must be
 * server-owned and are never inferred from the request. No allocation, I/O,
 * identity/media disclosure, or hardware action occurs. */
companion_s3_pwa_state_result_t
companion_s3_pwa_state_render(const companion_s3_lan_http_runtime_t *runtime,
                              const companion_s3_pwa_source_facts_t *facts, uint32_t session_id,
                              uint32_t now_ms, companion_s3_pwa_state_endpoint_t endpoint,
                              char *output, size_t output_capacity);

/* Stores one decoded telemetry frame using the receiver's local monotonic time.
 * The frame never supplies a cross-board timestamp. */
bool companion_s3_pwa_source_facts_update_u5_telemetry(
    companion_s3_pwa_source_facts_t *facts, const companion_uart_u5_telemetry_frame_t *telemetry,
    uint32_t received_at_ms);

/* Stores identity-free affect context with receiver-local freshness timing. */
bool companion_s3_pwa_source_facts_update_u5_affect(
    companion_s3_pwa_source_facts_t *facts, const companion_uart_affect_context_frame_t *affect,
    uint32_t received_at_ms);

const char *companion_s3_pwa_state_reason_name(companion_s3_pwa_state_reason_t reason);
const char *companion_s3_pwa_state_http_status(companion_s3_pwa_state_reason_t reason);

#endif
