#include "u5_vl53l1x_hal_backend.h"

#include "i2c.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

I2C_HandleTypeDef hi2c2;
GPIO_TypeDef companion_test_gpiob;
DWT_Type companion_test_dwt;
uint32_t SystemCoreClock = 160000000U;

static unsigned sequence;
static unsigned deinit_order;
static unsigned force_reset_order;
static unsigned release_reset_order;
static unsigned gpio_init_order;
static unsigned init_order;
static unsigned analog_filter_order;
static unsigned digital_filter_order;
static unsigned scl_pulses;
static unsigned release_sda_after_pulses;
static bool sda_stuck;
static bool scl_stuck;
static bool scl_commanded_high;
static bool sda_commanded_high;
static bool stop_started;
static bool stop_generated;
static HAL_StatusTypeDef init_result;

static int require(bool condition, const char *message) {
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        return 1;
    }
    return 0;
}

static void reset_fixture(void) {
    (void)memset(&hi2c2, 0, sizeof(hi2c2));
    sequence = 0U;
    deinit_order = 0U;
    force_reset_order = 0U;
    release_reset_order = 0U;
    gpio_init_order = 0U;
    init_order = 0U;
    analog_filter_order = 0U;
    digital_filter_order = 0U;
    scl_pulses = 0U;
    release_sda_after_pulses = 0U;
    sda_stuck = false;
    scl_stuck = false;
    scl_commanded_high = true;
    sda_commanded_high = true;
    stop_started = false;
    stop_generated = false;
    init_result = HAL_OK;
}

void companion_test_i2c2_force_reset(void) { force_reset_order = ++sequence; }
void companion_test_i2c2_release_reset(void) { release_reset_order = ++sequence; }
void companion_test_gpiob_clock_enable(void) { ++sequence; }

HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef *handle) {
    (void)handle;
    deinit_order = ++sequence;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *handle) {
    (void)handle;
    init_order = ++sequence;
    return init_result;
}

HAL_StatusTypeDef HAL_I2CEx_ConfigAnalogFilter(I2C_HandleTypeDef *handle, uint32_t enabled) {
    (void)handle;
    (void)enabled;
    analog_filter_order = ++sequence;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_I2CEx_ConfigDigitalFilter(I2C_HandleTypeDef *handle, uint32_t coefficient) {
    (void)handle;
    (void)coefficient;
    digital_filter_order = ++sequence;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *handle, uint16_t device_address,
                                   uint16_t register_address, uint32_t register_size,
                                   uint8_t *bytes, uint16_t byte_count, uint32_t timeout_ms) {
    (void)handle;
    (void)device_address;
    (void)register_address;
    (void)register_size;
    (void)bytes;
    (void)byte_count;
    (void)timeout_ms;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *handle, uint16_t device_address,
                                    uint16_t register_address, uint32_t register_size,
                                    uint8_t *bytes, uint16_t byte_count, uint32_t timeout_ms) {
    (void)handle;
    (void)device_address;
    (void)register_address;
    (void)register_size;
    (void)bytes;
    (void)byte_count;
    (void)timeout_ms;
    return HAL_OK;
}

void HAL_GPIO_Init(GPIO_TypeDef *port, GPIO_InitTypeDef *config) {
    (void)port;
    gpio_init_order = ++sequence;
    if (config->Pin != (GPIO_PIN_13 | GPIO_PIN_14) || config->Mode != GPIO_MODE_OUTPUT_OD) {
        gpio_init_order = 0U;
    }
}

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint32_t pins, GPIO_PinState state) {
    (void)port;
    if ((pins & GPIO_PIN_13) != 0U) {
        const bool was_high = scl_commanded_high;
        scl_commanded_high = state == GPIO_PIN_SET;
        if (!was_high && scl_commanded_high) {
            ++scl_pulses;
            if (release_sda_after_pulses != 0U && scl_pulses >= release_sda_after_pulses) {
                sda_stuck = false;
            }
        }
    }
    if ((pins & GPIO_PIN_14) != 0U) {
        const bool was_high = sda_commanded_high;
        sda_commanded_high = state == GPIO_PIN_SET;
        if (was_high && !sda_commanded_high && scl_commanded_high) {
            stop_started = true;
        } else if (!was_high && sda_commanded_high && scl_commanded_high && stop_started) {
            stop_generated = true;
        }
    }
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint32_t pin) {
    (void)port;
    if (pin == GPIO_PIN_13) {
        return !scl_stuck && scl_commanded_high ? GPIO_PIN_SET : GPIO_PIN_RESET;
    }
    if (pin == GPIO_PIN_14) {
        return !sda_stuck && sda_commanded_high ? GPIO_PIN_SET : GPIO_PIN_RESET;
    }
    return GPIO_PIN_SET;
}

uint32_t HAL_GetTick(void) { return 0U; }

bool companion_u5_vl53l1x_target_init(companion_u5_vl53l1x_target_backend_t *backend,
                                      const companion_u5_vl53l1x_target_bus_t *bus,
                                      const companion_u5_vl53l1x_target_config_t *config) {
    if (backend == NULL || bus == NULL || config == NULL) {
        return false;
    }
    *backend = (companion_u5_vl53l1x_target_backend_t){
        .bus = *bus,
        .config = *config,
        .initialized = true,
    };
    return true;
}

static bool initialize_and_recover(void) {
    companion_u5_vl53l1x_target_backend_t backend;
    companion_u5_vl53l1x_target_config_t config = {0};
    if (!companion_u5_vl53l1x_hal_backend_init(&backend, &config) ||
        backend.bus.recover_bus == NULL) {
        return false;
    }
    return backend.bus.recover_bus(backend.bus.context);
}

static int test_stuck_sda_is_clocked_free_before_hal_restore(void) {
    reset_fixture();
    hi2c2.ErrorCode = 32U;
    sda_stuck = true;
    release_sda_after_pulses = 3U;

    if (require(initialize_and_recover(), "recover callback clears a releasable SDA") ||
        require(scl_pulses == 3U, "only the required SCL pulses are emitted") ||
        require(stop_generated, "a STOP is generated after both lines release") ||
        require(deinit_order < force_reset_order && force_reset_order < release_reset_order,
                "I2C2 deinit precedes peripheral reset") ||
        require(release_reset_order < gpio_init_order && gpio_init_order < init_order,
                "GPIO bus clear precedes HAL restore") ||
        require(init_order < analog_filter_order && analog_filter_order < digital_filter_order,
                "HAL and both filters are restored in order") ||
        require(hi2c2.ErrorCode == HAL_I2C_ERROR_NONE, "successful recovery clears HAL error")) {
        return 1;
    }
    return 0;
}

static int test_permanently_stuck_sda_fails_after_nine_pulses(void) {
    reset_fixture();
    hi2c2.ErrorCode = 32U;
    sda_stuck = true;

    if (require(!initialize_and_recover(), "permanently low SDA fails closed") ||
        require(scl_pulses == 9U, "SDA recovery is bounded to nine SCL pulses") ||
        require(!stop_generated, "STOP is not claimed while SDA remains low") ||
        require(init_order != 0U, "HAL pin ownership is restored after failed bus clear")) {
        return 1;
    }
    return 0;
}

int main(void) {
    if (test_stuck_sda_is_clocked_free_before_hal_restore() != 0 ||
        test_permanently_stuck_sda_fails_after_nine_pulses() != 0) {
        return 1;
    }
    return 0;
}
