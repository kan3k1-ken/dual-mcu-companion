#ifndef COMPANION_U5_MPU6050_MOTION_ADAPTER_H
#define COMPANION_U5_MPU6050_MOTION_ADAPTER_H

#include <stdbool.h>
#include <stdint.h>

/* MPU6050 supports acceleration full-scale ranges through +/-16 g. */
#define COMPANION_U5_MPU6050_MAX_ACCELERATION_MAGNITUDE_MG (16000)
#define COMPANION_U5_MPU6050_MAX_GYRO_RATE_MDPS (2000000)
#define COMPANION_U5_MPU6050_STATIONARY_GYRO_RATE_MDPS (5000)

typedef enum {
    COMPANION_U5_IMU_RESULT_OK = 0,
    COMPANION_U5_IMU_RESULT_INVALID_ARGUMENT,
    COMPANION_U5_IMU_RESULT_IDENTITY_UNVERIFIED,
    COMPANION_U5_IMU_RESULT_TIMESTAMP_INVALID,
    COMPANION_U5_IMU_RESULT_SAMPLE_INVALID,
    COMPANION_U5_IMU_RESULT_ACCELERATION_OUT_OF_RANGE,
    COMPANION_U5_IMU_RESULT_GYRO_RATE_OUT_OF_RANGE
} companion_u5_imu_result_t;

typedef struct {
    int32_t acceleration_min_mg;
    int32_t acceleration_max_mg;
    int32_t maximum_gyro_rate_mdps;
    uint32_t maximum_sample_age_ms;
} companion_u5_imu_config_t;

typedef struct {
    bool identity_verified;
    bool sample_valid;
    int32_t acceleration_mg[3];
    int32_t gyro_rate_mdps[3];
    uint32_t sampled_at_ms;
} companion_u5_imu_sample_t;

typedef struct {
    bool valid;
    bool stable;
    int32_t acceleration_mg[3];
    int32_t gyro_rate_mdps[3];
    uint32_t sampled_at_ms;
    int16_t pitch_deg100;
    int16_t roll_deg100;
} companion_u5_imu_projection_t;

typedef struct {
    companion_u5_imu_config_t config;
    bool identity_verified;
} companion_u5_mpu6050_motion_adapter_t;

companion_u5_imu_result_t
companion_u5_mpu6050_motion_init(companion_u5_mpu6050_motion_adapter_t *adapter,
                                 const companion_u5_imu_config_t *config);

companion_u5_imu_result_t
companion_u5_mpu6050_motion_set_identity(companion_u5_mpu6050_motion_adapter_t *adapter,
                                         bool verified);

companion_u5_imu_result_t
companion_u5_mpu6050_motion_project(const companion_u5_mpu6050_motion_adapter_t *adapter,
                                    uint32_t now_ms, const companion_u5_imu_sample_t *sample,
                                    companion_u5_imu_projection_t *projection);

bool companion_u5_mpu6050_sampling_should_acquire(uint32_t now_ms, uint32_t next_sample_ms,
                                                  bool cache_present, uint32_t cached_at_ms,
                                                  uint32_t maximum_cache_age_ms,
                                                  bool *use_cached_projection);

#endif
