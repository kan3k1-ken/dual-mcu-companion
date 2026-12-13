#ifndef COMPANION_U5_MPU6050_TARGET_BACKEND_H
#define COMPANION_U5_MPU6050_TARGET_BACKEND_H

#include "u5_mpu6050_motion_adapter.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_MPU6050_REGISTER_PWR_MGMT_1 (0x6BU)
#define COMPANION_U5_MPU6050_REGISTER_GYRO_CONFIG (0x1BU)
#define COMPANION_U5_MPU6050_REGISTER_ACCEL_CONFIG (0x1CU)
#define COMPANION_U5_MPU6050_REGISTER_ACCEL_XOUT_H (0x3BU)
#define COMPANION_U5_MPU6050_REGISTER_WHO_AM_I (0x75U)
#define COMPANION_U5_MPU6050_WHO_AM_I_EXPECTED (0x68U)
#define COMPANION_U5_MPU6050_RESET_DELAY_MS (100U)

typedef enum {
    COMPANION_U5_MPU6050_INIT_NOT_ATTEMPTED = 0U,
    COMPANION_U5_MPU6050_INIT_RESET_WRITE = 1U,
    COMPANION_U5_MPU6050_INIT_WAKE_WRITE = 2U,
    COMPANION_U5_MPU6050_INIT_IDENTITY_READ = 3U,
    COMPANION_U5_MPU6050_INIT_IDENTITY_MISMATCH = 4U,
    COMPANION_U5_MPU6050_INIT_GYRO_CONFIG_WRITE = 5U,
    COMPANION_U5_MPU6050_INIT_ACCEL_CONFIG_WRITE = 6U,
    COMPANION_U5_MPU6050_INIT_READY = 7U
} companion_u5_mpu6050_init_stage_t;

typedef bool (*companion_u5_mpu6050_write_register_fn)(void *context, uint8_t register_address,
                                                       uint8_t value);
typedef bool (*companion_u5_mpu6050_read_registers_fn)(void *context, uint8_t register_address,
                                                       uint8_t *bytes, uint32_t byte_count);
typedef void (*companion_u5_mpu6050_delay_ms_fn)(void *context, uint32_t delay_ms);

typedef struct {
    void *context;
    companion_u5_mpu6050_write_register_fn write_register;
    companion_u5_mpu6050_read_registers_fn read_registers;
    companion_u5_mpu6050_delay_ms_fn delay_ms;
} companion_u5_mpu6050_target_bus_t;

typedef struct {
    companion_u5_mpu6050_target_bus_t bus;
    bool identity_verified;
    companion_u5_mpu6050_init_stage_t init_stage;
    uint8_t last_identity;
} companion_u5_mpu6050_target_backend_t;

bool companion_u5_mpu6050_target_backend_init(companion_u5_mpu6050_target_backend_t *backend,
                                              const companion_u5_mpu6050_target_bus_t *bus);

bool companion_u5_mpu6050_target_backend_read(const companion_u5_mpu6050_target_backend_t *backend,
                                              uint32_t now_ms, companion_u5_imu_sample_t *sample);

#endif
