#include "u5_vl53l1x_adapter.h"
#include "u5_vl53l1x_target_backend.h"

#include <assert.h>
#include <stddef.h>

typedef struct {
    unsigned identity_reads;
    unsigned writes;
    unsigned xshut_transitions;
    unsigned bus_recoveries;
    bool fail_first_identity_read;
    bool transport_latched;
    bool bus_recovery_succeeds;
    bool return_wrong_identity;
    unsigned fail_write_number;
} target_bus_fixture_t;

static void set_xshut(void *context, bool enabled) {
    target_bus_fixture_t *fixture = context;
    (void)enabled;
    fixture->xshut_transitions++;
}

static void delay_ms(void *context, uint32_t milliseconds) {
    (void)context;
    (void)milliseconds;
}

static bool recover_bus(void *context) {
    target_bus_fixture_t *fixture = context;
    fixture->bus_recoveries++;
    if (!fixture->bus_recovery_succeeds) {
        return false;
    }
    fixture->transport_latched = false;
    return true;
}

static bool read_registers(void *context, uint16_t register_address, uint8_t *bytes,
                           uint32_t byte_count, uint32_t timeout_ms) {
    target_bus_fixture_t *fixture = context;
    (void)timeout_ms;
    assert(register_address == COMPANION_U5_VL53L1X_REGISTER_MODEL_ID);
    assert(byte_count == 2U);
    fixture->identity_reads++;
    if (fixture->fail_first_identity_read && fixture->identity_reads == 1U) {
        fixture->transport_latched = true;
        return false;
    }
    if (fixture->transport_latched) {
        return false;
    }
    const uint16_t identity =
        fixture->return_wrong_identity ? 0x0000U : COMPANION_U5_VL53L1X_MODEL_ID;
    bytes[0] = (uint8_t)(identity >> 8U);
    bytes[1] = (uint8_t)identity;
    return true;
}

static bool write_registers(void *context, uint16_t register_address, const uint8_t *bytes,
                            uint32_t byte_count, uint32_t timeout_ms) {
    target_bus_fixture_t *fixture = context;
    (void)register_address;
    (void)bytes;
    (void)byte_count;
    (void)timeout_ms;
    fixture->writes++;
    return fixture->fail_write_number == 0U || fixture->writes != fixture->fail_write_number;
}

static companion_u5_vl53l1x_target_config_t target_config(void) {
    return (companion_u5_vl53l1x_target_config_t){
        .tof = {.minimum_distance_mm = 20U,
                .maximum_distance_mm = 4000U,
                .maximum_transaction_ms = COMPANION_U5_VL53L1X_RUNTIME_TRANSACTION_MS},
        .xshut_low_delay_ms = 10U,
        .boot_delay_ms = 100U,
        .i2c_timeout_ms = 100U,
    };
}

static companion_u5_vl53l1x_target_bus_t target_bus(target_bus_fixture_t *fixture) {
    return (companion_u5_vl53l1x_target_bus_t){
        .context = fixture,
        .set_xshut = set_xshut,
        .delay_ms = delay_ms,
        .recover_bus = recover_bus,
        .read_registers = read_registers,
        .write_registers = write_registers,
    };
}

static void test_startup_failure_operation_is_retained(void) {
    companion_u5_vl53l1x_target_backend_t backend;

    target_bus_fixture_t read_failure = {.fail_first_identity_read = true};
    companion_u5_vl53l1x_target_bus_t bus = target_bus(&read_failure);
    companion_u5_vl53l1x_target_config_t config = target_config();
    assert(companion_u5_vl53l1x_target_init(&backend, &bus, &config));
    assert(!companion_u5_vl53l1x_target_boot(&backend, 1000U));
    assert(backend.last_failure_operation == COMPANION_U5_VL53L1X_OPERATION_MODEL_ID_READ);
    assert(backend.last_fault_reason == COMPANION_U5_VL53L1X_FAULT_TRANSPORT);

    target_bus_fixture_t wrong_identity = {.return_wrong_identity = true};
    bus = target_bus(&wrong_identity);
    assert(companion_u5_vl53l1x_target_init(&backend, &bus, &config));
    assert(!companion_u5_vl53l1x_target_boot(&backend, 1000U));
    assert(backend.state == COMPANION_U5_VL53L1X_TARGET_FAULT);
    assert(backend.last_failure_operation == COMPANION_U5_VL53L1X_OPERATION_MODEL_ID_VERIFY);
    assert(backend.last_fault_reason == COMPANION_U5_VL53L1X_FAULT_IDENTITY);
    assert(backend.last_failed_model_id == 0x0000U);

    target_bus_fixture_t config_failure = {.fail_write_number = 1U};
    bus = target_bus(&config_failure);
    assert(companion_u5_vl53l1x_target_init(&backend, &bus, &config));
    assert(!companion_u5_vl53l1x_target_boot(&backend, 1000U));
    assert(backend.last_failure_operation ==
           COMPANION_U5_VL53L1X_OPERATION_DEFAULT_CONFIGURATION_WRITE);

    target_bus_fixture_t start_failure = {.fail_write_number = 2U};
    bus = target_bus(&start_failure);
    assert(companion_u5_vl53l1x_target_init(&backend, &bus, &config));
    assert(!companion_u5_vl53l1x_target_boot(&backend, 1000U));
    assert(backend.last_failure_operation == COMPANION_U5_VL53L1X_OPERATION_RANGE_START_WRITE);
}

