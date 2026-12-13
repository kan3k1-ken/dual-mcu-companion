#include "u5_mpu6050_motion_adapter.h"

#include "companion_contracts.h"

#include <stddef.h>

static void clear_projection(companion_u5_imu_projection_t *projection) {
    if (projection != NULL) {
        *projection = (companion_u5_imu_projection_t){0};
    }
}

static bool config_valid(const companion_u5_imu_config_t *config) {
    return config != NULL && config->acceleration_min_mg >= 0 &&
           config->acceleration_min_mg <= config->acceleration_max_mg &&
           config->acceleration_max_mg <= COMPANION_U5_MPU6050_MAX_ACCELERATION_MAGNITUDE_MG &&
           config->maximum_gyro_rate_mdps >= 0 &&
           config->maximum_gyro_rate_mdps <= COMPANION_U5_MPU6050_MAX_GYRO_RATE_MDPS &&
           config->maximum_sample_age_ms > 0U &&
           config->maximum_sample_age_ms < COMPANION_MAX_MONOTONIC_INTERVAL_MS;
}

static int32_t abs_i32(int32_t value) {
    return value < 0 ? (value == INT32_MIN ? INT32_MAX : -value) : value;
}

static uint32_t isqrt_u64(uint64_t value) {
    uint64_t bit = UINT64_C(1) << 62;
    uint64_t result = 0U;
    while (bit > value)
        bit >>= 2;
    while (bit != 0U) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)result;
}

static int16_t atan2_deg100(int32_t y, int32_t x) {
    int32_t ay = abs_i32(y);
    int32_t ax = abs_i32(x);
    int32_t z;
    int32_t angle;
    if (ay == 0 && ax == 0)
        return 0;
    if (ax >= ay) {
        z = (ay * 1000) / (ax == 0 ? 1 : ax);
        angle = z * (4500 + 1400 * (1000 - z) / 1000) / 1000;
    } else {
        z = (ax * 1000) / ay;
        angle = 9000 - z * (4500 + 1400 * (1000 - z) / 1000) / 1000;
    }
    if (x < 0)
        angle = 18000 - angle;
    if (y < 0)
        angle = -angle;
    return (int16_t)angle;
}

companion_u5_imu_result_t
companion_u5_mpu6050_motion_init(companion_u5_mpu6050_motion_adapter_t *adapter,
                                 const companion_u5_imu_config_t *config) {
    if (adapter == NULL || !config_valid(config)) {
        return COMPANION_U5_IMU_RESULT_INVALID_ARGUMENT;
    }
    adapter->config = *config;
    adapter->identity_verified = false;
    return COMPANION_U5_IMU_RESULT_OK;
}

companion_u5_imu_result_t
companion_u5_mpu6050_motion_set_identity(companion_u5_mpu6050_motion_adapter_t *adapter,
                                         bool verified) {
    if (adapter == NULL) {
        return COMPANION_U5_IMU_RESULT_INVALID_ARGUMENT;
    }
    adapter->identity_verified = verified;
    return verified ? COMPANION_U5_IMU_RESULT_OK : COMPANION_U5_IMU_RESULT_IDENTITY_UNVERIFIED;
}

