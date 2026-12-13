#include "companion_u5_bootloader.h"
#include "bootutil/bootutil.h"
#include "bootutil/fault_injection_hardening.h"
#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"
#include "u5_boot_recovery.h"
#include "stm32u5xx_hal.h"
#include "stm32u575xx.h"

volatile uint32_t companion_u5_bootloader_diagnostic_state;

__attribute__((noreturn)) static void fail_closed(uint32_t diagnostic) {
    companion_u5_bootloader_diagnostic_state = diagnostic;
    companion_u5_boot_recovery_report_diagnostic(diagnostic);
    __disable_irq();
    for (;;) {
        __WFI();
    }
}

static int response_is_valid(const struct boot_rsp *response, uint32_t *vector_address) {
    uint32_t header_size;
    if (response == NULL || response->br_hdr == NULL || vector_address == NULL ||
        response->br_flash_dev_id != FLASH_DEVICE_ID ||
        response->br_image_off != COMPANION_U5_PRIMARY_OFFSET) {
        return 0;
    }
    header_size = response->br_hdr->ih_hdr_size;
    if (header_size != COMPANION_U5_IMAGE_HEADER_BYTES ||
        header_size > COMPANION_U5_PRIMARY_END - COMPANION_U5_PRIMARY_ADDRESS) {
        return 0;
    }
    *vector_address = COMPANION_U5_PRIMARY_ADDRESS + header_size;
    return 1;
}

static int vectors_are_valid(uint32_t vector_address, uint32_t *stack_pointer,
                             uint32_t *reset_handler) {
    const uint32_t *vectors = (const uint32_t *)(uintptr_t)vector_address;
    uint32_t stack = vectors[0];
    uint32_t reset = vectors[1];
    if (stack < COMPANION_U5_SRAM_START || stack > COMPANION_U5_SRAM_END ||
        (stack & UINT32_C(0x7)) != 0u || (reset & 1u) == 0u ||
        reset < COMPANION_U5_PRIMARY_ADDRESS + COMPANION_U5_IMAGE_HEADER_BYTES + 1u ||
        reset >= COMPANION_U5_PRIMARY_END) {
        return 0;
    }
    *stack_pointer = stack;
    *reset_handler = reset;
    return 1;
}

__attribute__((noreturn)) static void jump_to_application(uint32_t vector_address,
                                                           uint32_t stack_pointer,
                                                           uint32_t reset_handler) {
    uint32_t index;
    __disable_irq();
    SysTick->CTRL = 0u;
    SysTick->LOAD = 0u;
    SysTick->VAL = 0u;
    for (index = 0; index < 16u; ++index) {
        NVIC->ICER[index] = UINT32_MAX;
        NVIC->ICPR[index] = UINT32_MAX;
    }
    SCB->VTOR = vector_address;
    __DSB();
    __ISB();
    companion_u5_bootloader_diagnostic_state = COMPANION_U5_BOOTLOADER_DIAGNOSTIC_JUMP;
    __set_MSP(stack_pointer);
    ((void (*)(void))(uintptr_t)reset_handler)();
    fail_closed(COMPANION_U5_BOOTLOADER_DIAGNOSTIC_VECTOR_INVALID);
}

int main(void) {
    struct boot_rsp response = {0};
    fih_ret result;
    uint32_t vector_address;
    uint32_t stack_pointer;
    uint32_t reset_handler;

    companion_u5_bootloader_diagnostic_state = COMPANION_U5_BOOTLOADER_DIAGNOSTIC_WAIT;
    if (HAL_Init() != HAL_OK) {
        fail_closed(COMPANION_U5_BOOTLOADER_DIAGNOSTIC_BOOT_GO_FAILED);
    }
    if (companion_u5_boot_recovery_requested()) {
        companion_u5_bootloader_diagnostic_state = COMPANION_U5_BOOTLOADER_DIAGNOSTIC_RECOVERY;
        const bool recovery_complete = companion_u5_boot_recovery_run();
        if (!companion_u5_boot_recovery_request_test_swap(recovery_complete, boot_set_pending)) {
            fail_closed(COMPANION_U5_BOOTLOADER_DIAGNOSTIC_RECOVERY_FAILED);
        }
    }
    result = boot_go(&response);
    if (FIH_NOT_EQ(result, FIH_SUCCESS)) {
        fail_closed(COMPANION_U5_BOOTLOADER_DIAGNOSTIC_BOOT_GO_FAILED);
    }
    if (!response_is_valid(&response, &vector_address)) {
        fail_closed(COMPANION_U5_BOOTLOADER_DIAGNOSTIC_RESPONSE_INVALID);
    }
    if (!vectors_are_valid(vector_address, &stack_pointer, &reset_handler)) {
        fail_closed(COMPANION_U5_BOOTLOADER_DIAGNOSTIC_VECTOR_INVALID);
    }
    jump_to_application(vector_address, stack_pointer, reset_handler);
}

void SysTick_Handler(void) { HAL_IncTick(); }
