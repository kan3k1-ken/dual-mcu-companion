/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file    rng.c
 * @brief   This file provides code for the configuration
 *          of the RNG instances.
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2026 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "rng.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

RNG_HandleTypeDef hrng;

/* RNG is optional: failure disables COTA, never the safety/UI runtime.
 * Clock source and CED
 * configuration are derived from the isolated CubeMX
 * output. Enable HSI48 locally without
 * changing the system PLL or other clocks.
 * Call once in task context with a running HAL tick,
 * before UART COTA enable. */
bool MX_RNG_Init(void) {
    RCC_OscInitTypeDef oscillator = {0};
    RCC_PeriphCLKInitTypeDef clock = {0};
    oscillator.OscillatorType = RCC_OSCILLATORTYPE_HSI48;
    oscillator.HSI48State = RCC_HSI48_ON;
    oscillator.PLL.PLLState = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK)
        return false;
    clock.PeriphClockSelection = RCC_PERIPHCLK_RNG;
    clock.RngClockSelection = RCC_RNGCLKSOURCE_HSI48;
    if (HAL_RCCEx_PeriphCLKConfig(&clock) != HAL_OK)
        return false;
    hrng.Instance = RNG;
    hrng.Init.ClockErrorDetection = RNG_CED_ENABLE;
    if (HAL_RNG_Init(&hrng) != HAL_OK) {
        /* No retry, no reuse of partially initialized RNG or stale data. */
        __HAL_RNG_DISABLE(&hrng);
        __HAL_RCC_RNG_CLK_DISABLE();
        return false;
    }
    return true;
}

void HAL_RNG_MspInit(RNG_HandleTypeDef *rngHandle) {
    if (rngHandle->Instance == RNG)
        __HAL_RCC_RNG_CLK_ENABLE();
}
void HAL_RNG_MspDeInit(RNG_HandleTypeDef *rngHandle) {

    if (rngHandle->Instance == RNG) {
        /* USER CODE BEGIN RNG_MspDeInit 0 */

        /* USER CODE END RNG_MspDeInit 0 */
        /* Peripheral clock disable */
        __HAL_RCC_RNG_CLK_DISABLE();
        /* USER CODE BEGIN RNG_MspDeInit 1 */

        /* USER CODE END RNG_MspDeInit 1 */
    }
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
