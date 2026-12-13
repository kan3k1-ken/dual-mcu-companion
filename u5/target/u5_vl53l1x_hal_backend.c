#include "u5_vl53l1x_hal_backend.h"

#include "i2c.h"
#include "main.h"

#include <limits.h>
#include <stddef.h>

static uint32_t g_vl53l1x_hal_failure_status;
static uint32_t g_vl53l1x_hal_failure_error;

enum {
    COMPANION_U5_I2C2_BUS_CLEAR_PULSES = 9U,
    COMPANION_U5_I2C2_BUS_CLEAR_DELAY_CYCLES = 64U,
};

static bool record_hal_result(HAL_StatusTypeDef status) {
    if (status != HAL_OK) {
        g_vl53l1x_hal_failure_status = (uint32_t)status;
        g_vl53l1x_hal_failure_error = hi2c2.ErrorCode;
        return false;
    }
    return true;
}

static void hal_set_xshut(void *context, bool enabled) {
    (void)context;
    HAL_GPIO_WritePin(VL53L1X_XSHUT_GPIO_Port, VL53L1X_XSHUT_Pin,
                      enabled ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void hal_delay_ms(void *context, uint32_t milliseconds) {
    const uint32_t cycles_per_ms = SystemCoreClock / 1000U;
    const uint32_t start = DWT->CYCCNT;
    const uint32_t start_tick = HAL_GetTick();
    const uint64_t cycles = (uint64_t)cycles_per_ms * milliseconds;
    const uint32_t max_polls =
        milliseconds > (UINT32_MAX - 1000U) / 100000U ? UINT32_MAX : milliseconds * 100000U + 1000U;
    uint32_t polls = 0U;

    (void)context;
    if (milliseconds == 0U || cycles_per_ms == 0U) {
        return;
    }
    /* This callback is used during pre-scheduler sensor discovery. The
     * FreeRTOS port owns SysTick, so HAL_Delay would never observe progress. */
    /* DWT is a useful high-resolution source, but it is not a liveness
     * authority: a debugger configuration or low-power transition can stop
     * CYCCNT. HAL_GetTick and the poll guard provide independent termination
     * conditions so a missing clock cannot starve the runtime/UI tasks. */
    while ((uint64_t)(uint32_t)(DWT->CYCCNT - start) < cycles &&
           (uint32_t)(HAL_GetTick() - start_tick) < milliseconds && polls++ < max_polls) {
    }
}

static void bus_clear_delay(void) {
    for (volatile uint32_t cycle = 0U; cycle < COMPANION_U5_I2C2_BUS_CLEAR_DELAY_CYCLES; ++cycle) {
        __NOP();
    }
}

static bool hal_recover_bus(void *context) {
    GPIO_InitTypeDef gpio = {0};
    bool lines_released = true;
    bool hal_restored;

    (void)context;
    if (HAL_I2C_DeInit(&hi2c2) != HAL_OK) {
        lines_released = false;
    }
    __HAL_RCC_I2C2_FORCE_RESET();
    __HAL_RCC_I2C2_RELEASE_RESET();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13 | GPIO_PIN_14, GPIO_PIN_SET);
    gpio.Pin = GPIO_PIN_13 | GPIO_PIN_14;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);

    for (uint32_t pulse = 0U; pulse < COMPANION_U5_I2C2_BUS_CLEAR_PULSES &&
                              HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_14) == GPIO_PIN_RESET;
         ++pulse) {
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_RESET);
        bus_clear_delay();
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_SET);
        bus_clear_delay();
        if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_13) == GPIO_PIN_RESET) {
            lines_released = false;
            break;
        }
    }
    if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_13) == GPIO_PIN_RESET ||
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_14) == GPIO_PIN_RESET) {
        lines_released = false;
    } else {
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_RESET);
        bus_clear_delay();
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_SET);
        bus_clear_delay();
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_SET);
        bus_clear_delay();
    }

    hal_restored = HAL_I2C_Init(&hi2c2) == HAL_OK &&
                   HAL_I2CEx_ConfigAnalogFilter(&hi2c2, I2C_ANALOGFILTER_ENABLE) == HAL_OK &&
                   HAL_I2CEx_ConfigDigitalFilter(&hi2c2, 0U) == HAL_OK;
    if (lines_released && hal_restored) {
        hi2c2.ErrorCode = HAL_I2C_ERROR_NONE;
        return true;
    }
    g_vl53l1x_hal_failure_status = (uint32_t)HAL_ERROR;
    g_vl53l1x_hal_failure_error = hi2c2.ErrorCode;
    return false;
}

static bool hal_read_registers(void *context, uint16_t register_address, uint8_t *bytes,
                               uint32_t byte_count, uint32_t timeout_ms) {
    (void)context;
    if (bytes == NULL || byte_count == 0U || byte_count > UINT16_MAX) {
        return false;
    }
    return record_hal_result(HAL_I2C_Mem_Read(&hi2c2, COMPANION_U5_VL53L1X_I2C_ADDRESS_7BIT << 1U,
                                              register_address, I2C_MEMADD_SIZE_16BIT, bytes,
                                              (uint16_t)byte_count, timeout_ms));
}

static bool hal_write_registers(void *context, uint16_t register_address, const uint8_t *bytes,
                                uint32_t byte_count, uint32_t timeout_ms) {
    (void)context;
    if (bytes == NULL || byte_count == 0U || byte_count > UINT16_MAX) {
        return false;
    }
    return record_hal_result(HAL_I2C_Mem_Write(&hi2c2, COMPANION_U5_VL53L1X_I2C_ADDRESS_7BIT << 1U,
                                               register_address, I2C_MEMADD_SIZE_16BIT,
                                               (uint8_t *)bytes, (uint16_t)byte_count, timeout_ms));
}

uint32_t companion_u5_vl53l1x_hal_failure_status(void) { return g_vl53l1x_hal_failure_status; }

uint32_t companion_u5_vl53l1x_hal_failure_error(void) { return g_vl53l1x_hal_failure_error; }

bool companion_u5_vl53l1x_hal_backend_init(companion_u5_vl53l1x_target_backend_t *backend,
                                           const companion_u5_vl53l1x_target_config_t *config) {
    const companion_u5_vl53l1x_target_bus_t bus = {
        .context = NULL,
        .set_xshut = hal_set_xshut,
        .delay_ms = hal_delay_ms,
        .recover_bus = hal_recover_bus,
        .read_registers = hal_read_registers,
        .write_registers = hal_write_registers,
    };
    return companion_u5_vl53l1x_target_init(backend, &bus, config);
}
