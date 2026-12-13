#ifndef STM32U5XX_H
#define STM32U5XX_H

#include <stdint.h>

typedef struct {
    volatile uint32_t BDCR;
} RCC_TypeDef;

typedef struct {
    volatile uint32_t DBPR;
} PWR_TypeDef;

typedef struct {
    volatile uint32_t KR;
    volatile uint32_t PR;
    volatile uint32_t RLR;
    volatile uint32_t SR;
    volatile uint32_t WINR;
} IWDG_TypeDef;

extern RCC_TypeDef companion_test_rcc;
extern PWR_TypeDef companion_test_pwr;
extern IWDG_TypeDef companion_test_iwdg;

#define RCC (&companion_test_rcc)
#define PWR (&companion_test_pwr)
#define IWDG (&companion_test_iwdg)

#define PWR_DBPR_DBP (UINT32_C(1) << 0U)
#define RCC_BDCR_LSION (UINT32_C(1) << 26U)
#define RCC_BDCR_LSIRDY (UINT32_C(1) << 27U)
#define IWDG_PR_PR UINT32_C(7)
#define IWDG_RLR_RL UINT32_C(0x0FFF)
#define IWDG_SR_PVU (UINT32_C(1) << 0U)
#define IWDG_SR_RVU (UINT32_C(1) << 1U)
#define IWDG_SR_WVU (UINT32_C(1) << 2U)
#define IWDG_WINR_WIN UINT32_C(0x0FFF)

#endif
