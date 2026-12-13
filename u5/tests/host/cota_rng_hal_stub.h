#ifndef COTA_RNG_HAL_STUB_H
#define COTA_RNG_HAL_STUB_H
/* Production rng.c with deterministic HAL faults; not silicon evidence. */
#define __MAIN_H
#include <stdint.h>
typedef enum { HAL_OK, HAL_ERROR } HAL_StatusTypeDef;
typedef struct {
    uint32_t PLLState;
} test_pll_t;
typedef struct {
    uint32_t OscillatorType, HSI48State;
    test_pll_t PLL;
} RCC_OscInitTypeDef;
typedef struct {
    uint32_t PeriphClockSelection, RngClockSelection;
} RCC_PeriphCLKInitTypeDef;
typedef struct {
    uint32_t ClockErrorDetection;
} test_rng_init_t;
typedef struct {
    void *Instance;
    test_rng_init_t Init;
} RNG_HandleTypeDef;
#define RNG ((void *)(uintptr_t)0x42)
#define RNG_CED_ENABLE 1U
#define RCC_OSCILLATORTYPE_HSI48 2U
#define RCC_HSI48_ON 3U
#define RCC_PLL_NONE 4U
#define RCC_PERIPHCLK_RNG 5U
#define RCC_RNGCLKSOURCE_HSI48 6U
void test_rng_clock_enable(void);
void test_rng_clock_disable(void);
void test_rng_disable(RNG_HandleTypeDef *);
#define __HAL_RCC_RNG_CLK_ENABLE() test_rng_clock_enable()
#define __HAL_RCC_RNG_CLK_DISABLE() test_rng_clock_disable()
#define __HAL_RNG_DISABLE(handle) test_rng_disable(handle)
HAL_StatusTypeDef HAL_RCC_OscConfig(RCC_OscInitTypeDef *);
HAL_StatusTypeDef HAL_RCCEx_PeriphCLKConfig(RCC_PeriphCLKInitTypeDef *);
HAL_StatusTypeDef HAL_RNG_Init(RNG_HandleTypeDef *);
#endif