companion_u5_imu_result_t
companion_u5_mpu6050_motion_project(const companion_u5_mpu6050_motion_adapter_t *adapter,
                                    uint32_t now_ms, const companion_u5_imu_sample_t *sample,
                                    companion_u5_imu_projection_t *projection) {
    int64_t acceleration_square;
    int64_t minimum_square;
    int64_t maximum_square;
    uint32_t age_ms;

    clear_projection(projection);
    if (adapter == NULL || sample == NULL || projection == NULL) {
        return COMPANION_U5_IMU_RESULT_INVALID_ARGUMENT;
    }
    if (!adapter->identity_verified || !sample->identity_verified) {
        return COMPANION_U5_IMU_RESULT_IDENTITY_UNVERIFIED;
    }
    age_ms = now_ms - sample->sampled_at_ms;
    if (age_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS ||
        age_ms > adapter->config.maximum_sample_age_ms) {
        return COMPANION_U5_IMU_RESULT_TIMESTAMP_INVALID;
    }
    if (!sample->sample_valid) {
        return COMPANION_U5_IMU_RESULT_SAMPLE_INVALID;
    }
    for (size_t axis = 0U; axis < 3U; ++axis) {
        if (abs_i32(sample->acceleration_mg[axis]) >
            COMPANION_U5_MPU6050_MAX_ACCELERATION_MAGNITUDE_MG) {
            return COMPANION_U5_IMU_RESULT_ACCELERATION_OUT_OF_RANGE;
        }
    }
    acceleration_square = (int64_t)sample->acceleration_mg[0] * sample->acceleration_mg[0] +
                          (int64_t)sample->acceleration_mg[1] * sample->acceleration_mg[1] +
                          (int64_t)sample->acceleration_mg[2] * sample->acceleration_mg[2];
    minimum_square =
        (int64_t)adapter->config.acceleration_min_mg * adapter->config.acceleration_min_mg;
    maximum_square =
        (int64_t)adapter->config.acceleration_max_mg * adapter->config.acceleration_max_mg;
    const bool acceleration_in_stable_band =
        acceleration_square >= minimum_square && acceleration_square <= maximum_square;
    bool gyro_in_stationary_band = true;
    for (size_t axis = 0U; axis < 3U; ++axis) {
        if (abs_i32(sample->gyro_rate_mdps[axis]) > adapter->config.maximum_gyro_rate_mdps) {
            return COMPANION_U5_IMU_RESULT_GYRO_RATE_OUT_OF_RANGE;
        }
        if (abs_i32(sample->gyro_rate_mdps[axis]) >
            COMPANION_U5_MPU6050_STATIONARY_GYRO_RATE_MDPS) {
            gyro_in_stationary_band = false;
        }
    }
    projection->valid = true;
    projection->stable = acceleration_in_stable_band && gyro_in_stationary_band;
    projection->sampled_at_ms = sample->sampled_at_ms;
    for (size_t axis = 0U; axis < 3U; ++axis) {
        projection->acceleration_mg[axis] = sample->acceleration_mg[axis];
        projection->gyro_rate_mdps[axis] = sample->gyro_rate_mdps[axis];
    }
    projection->pitch_deg100 = atan2_deg100(
        -sample->acceleration_mg[0],
        (int32_t)isqrt_u64((uint64_t)sample->acceleration_mg[1] * sample->acceleration_mg[1] +
                           (uint64_t)sample->acceleration_mg[2] * sample->acceleration_mg[2]));
    projection->roll_deg100 = atan2_deg100(sample->acceleration_mg[1], sample->acceleration_mg[2]);
    return COMPANION_U5_IMU_RESULT_OK;
}

bool companion_u5_mpu6050_sampling_should_acquire(uint32_t now_ms, uint32_t next_sample_ms,
                                                  bool cache_present, uint32_t cached_at_ms,
                                                  uint32_t maximum_cache_age_ms,
                                                  bool *use_cached_projection) {
    uint32_t cache_age_ms;

    if (use_cached_projection == NULL) {
        return false;
    }
    *use_cached_projection = false;
    if ((int32_t)(now_ms - next_sample_ms) >= 0) {
        return true;
    }
    if (!cache_present || maximum_cache_age_ms == 0U ||
        maximum_cache_age_ms >= COMPANION_MAX_MONOTONIC_INTERVAL_MS) {
        return false;
    }
    cache_age_ms = now_ms - cached_at_ms;
    if (cache_age_ms < COMPANION_MAX_MONOTONIC_INTERVAL_MS &&
        cache_age_ms <= maximum_cache_age_ms) {
        *use_cached_projection = true;
    }
    return false;
}
