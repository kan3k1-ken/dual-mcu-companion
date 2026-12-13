#include "rng.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned fail_at, oscillator_calls, mux_calls, rng_calls;
static unsigned clock_enables, clock_disables, rng_disables;
void HAL_RNG_MspInit(RNG_HandleTypeDef *);
void HAL_RNG_MspDeInit(RNG_HandleTypeDef *);
void test_rng_clock_enable(void) { ++clock_enables; }
void test_rng_clock_disable(void) { ++clock_disables; }
void test_rng_disable(RNG_HandleTypeDef *h) {
    assert(h == &hrng);
    ++rng_disables;
}
HAL_StatusTypeDef HAL_RCC_OscConfig(RCC_OscInitTypeDef *c) {
    ++oscillator_calls;
    assert(c->OscillatorType == RCC_OSCILLATORTYPE_HSI48);
    assert(c->HSI48State == RCC_HSI48_ON && c->PLL.PLLState == RCC_PLL_NONE);
    return fail_at == 1U ? HAL_ERROR : HAL_OK;
}
HAL_StatusTypeDef HAL_RCCEx_PeriphCLKConfig(RCC_PeriphCLKInitTypeDef *c) {
    ++mux_calls;
    assert(c->PeriphClockSelection == RCC_PERIPHCLK_RNG);
    assert(c->RngClockSelection == RCC_RNGCLKSOURCE_HSI48 && oscillator_calls == 1U);
    return fail_at == 2U ? HAL_ERROR : HAL_OK;
}
HAL_StatusTypeDef HAL_RNG_Init(RNG_HandleTypeDef *h) {
    ++rng_calls;
    assert(h->Instance == RNG && h->Init.ClockErrorDetection == RNG_CED_ENABLE);
    assert(mux_calls == 1U);
    HAL_RNG_MspInit(h);
    return fail_at == 3U ? HAL_ERROR : HAL_OK;
}
static void reset(unsigned failure) {
    fail_at = failure;
    oscillator_calls = mux_calls = rng_calls = 0U;
    clock_enables = clock_disables = rng_disables = 0U;
    memset(&hrng, 0, sizeof(hrng));
}
int main(void) {
    reset(0U);
    assert(MX_RNG_Init());
    assert(oscillator_calls == 1U && mux_calls == 1U && rng_calls == 1U);
    assert(clock_enables == 1U && clock_disables == 0U && rng_disables == 0U);
    HAL_RNG_MspDeInit(&hrng);
    assert(clock_disables == 1U);
    reset(1U);
    assert(!MX_RNG_Init());
    assert(mux_calls == 0U && rng_calls == 0U && clock_enables == 0U);
    reset(2U);
    assert(!MX_RNG_Init());
    assert(rng_calls == 0U && clock_enables == 0U);
    reset(3U);
    assert(!MX_RNG_Init());
    assert(clock_enables == 1U && clock_disables == 1U && rng_disables == 1U);
    RNG_HandleTypeDef other = {0};
    HAL_RNG_MspInit(&other);
    HAL_RNG_MspDeInit(&other);
    assert(clock_enables == 1U && clock_disables == 1U);
    puts("U5 RNG initialization: 5 HAL-boundary cases passed (no silicon evidence)");
    return 0;
}