static void test_unavailable_backend_reenters_bounded_recovery(void) {
    target_bus_fixture_t fixture = {
        .fail_first_identity_read = true,
        .bus_recovery_succeeds = true,
    };
    companion_u5_vl53l1x_target_backend_t backend;
    const companion_u5_vl53l1x_target_bus_t bus = {
        .context = &fixture,
        .set_xshut = set_xshut,
        .delay_ms = delay_ms,
        .recover_bus = recover_bus,
        .read_registers = read_registers,
        .write_registers = write_registers,
    };
    const companion_u5_vl53l1x_target_config_t config = {
        .tof =
            {
                .minimum_distance_mm = 20U,
                .maximum_distance_mm = 4000U,
                .maximum_transaction_ms = COMPANION_U5_VL53L1X_RUNTIME_TRANSACTION_MS,
            },
        .xshut_low_delay_ms = 10U,
        .boot_delay_ms = 100U,
        .i2c_timeout_ms = 100U,
    };

    assert(companion_u5_vl53l1x_target_init(&backend, &bus, &config));
    assert(!companion_u5_vl53l1x_target_ensure_active(&backend, 999U));
    assert(fixture.identity_reads == 0U);
    assert(!companion_u5_vl53l1x_target_ensure_active(&backend, 1000U));
    assert(fixture.identity_reads == 1U);
    assert(backend.state == COMPANION_U5_VL53L1X_TARGET_FAULT);
    assert(!companion_u5_vl53l1x_target_ensure_active(&backend, 1999U));
    assert(fixture.identity_reads == 1U);
    assert(companion_u5_vl53l1x_target_ensure_active(&backend, 2000U));
    assert(fixture.identity_reads == 2U);
    assert(backend.state == COMPANION_U5_VL53L1X_TARGET_BOOTSTRAP_AWAITING_READY);
    assert(companion_u5_vl53l1x_target_ensure_active(&backend, 2001U));
    assert(fixture.identity_reads == 2U);
    assert(fixture.xshut_transitions == 5U);
    assert(fixture.bus_recoveries == 1U);
}

static void test_failed_bus_recovery_does_not_retry_sensor_io(void) {
    target_bus_fixture_t fixture = {
        .fail_first_identity_read = true,
        .bus_recovery_succeeds = false,
    };
    companion_u5_vl53l1x_target_backend_t backend;
    companion_u5_vl53l1x_target_bus_t bus = target_bus(&fixture);
    const companion_u5_vl53l1x_target_config_t config = target_config();

    assert(companion_u5_vl53l1x_target_init(&backend, &bus, &config));
    assert(!companion_u5_vl53l1x_target_boot(&backend, 0U));
    assert(fixture.identity_reads == 1U);
    assert(!companion_u5_vl53l1x_target_ensure_active(&backend, 1000U));
    assert(fixture.bus_recoveries == 1U);
    assert(fixture.identity_reads == 1U);
    assert(backend.state == COMPANION_U5_VL53L1X_TARGET_FAULT);
    assert(backend.last_failure_operation == COMPANION_U5_VL53L1X_OPERATION_BUS_RECOVERY);
}

int main(void) {
    companion_u5_tof_adapter_t adapter;
    companion_u5_tof_measurement_t measurement;
    const uint32_t expected_runtime_transaction_ms = 500U;
    const companion_u5_tof_config_t config = {
        .minimum_distance_mm = 20U,
        .maximum_distance_mm = 4000U,
        .maximum_transaction_ms = expected_runtime_transaction_ms,
    };

    assert(COMPANION_U5_VL53L1X_RUNTIME_TRANSACTION_MS == expected_runtime_transaction_ms);
    assert(companion_u5_tof_adapter_init(&adapter, &config) == COMPANION_U5_TOF_RESULT_OK);
    assert(companion_u5_tof_adapter_set_identity_verified(&adapter, true) ==
           COMPANION_U5_TOF_RESULT_OK);
    assert(companion_u5_tof_adapter_begin(&adapter, 1000U) == COMPANION_U5_TOF_RESULT_OK);
    assert(companion_u5_tof_adapter_complete(&adapter, 1000U + expected_runtime_transaction_ms,
                                             true, true, 200U,
                                             &measurement) == COMPANION_U5_TOF_RESULT_OK);
    assert(measurement.valid);

    assert(companion_u5_tof_adapter_begin(&adapter, 2000U) == COMPANION_U5_TOF_RESULT_OK);
    assert(companion_u5_tof_adapter_complete(&adapter, 2001U + expected_runtime_transaction_ms,
                                             true, true, 200U, &measurement) ==
           COMPANION_U5_TOF_RESULT_TIMESTAMP_INVALID);
    assert(!measurement.valid);
    test_unavailable_backend_reenters_bounded_recovery();
    test_failed_bus_recovery_does_not_retry_sensor_io();
    test_startup_failure_operation_is_retained();
    return 0;
}
