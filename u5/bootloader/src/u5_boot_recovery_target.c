#include "u5_boot_recovery.h"

#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"
#include "bootutil/bootutil_public.h"
#include "u5_ota_partitions.h"
#include "stm32u575xx.h"
#include "stm32u5xx_hal.h"

#define RECOVERY_BAUD UINT32_C(115200)
#define RECOVERY_IDLE_TIMEOUT_MS UINT32_C(30000)
#define RECOVERY_TX_TIMEOUT_MS UINT32_C(20)

static companion_u5_boot_recovery_t g_recovery;
static bool uart_init(void);
static bool uart_send(const uint8_t *bytes, size_t length);

static bool auto_entry_quiescent(void) {
    /* Local commissioning must never erase a Secondary belonging to a
     * pending swap or a durable paired transaction. Occupied records need
     * their existing authenticated recovery owner. */
    if (boot_swap_type() != BOOT_SWAP_TYPE_NONE)
        return false;
    const volatile uint8_t *admission =
        (const volatile uint8_t *)(uintptr_t)COMPANION_U5_OTA_ADMISSION_SLOT0_START;
    const volatile uint8_t *journal =
        (const volatile uint8_t *)(uintptr_t)COMPANION_U5_COTA_INSTALL_JOURNAL_START;
    for (uint32_t i = 0U; i < 2U * COMPANION_U5_OTA_FLASH_PAGE_BYTES; ++i) {
        if (admission[i] != UINT8_MAX)
            return false;
    }
    for (uint32_t i = 0U; i < COMPANION_U5_COTA_INSTALL_JOURNAL_BYTES; ++i) {
        if (journal[i] != UINT8_MAX)
            return false;
    }
    return true;
}

static bool secondary_erase(void *context, uint32_t address, uint32_t bytes) {
    const struct flash_area *area;
    (void)context;
    if (address != COMPANION_U5_OTA_SECONDARY_START ||
        flash_area_open(FLASH_AREA_IMAGE_SECONDARY(0), &area) != 0)
        return false;
    const int result = flash_area_erase(area, 0U, bytes);
    flash_area_close(area);
    return result == 0;
}

static bool secondary_write(void *context, uint32_t address, const uint8_t *bytes, size_t length) {
    const struct flash_area *area;
    (void)context;
    if (address < COMPANION_U5_OTA_SECONDARY_START ||
        flash_area_open(FLASH_AREA_IMAGE_SECONDARY(0), &area) != 0)
        return false;
    const int result =
        flash_area_write(area, address - COMPANION_U5_OTA_SECONDARY_START, bytes, (uint32_t)length);
    flash_area_close(area);
    return result == 0;
}

static bool secondary_read(void *context, uint32_t address, uint8_t *bytes, size_t length) {
    const struct flash_area *area;
    (void)context;
    if (address < COMPANION_U5_OTA_SECONDARY_START ||
        flash_area_open(FLASH_AREA_IMAGE_SECONDARY(0), &area) != 0)
        return false;
    const int result =
        flash_area_read(area, address - COMPANION_U5_OTA_SECONDARY_START, bytes, (uint32_t)length);
    flash_area_close(area);
    return result == 0;
}

bool companion_u5_boot_recovery_requested(void) {
    RCC->AHB2ENR1 |= RCC_AHB2ENR1_GPIOHEN;
    __DSB();
    GPIOH->MODER &= ~(GPIO_MODER_MODE3_Msk);
    GPIOH->PUPDR &= ~(GPIO_PUPDR_PUPD3_Msk);
    if (companion_u5_boot_recovery_pin_requests(GPIOH->IDR))
        return true;

    /* A local maintenance sender cannot operate BOOT0 remotely. A complete
     * dedicated CRC-checked control frame arms recovery without any Flash
     * write. Noise and partial frames cannot extend the fixed boot window. */
    if (!auto_entry_quiescent() || !uart_init())
        return false;
    companion_u5_boot_recovery_entry_t entry = {0};
    const uint32_t started_ms = HAL_GetTick();
    while (companion_u5_boot_recovery_entry_window_open(started_ms, HAL_GetTick())) {
        if ((USART1->ISR & (USART_ISR_RXNE_RXFNE | USART_ISR_ORE | USART_ISR_NE | USART_ISR_FE |
                            USART_ISR_PE)) == 0U)
            continue;
        if ((USART1->ISR & (USART_ISR_ORE | USART_ISR_NE | USART_ISR_FE | USART_ISR_PE)) != 0U) {
            USART1->ICR = USART_ICR_ORECF | USART_ICR_NECF | USART_ICR_FECF | USART_ICR_PECF;
            continue;
        }
        const uint8_t byte = (uint8_t)USART1->RDR;
        if (companion_u5_boot_recovery_entry_feed(&entry, byte)) {
            uint8_t ack[COMPANION_U5_OTA_CONTROL_FRAME_BYTES];
            const size_t length = companion_u5_ota_transport_encode_control(
                ack, COMPANION_U5_OTA_FRAME_ACK, COMPANION_U5_BOOT_RECOVERY_ENTRY_VALUE);
            return length != 0U && uart_send(ack, length);
        }
    }
    return false;
}

