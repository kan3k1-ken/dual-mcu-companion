#include "u5_mpu6050_target_backend.h"

#include <stddef.h>

#define COMPANION_U5_MPU6050_SAMPLE_BYTES (14U)
#define COMPANION_U5_MPU6050_ACCEL_LSB_PER_G (16384)
#define COMPANION_U5_MPU6050_GYRO_LSB_PER_DPS_NUMERATOR (164)

static int16_t read_be_i16(const uint8_t *bytes) {
    return (int16_t)(((uint16_t)bytes[0] << 8U) | bytes[1]);
}

static int32_t acceleration_to_mg(int16_t raw) {
    return ((int32_t)raw * 1000) / COMPANION_U5_MPU6050_ACCEL_LSB_PER_G;
}

static int32_t gyro_to_mdps(int16_t raw) {
    /* +/-2000 dps uses 16.4 LSB/(deg/s): raw * 10000 / 164 is mdps. */
    return ((int32_t)raw * 10000) / COMPANION_U5_MPU6050_GYRO_LSB_PER_DPS_NUMERATOR;
}

static void clear_sample(companion_u5_imu_sample_t *sample) {
    if (sample != NULL) {
        *sample = (companion_u5_imu_sample_t){0};
    }
}

static bool valid_bus(const companion_u5_mpu6050_target_bus_t *bus) {
    return bus != NULL && bus->write_register != NULL && bus->read_registers != NULL &&
           bus->delay_ms != NULL;
}

bool companion_u5_mpu6050_target_backend_init(companion_u5_mpu6050_target_backend_t *backend,
                                              const companion_u5_mpu6050_target_bus_t *bus) {
    uint8_t identity = 0U;

    if (backend == NULL || !valid_bus(bus)) {
        return false;
    }
    *backend = (companion_u5_mpu6050_target_backend_t){.bus = *bus};
    backend->init_stage = COMPANION_U5_MPU6050_INIT_RESET_WRITE;
    if (!backend->bus.write_register(backend->bus.context, COMPANION_U5_MPU6050_REGISTER_PWR_MGMT_1,
                                     0x80U)) {
        return false;
    }
    backend->bus.delay_ms(backend->bus.context, COMPANION_U5_MPU6050_RESET_DELAY_MS);
    backend->init_stage = COMPANION_U5_MPU6050_INIT_WAKE_WRITE;
    if (!backend->bus.write_register(backend->bus.context, COMPANION_U5_MPU6050_REGISTER_PWR_MGMT_1,
                                     0x00U)) {
        return false;
    }
    backend->init_stage = COMPANION_U5_MPU6050_INIT_IDENTITY_READ;
    if (!backend->bus.read_registers(backend->bus.context, COMPANION_U5_MPU6050_REGISTER_WHO_AM_I,
                                     &identity, 1U)) {
        return false;
    }
    backend->last_identity = identity;
    if (identity != COMPANION_U5_MPU6050_WHO_AM_I_EXPECTED) {
        backend->init_stage = COMPANION_U5_MPU6050_INIT_IDENTITY_MISMATCH;
        return false;
    }
    backend->init_stage = COMPANION_U5_MPU6050_INIT_GYRO_CONFIG_WRITE;
    if (!backend->bus.write_register(backend->bus.context,
                                     COMPANION_U5_MPU6050_REGISTER_GYRO_CONFIG, 0x18U)) {
        return false;
    }
    backend->init_stage = COMPANION_U5_MPU6050_INIT_ACCEL_CONFIG_WRITE;
    if (!backend->bus.write_register(backend->bus.context,
                                     COMPANION_U5_MPU6050_REGISTER_ACCEL_CONFIG, 0x00U)) {
        return false;
    }
    backend->identity_verified = true;
    backend->init_stage = COMPANION_U5_MPU6050_INIT_READY;
    return true;
}

bool companion_u5_mpu6050_target_backend_read(const companion_u5_mpu6050_target_backend_t *backend,
                                              uint32_t now_ms, companion_u5_imu_sample_t *sample) {
    uint8_t bytes[COMPANION_U5_MPU6050_SAMPLE_BYTES];
    bool read_ok;

    clear_sample(sample);
    if (backend == NULL || sample == NULL || !backend->identity_verified ||
        !valid_bus(&backend->bus)) {
        return false;
    }
    /* Never retry a failed transfer in the same call.  The target owner may
     * have timed out while another I2C1 client or recovery state owns the bus;
     * an immediate second transaction doubles the blocking window and can
     * starve the UI.  The caller's paced next sample is the retry boundary. */
    read_ok = backend->bus.read_registers(
        backend->bus.context, COMPANION_U5_MPU6050_REGISTER_ACCEL_XOUT_H, bytes, sizeof(bytes));
    if (!read_ok) {
        return false;
    }
    *sample = (companion_u5_imu_sample_t){
        .identity_verified = true,
        .sample_valid = true,
        .acceleration_mg =
            {
                acceleration_to_mg(read_be_i16(&bytes[0])),
                acceleration_to_mg(read_be_i16(&bytes[2])),
                acceleration_to_mg(read_be_i16(&bytes[4])),
            },
        .gyro_rate_mdps =
            {
                gyro_to_mdps(read_be_i16(&bytes[8])),
                gyro_to_mdps(read_be_i16(&bytes[10])),
                gyro_to_mdps(read_be_i16(&bytes[12])),
            },
        .sampled_at_ms = now_ms,
    };
    return true;
}
