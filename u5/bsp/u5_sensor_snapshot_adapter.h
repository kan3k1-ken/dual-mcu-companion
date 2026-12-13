#ifndef COMPANION_U5_SENSOR_SNAPSHOT_ADAPTER_H
#define COMPANION_U5_SENSOR_SNAPSHOT_ADAPTER_H

#include "runtime_coordinator.h"
#include "uart_protocol.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /* Sampling history affects presentation only. Validity gates live use. */
    bool environment_sample_seen;
    bool tof_sample_seen;
    bool imu_sample_seen;
    bool tof_valid;
    bool tof_clear;
    uint16_t tof_distance_mm;
    bool imu_valid;
    bool imu_stable;
    int16_t pitch_deg100;
    int16_t roll_deg100;
    bool stop_requested;
    companion_environment_sample_t environment;
    companion_u5_power_input_t power;
    companion_physical_resource_state_t camera_privacy_state;
    companion_physical_resource_state_t microphone_privacy_state;
} companion_u5_sensor_snapshot_t;

typedef struct {
    bool s3_network_available;
    bool esp12f_network_available;
    bool esp12f_observed;
    companion_u5_s3_link_heartbeat_t s3_heartbeat;
} companion_u5_link_snapshot_t;

typedef struct {
    companion_environment_config_t environment_config;
} companion_u5_sensor_snapshot_config_t;

/*
 * Converts already-acquired peripheral/link facts into one coherent U5 runtime
 * and safety snapshot. Callers own GPIO, I2C, ADC, UART, timing and freshness
 * verification. Missing/invalid safety facts fail closed; this adapter never
 * performs I/O, allocations, delays, register access or ISR work.
 */
bool companion_u5_sensor_snapshot_build(const companion_u5_sensor_snapshot_config_t *config,
                                        const companion_u5_sensor_snapshot_t *sensors,
                                        const companion_u5_link_snapshot_t *links, uint32_t now_ms,
                                        companion_u5_runtime_input_t *runtime_input,
                                        companion_safety_inputs_t *safety_inputs);

/* Projects one already freshness-checked local snapshot into the identity-free
 * U5-to-S3 telemetry contract. The receiver supplies its own timestamp. */
companion_uart_u5_telemetry_frame_t
companion_u5_sensor_snapshot_to_telemetry(const companion_u5_sensor_snapshot_t *sensors,
                                          companion_safety_state_t safety_state, uint32_t sequence,
                                          bool esp12f_observed, bool esp12f_online);

#endif
