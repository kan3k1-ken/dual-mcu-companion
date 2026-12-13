#ifndef COMPANION_U5_SENSOR_ACQUISITION_RUNTIME_H
#define COMPANION_U5_SENSOR_ACQUISITION_RUNTIME_H

#include "u5_sensor_snapshot_adapter.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Owner: the U5 runtime task. The callback samples all configured peripherals
 * and links into the two output structures in task context. It must not be
 * called from an ISR, must not allocate or block indefinitely, and must leave
 * both outputs untouched when it returns false.
 */
typedef bool (*companion_u5_sensor_acquire_fn)(void *context, uint32_t now_ms,
                                               companion_u5_sensor_snapshot_t *sensors,
                                               companion_u5_link_snapshot_t *links);

typedef enum {
    COMPANION_U5_SENSOR_SOURCE_DHT22 = 0,
    COMPANION_U5_SENSOR_SOURCE_VL53L1X,
    COMPANION_U5_SENSOR_SOURCE_MPU6050,
    COMPANION_U5_SENSOR_SOURCE_POWER_ADC,
    COMPANION_U5_SENSOR_SOURCE_S3_UART,
    COMPANION_U5_SENSOR_SOURCE_ESP12F_UART,
    COMPANION_U5_SENSOR_SOURCE_COUNT
} companion_u5_sensor_source_t;

typedef struct {
    uint32_t sample_attempts;
    uint32_t sample_successes;
    uint32_t sample_failures;
    uint32_t sample_age_ms;
    uint32_t last_interval_ms;
    uint32_t jitter_ms;
    uint32_t last_success_at_ms;
    bool valid;
} companion_u5_sensor_source_metrics_t;

typedef struct {
    uint32_t sample_attempts;
    uint32_t sample_successes;
    uint32_t sample_failures;
    uint32_t sample_age_ms;
    uint32_t last_interval_ms;
    uint32_t jitter_ms;
    uint32_t sampled_at_ms;
} companion_u5_sensor_acquisition_metrics_t;

typedef struct {
    companion_u5_sensor_acquire_fn acquire;
    void *context;
    uint32_t max_age_ms;
    companion_u5_sensor_snapshot_t sensors;
    companion_u5_link_snapshot_t links;
    uint32_t sequence;
    uint32_t sampled_at_ms;
    uint32_t last_attempt_at_ms;
    uint32_t previous_interval_ms;
    companion_u5_sensor_acquisition_metrics_t metrics;
    companion_u5_sensor_source_metrics_t source_metrics[COMPANION_U5_SENSOR_SOURCE_COUNT];
    uint32_t source_last_attempt_at_ms[COMPANION_U5_SENSOR_SOURCE_COUNT];
    uint32_t source_previous_interval_ms[COMPANION_U5_SENSOR_SOURCE_COUNT];
    bool source_has_attempt[COMPANION_U5_SENSOR_SOURCE_COUNT];
    bool has_attempt;
    bool valid;
} companion_u5_sensor_acquisition_runtime_t;

/* No I/O or allocation. max_age_ms must be nonzero. */
bool companion_u5_sensor_acquisition_runtime_init(
    companion_u5_sensor_acquisition_runtime_t *runtime, companion_u5_sensor_acquire_fn acquire,
    void *context, uint32_t max_age_ms);

/* Calls the injected acquisition callback once and atomically publishes a full pair. */
bool companion_u5_sensor_acquisition_runtime_step(
    companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms);

/* Copies the newest pair only while it remains within the freshness bound. */
bool companion_u5_sensor_acquisition_runtime_read(
    const companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms,
    companion_u5_sensor_snapshot_t *sensors, companion_u5_link_snapshot_t *links,
    uint32_t *sequence);

/* Returns fixed-memory acquisition health counters and timing statistics. */
bool companion_u5_sensor_acquisition_runtime_get_metrics(
    const companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms,
    companion_u5_sensor_acquisition_metrics_t *metrics);

/* Returns one source's fixed-memory freshness and loss counters. */
bool companion_u5_sensor_acquisition_runtime_get_source_metrics(
    const companion_u5_sensor_acquisition_runtime_t *runtime, companion_u5_sensor_source_t source,
    uint32_t now_ms, companion_u5_sensor_source_metrics_t *metrics);

/* Returns the timestamp of the currently published valid snapshot. */
bool companion_u5_sensor_acquisition_runtime_get_sample_timestamp(
    const companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t *sampled_at_ms);

#endif
