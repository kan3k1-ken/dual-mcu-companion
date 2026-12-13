#ifndef COMPANION_U5_DHT22_TARGET_BACKEND_H
#define COMPANION_U5_DHT22_TARGET_BACKEND_H

#include "u5_dht22_decoder.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_DHT22_START_LOW_US (2000U)
#define COMPANION_U5_DHT22_RESPONSE_TIMEOUT_US (120U)
#define COMPANION_U5_DHT22_BIT_TIMEOUT_US (110U)
#define COMPANION_U5_DHT22_MIN_INTERVAL_US (2000000U)
/* A transient DHT22 checksum or timing failure must not make the UI flicker
 * to UNKNOWN. Environmental data is advisory only, so retain the most recent
 * checksum-valid sample briefly, then fail closed rather than publish stale
 * values indefinitely. */
#define COMPANION_U5_DHT22_STALE_GRACE_US (6000000U)

typedef void (*companion_u5_dht22_set_output_fn)(void *context, bool drive_low);
typedef void (*companion_u5_dht22_set_input_fn)(void *context);
typedef bool (*companion_u5_dht22_read_level_fn)(void *context);
typedef void (*companion_u5_dht22_delay_us_fn)(void *context, uint32_t microseconds);
typedef uint32_t (*companion_u5_dht22_micros_fn)(void *context);
/* Optional pair that protects only the response/data capture window. The
 * initial start-low pulse deliberately remains preemptible. */
typedef void (*companion_u5_dht22_capture_critical_fn)(void *context);

typedef enum {
    COMPANION_U5_DHT22_TARGET_RESULT_NONE = 0,
    COMPANION_U5_DHT22_TARGET_RESULT_RESPONSE_TIMEOUT,
    COMPANION_U5_DHT22_TARGET_RESULT_BIT_TIMEOUT,
    COMPANION_U5_DHT22_TARGET_RESULT_DECODE_REJECTED,
    COMPANION_U5_DHT22_TARGET_RESULT_VALID_SAMPLE,
    /* Preserve BIT_TIMEOUT for legacy consumers while reporting the edge. */
    COMPANION_U5_DHT22_TARGET_RESULT_BIT_RISE_TIMEOUT,
    COMPANION_U5_DHT22_TARGET_RESULT_BIT_FALL_TIMEOUT
} companion_u5_dht22_target_result_t;

typedef struct {
    void *context;
    companion_u5_dht22_set_output_fn set_output;
    companion_u5_dht22_set_input_fn set_input;
    companion_u5_dht22_read_level_fn read_level;
    companion_u5_dht22_delay_us_fn delay_us;
    companion_u5_dht22_micros_fn micros;
    companion_u5_dht22_capture_critical_fn enter_capture_critical;
    companion_u5_dht22_capture_critical_fn exit_capture_critical;
} companion_u5_dht22_target_bus_t;

typedef struct {
    companion_u5_dht22_target_bus_t bus;
    companion_u5_dht22_sample_t cached_sample;
    /* last_read_us throttles bus transactions; last_valid_us bounds cache age. */
    uint32_t last_read_us;
    uint32_t last_valid_us;
    bool has_sample;
    /* A failed transaction is still a physical attempt and must observe the
     * DHT22 minimum interval even after the valid cache expires. */
    bool has_attempted_read;
    uint32_t read_attempts;
    uint32_t valid_samples;
    uint32_t response_timeouts;
    uint32_t bit_timeouts;
    uint32_t bit_rise_timeouts;
    uint32_t bit_fall_timeouts;
    uint32_t decode_rejections;
    /* Last physical transaction result. Cached reads intentionally do not
     * overwrite this so one-hertz telemetry retains a real failure cause. */
    companion_u5_dht22_target_result_t last_result;
    companion_u5_dht22_result_t last_decoder_result;
    bool initialized;
} companion_u5_dht22_target_backend_t;

bool companion_u5_dht22_target_backend_init(companion_u5_dht22_target_backend_t *backend,
                                            const companion_u5_dht22_target_bus_t *bus);

/* Synchronous task-context read. The bus is returned to input/high-impedance
 * mode on every exit. A cached sample is used inside the DHT22 2 s interval. */
bool companion_u5_dht22_target_backend_read(companion_u5_dht22_target_backend_t *backend,
                                            uint32_t now_us, companion_u5_dht22_sample_t *sample);

#endif
