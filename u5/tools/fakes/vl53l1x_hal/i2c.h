#ifndef COMPANION_TEST_VL53L1X_I2C_H
#define COMPANION_TEST_VL53L1X_I2C_H

#include <stdint.h>

typedef enum { HAL_OK = 0U, HAL_ERROR = 1U, HAL_BUSY = 2U, HAL_TIMEOUT = 3U } HAL_StatusTypeDef;
typedef enum { GPIO_PIN_RESET = 0U, GPIO_PIN_SET = 1U } GPIO_PinState;

typedef struct {
    uint32_t ErrorCode;
} I2C_HandleTypeDef;

typedef struct {
    uint32_t Pin;
    uint32_t Mode;
    uint32_t Pull;
    uint32_t Speed;
    uint32_t Alternate;
} GPIO_InitTypeDef;

typedef struct {
    uint32_t unused;
} GPIO_TypeDef;

typedef struct {
    volatile uint32_t CYCCNT;
} DWT_Type;

extern I2C_HandleTypeDef hi2c2;
extern GPIO_TypeDef companion_test_gpiob;
extern DWT_Type companion_test_dwt;
extern uint32_t SystemCoreClock;

#define GPIOB (&companion_test_gpiob)
#define DWT (&companion_test_dwt)
#define GPIO_PIN_13 (UINT32_C(1) << 13U)
#define GPIO_PIN_14 (UINT32_C(1) << 14U)
#define GPIO_MODE_OUTPUT_OD UINT32_C(1)
#define GPIO_NOPULL UINT32_C(0)
#define GPIO_SPEED_FREQ_LOW UINT32_C(0)
#define I2C_ANALOGFILTER_ENABLE UINT32_C(1)
#define I2C_MEMADD_SIZE_16BIT UINT32_C(2)
#define HAL_I2C_ERROR_NONE UINT32_C(0)

void companion_test_i2c2_force_reset(void);
void companion_test_i2c2_release_reset(void);
void companion_test_gpiob_clock_enable(void);

#define __HAL_RCC_I2C2_FORCE_RESET() companion_test_i2c2_force_reset()
#define __HAL_RCC_I2C2_RELEASE_RESET() companion_test_i2c2_release_reset()
#define __HAL_RCC_GPIOB_CLK_ENABLE() companion_test_gpiob_clock_enable()
#define __NOP() ((void)0)

HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_I2CEx_ConfigAnalogFilter(I2C_HandleTypeDef *handle, uint32_t enabled);
HAL_StatusTypeDef HAL_I2CEx_ConfigDigitalFilter(I2C_HandleTypeDef *handle, uint32_t coefficient);
HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *handle, uint16_t device_address,
                                   uint16_t register_address, uint32_t register_size,
                                   uint8_t *bytes, uint16_t byte_count, uint32_t timeout_ms);
HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *handle, uint16_t device_address,
                                    uint16_t register_address, uint32_t register_size,
                                    uint8_t *bytes, uint16_t byte_count, uint32_t timeout_ms);
void HAL_GPIO_Init(GPIO_TypeDef *port, GPIO_InitTypeDef *config);
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint32_t pins, GPIO_PinState state);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint32_t pin);
uint32_t HAL_GetTick(void);

#endif
