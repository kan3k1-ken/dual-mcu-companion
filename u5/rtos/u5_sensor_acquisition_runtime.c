#include "u5_sensor_acquisition_runtime.h"

#include <stddef.h>

static bool valid_privacy_state(companion_physical_resource_state_t state) {
    return state >= COMPANION_PHYSICAL_RESOURCE_UNKNOWN &&
           state <= COMPANION_PHYSICAL_RESOURCE_ENABLED;
}

static bool valid_snapshot(const companion_u5_sensor_snapshot_t *sensors,
                           const companion_u5_link_snapshot_t *links) {
    return sensors != NULL && links != NULL && valid_privacy_state(sensors->camera_privacy_state) &&
           valid_privacy_state(sensors->microphone_privacy_state);
}

static uint32_t next_sequence(uint32_t sequence) {
    ++sequence;
    return sequence == 0U ? 1U : sequence;
}

static void record_attempt(companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms) {
    runtime->metrics.sample_attempts++;
    if (runtime->has_attempt) {
        runtime->metrics.last_interval_ms = (uint32_t)(now_ms - runtime->last_attempt_at_ms);
        runtime->metrics.jitter_ms =
            runtime->metrics.last_interval_ms > runtime->previous_interval_ms
                ? runtime->metrics.last_interval_ms - runtime->previous_interval_ms
                : runtime->previous_interval_ms - runtime->metrics.last_interval_ms;
        runtime->previous_interval_ms = runtime->metrics.last_interval_ms;
    } else {
        runtime->has_attempt = true;
    }
    runtime->last_attempt_at_ms = now_ms;
}

static void record_source_attempt(companion_u5_sensor_acquisition_runtime_t *runtime,
                                  companion_u5_sensor_source_t source, uint32_t now_ms,
                                  bool success) {
    companion_u5_sensor_source_metrics_t *metrics = &runtime->source_metrics[source];
    metrics->sample_attempts++;
    if (runtime->source_has_attempt[source]) {
        metrics->last_interval_ms = (uint32_t)(now_ms - runtime->source_last_attempt_at_ms[source]);
        metrics->jitter_ms =
            metrics->last_interval_ms > runtime->source_previous_interval_ms[source]
                ? metrics->last_interval_ms - runtime->source_previous_interval_ms[source]
                : runtime->source_previous_interval_ms[source] - metrics->last_interval_ms;
        runtime->source_previous_interval_ms[source] = metrics->last_interval_ms;
    } else {
        runtime->source_has_attempt[source] = true;
    }
    runtime->source_last_attempt_at_ms[source] = now_ms;
    if (success) {
        metrics->sample_successes++;
        metrics->valid = true;
        metrics->last_success_at_ms = now_ms;
    } else {
        metrics->sample_failures++;
        metrics->valid = false;
    }
}

static void record_source_metrics(companion_u5_sensor_acquisition_runtime_t *runtime,
                                  uint32_t now_ms, const companion_u5_sensor_snapshot_t *sensors,
                                  const companion_u5_link_snapshot_t *links) {
    const bool source_valid[COMPANION_U5_SENSOR_SOURCE_COUNT] = {
        sensors->environment.valid,
        sensors->tof_valid,
        sensors->imu_valid,
        sensors->power.sample_valid,
        links->s3_heartbeat.present && links->s3_heartbeat.verified,
        links->esp12f_network_available,
    };
    for (companion_u5_sensor_source_t source = COMPANION_U5_SENSOR_SOURCE_DHT22;
         source < COMPANION_U5_SENSOR_SOURCE_COUNT; ++source) {
        record_source_attempt(runtime, source, now_ms, source_valid[source]);
    }
}

bool companion_u5_sensor_acquisition_runtime_init(
    companion_u5_sensor_acquisition_runtime_t *runtime, companion_u5_sensor_acquire_fn acquire,
    void *context, uint32_t max_age_ms) {
    if (runtime == NULL || acquire == NULL || max_age_ms == 0U) {
        return false;
    }
    *runtime = (companion_u5_sensor_acquisition_runtime_t){
        .acquire = acquire,
        .context = context,
        .max_age_ms = max_age_ms,
    };
    return true;
}

bool companion_u5_sensor_acquisition_runtime_step(
    companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms) {
    companion_u5_sensor_snapshot_t sensors = {0};
    companion_u5_link_snapshot_t links = {0};

    if (runtime == NULL || runtime->acquire == NULL) {
        return false;
    }
    record_attempt(runtime, now_ms);
    if (!runtime->acquire(runtime->context, now_ms, &sensors, &links) ||
        !valid_snapshot(&sensors, &links)) {
        runtime->metrics.sample_failures++;
        return false;
    }

    /* Publish only after the callback produced a complete valid pair. The
     * consumer can therefore never observe a half-refreshed sensor set. */
    sensors.environment_sample_seen =
        runtime->sensors.environment_sample_seen || sensors.environment.valid;
    sensors.tof_sample_seen = runtime->sensors.tof_sample_seen || sensors.tof_valid;
    sensors.imu_sample_seen = runtime->sensors.imu_sample_seen || sensors.imu_valid;
    runtime->sensors = sensors;
    runtime->links = links;
    runtime->sequence = next_sequence(runtime->sequence);
    runtime->sampled_at_ms = now_ms;
    runtime->valid = true;
    runtime->metrics.sample_successes++;
    runtime->metrics.sampled_at_ms = now_ms;
    record_source_metrics(runtime, now_ms, &sensors, &links);
    return true;
}

bool companion_u5_sensor_acquisition_runtime_read(
    const companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms,
    companion_u5_sensor_snapshot_t *sensors, companion_u5_link_snapshot_t *links,
    uint32_t *sequence) {
    if (runtime == NULL || sensors == NULL || links == NULL || sequence == NULL ||
        !runtime->valid || (uint32_t)(now_ms - runtime->sampled_at_ms) > runtime->max_age_ms) {
        return false;
    }
    *sensors = runtime->sensors;
    *links = runtime->links;
    *sequence = runtime->sequence;
    return true;
}

bool companion_u5_sensor_acquisition_runtime_get_metrics(
    const companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t now_ms,
    companion_u5_sensor_acquisition_metrics_t *metrics) {
    if (runtime == NULL || metrics == NULL) {
        return false;
    }
    *metrics = runtime->metrics;
    metrics->sample_age_ms = runtime->valid ? (uint32_t)(now_ms - runtime->sampled_at_ms) : 0U;
    metrics->sampled_at_ms = runtime->valid ? runtime->sampled_at_ms : 0U;
    return true;
}

bool companion_u5_sensor_acquisition_runtime_get_source_metrics(
    const companion_u5_sensor_acquisition_runtime_t *runtime, companion_u5_sensor_source_t source,
    uint32_t now_ms, companion_u5_sensor_source_metrics_t *metrics) {
    if (runtime == NULL || metrics == NULL || source >= COMPANION_U5_SENSOR_SOURCE_COUNT) {
        return false;
    }
    *metrics = runtime->source_metrics[source];
    if (metrics->valid) {
        metrics->sample_age_ms = (uint32_t)(now_ms - metrics->last_success_at_ms);
    } else {
        metrics->sample_age_ms = 0U;
    }
    return true;
}

bool companion_u5_sensor_acquisition_runtime_get_sample_timestamp(
    const companion_u5_sensor_acquisition_runtime_t *runtime, uint32_t *sampled_at_ms) {
    if (runtime == NULL || sampled_at_ms == NULL || !runtime->valid) {
        return false;
    }
    *sampled_at_ms = runtime->sampled_at_ms;
    return true;
}