static bool uart_init(void) {
    uint32_t guard;
    RCC->AHB2ENR1 |= RCC_AHB2ENR1_GPIOAEN;
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    __DSB();
    GPIOA->MODER = (GPIOA->MODER & ~(GPIO_MODER_MODE9_Msk | GPIO_MODER_MODE10_Msk)) |
                   (UINT32_C(2) << GPIO_MODER_MODE9_Pos) | (UINT32_C(2) << GPIO_MODER_MODE10_Pos);
    GPIOA->PUPDR &= ~(GPIO_PUPDR_PUPD9_Msk | GPIO_PUPDR_PUPD10_Msk);
    GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(GPIO_AFRH_AFSEL9_Msk | GPIO_AFRH_AFSEL10_Msk)) |
                    (UINT32_C(7) << GPIO_AFRH_AFSEL9_Pos) | (UINT32_C(7) << GPIO_AFRH_AFSEL10_Pos);
    USART1->CR1 = 0U;
    USART1->CR2 = 0U;
    USART1->CR3 = 0U;
    USART1->BRR = (SystemCoreClock + RECOVERY_BAUD / 2U) / RECOVERY_BAUD;
    USART1->ICR = UINT32_MAX;
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    for (guard = 0U; guard < 10000U; ++guard) {
        if ((USART1->ISR & (USART_ISR_TEACK | USART_ISR_REACK)) ==
            (USART_ISR_TEACK | USART_ISR_REACK))
            return true;
    }
    return false;
}

static bool uart_send(const uint8_t *bytes, size_t length) {
    size_t index;
    for (index = 0U; index < length; ++index) {
        const uint32_t deadline = HAL_GetTick() + RECOVERY_TX_TIMEOUT_MS;
        while ((USART1->ISR & USART_ISR_TXE_TXFNF) == 0U) {
            if ((int32_t)(HAL_GetTick() - deadline) >= 0)
                return false;
        }
        USART1->TDR = bytes[index];
    }
    /* The entry ACK is followed by UART reinitialization. Wait for the final
     * stop bit, not merely an empty data register, before changing CR1. */
    const uint32_t deadline = HAL_GetTick() + RECOVERY_TX_TIMEOUT_MS;
    while ((USART1->ISR & USART_ISR_TC) == 0U) {
        if ((int32_t)(HAL_GetTick() - deadline) >= 0)
            return false;
    }
    return true;
}

void companion_u5_boot_recovery_report_diagnostic(uint32_t diagnostic) {
    uint8_t frame[6];
    const size_t length = companion_u5_boot_recovery_encode_diagnostic(frame, diagnostic);
    if (length != 0U && uart_init())
        (void)uart_send(frame, length);
}

bool companion_u5_boot_recovery_run(void) {
    const companion_u5_ota_staging_backend_t backend = {.context = NULL,
                                                        .erase = secondary_erase,
                                                        .write = secondary_write,
                                                        .read = secondary_read};
    uint32_t deadline;
    if (!uart_init())
        return false;
    companion_u5_boot_recovery_init(&g_recovery, &backend);
    deadline = HAL_GetTick() + RECOVERY_IDLE_TIMEOUT_MS;
    for (;;) {
        companion_u5_boot_recovery_event_t event;
        uint8_t control[COMPANION_U5_OTA_CONTROL_FRAME_BYTES];
        size_t control_bytes;
        if ((USART1->ISR & (USART_ISR_ORE | USART_ISR_NE | USART_ISR_FE | USART_ISR_PE)) != 0U) {
            USART1->ICR = USART_ICR_ORECF | USART_ICR_NECF | USART_ICR_FECF | USART_ICR_PECF;
            companion_u5_ota_stream_decoder_reset(&g_recovery.decoder);
        }
        if ((USART1->ISR & USART_ISR_RXNE_RXFNE) == 0U) {
            if ((int32_t)(HAL_GetTick() - deadline) >= 0)
                return false;
            continue;
        }
        const uint8_t byte = (uint8_t)USART1->RDR;
        deadline = HAL_GetTick() + RECOVERY_IDLE_TIMEOUT_MS;
        event = companion_u5_boot_recovery_feed(&g_recovery, byte);
        if (event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_NONE)
            continue;
        control_bytes = companion_u5_ota_transport_encode_control(
            control,
            event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_NACK ||
                    event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL
                ? COMPANION_U5_OTA_FRAME_NACK
                : COMPANION_U5_OTA_FRAME_ACK,
            event.sequence);
        if (control_bytes == 0U || !uart_send(control, control_bytes))
            return false;
        if (event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_COMPLETE)
            return true;
        if (event.kind == COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL)
            return false;
    }
}
