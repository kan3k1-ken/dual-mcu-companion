#include "main.h"
#include "gpdma.h"
#include "spi.h"
#include "u5_flash_ecc_fault.h"

extern DMA_HandleTypeDef handle_GPDMA1_Channel0;
extern DMA_HandleTypeDef handle_GPDMA1_Channel1;
extern volatile uint32_t g_u5_lcd_dma_irq_count;
extern volatile uint32_t g_u5_lcd_spi_irq_count;

volatile uint32_t g_u5_fault_exception_number;
volatile uint32_t g_u5_fault_cfsr;
volatile uint32_t g_u5_fault_hfsr;
volatile uint32_t g_u5_fault_mmfar;
volatile uint32_t g_u5_fault_bfar;
volatile uint32_t g_u5_fault_pc;
volatile uint32_t g_u5_fault_lr;
volatile uint32_t g_u5_fault_xpsr;

__attribute__((used, noinline)) static void capture_fault(uint32_t *stack, uint32_t exc_return) {
    g_u5_fault_exception_number = __get_IPSR();
    g_u5_fault_cfsr = SCB->CFSR;
    g_u5_fault_hfsr = SCB->HFSR;
    g_u5_fault_mmfar = SCB->MMFAR;
    g_u5_fault_bfar = SCB->BFAR;
    if (stack != NULL) {
        g_u5_fault_pc = stack[6];
        g_u5_fault_lr = stack[5];
        g_u5_fault_xpsr = stack[7];
    } else {
        g_u5_fault_pc = 0U;
        g_u5_fault_lr = exc_return;
        g_u5_fault_xpsr = 0U;
    }
    __DSB();
    for (;;) {
        __WFI();
    }
}

__attribute__((used, noinline)) static void capture_nmi(uint32_t *stack, uint32_t exc_return) {
    const uint32_t eccr = FLASH->ECCR;
    const uint32_t pc = stack == NULL ? 0U : stack[6];
    const uint32_t lr = stack == NULL ? exc_return : stack[5];
    const uint32_t xpsr = stack == NULL ? 0U : stack[7];

    if (companion_u5_flash_ecc_fault_capture(eccr, __get_IPSR(), pc, lr, xpsr)) {
        __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ECCD);
        capture_fault(stack, exc_return);
    }
    HAL_RCC_NMI_IRQHandler();
}

__attribute__((naked)) void NMI_Handler(void) {
    __asm volatile("tst lr, #4\n"
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "mov r1, lr\n"
                   "b capture_nmi\n");
}

__attribute__((naked)) void HardFault_Handler(void) {
    __asm volatile("tst lr, #4\n"
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "mov r1, lr\n"
                   "b capture_fault\n");
}
__attribute__((naked)) void MemManage_Handler(void) {
    __asm volatile("tst lr, #4\n"
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "mov r1, lr\n"
                   "b capture_fault\n");
}
__attribute__((naked)) void BusFault_Handler(void) {
    __asm volatile("tst lr, #4\n"
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "mov r1, lr\n"
                   "b capture_fault\n");
}
__attribute__((naked)) void UsageFault_Handler(void) {
    __asm volatile("tst lr, #4\n"
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "mov r1, lr\n"
                   "b capture_fault\n");
}

/* CubeMX 6.18.1 can emit unresolved template tokens in stm32u5xx_it.c for
 * this migrated project. Keep the generated file excluded and own only the
 * vectors used by the project. FreeRTOS owns SVC/PendSV/SysTick in its port. */
void EXTI5_IRQHandler(void) { HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_5); }

void GPDMA1_Channel0_IRQHandler(void) {
    g_u5_lcd_dma_irq_count++;
    HAL_DMA_IRQHandler(&handle_GPDMA1_Channel0);
}

void GPDMA1_Channel1_IRQHandler(void) { HAL_DMA_IRQHandler(&handle_GPDMA1_Channel1); }

void SPI1_IRQHandler(void) {
    g_u5_lcd_spi_irq_count++;
    HAL_SPI_IRQHandler(&hspi1);
}
