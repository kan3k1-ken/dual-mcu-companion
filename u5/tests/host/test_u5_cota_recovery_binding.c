#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum {
    USART3_IRQn = 3,
    GPDMA1_Channel1_IRQn = 11,
    HAL_UART_STATE_READY = 0,
    HAL_UART_RXEVENT_TC = 2,
    RESET = 0,
    HAL_OK = 0,
    UART_FLAG_BUSY = 1,
    UART_FLAG_RXNE = 2,
    UART_FLAG_TC = 4,
    UART_CLEAR_PEF = 1,
    UART_CLEAR_FEF = 2,
    UART_CLEAR_NEF = 4,
    UART_CLEAR_OREF = 8,
    HAL_DMA_STATE_READY = 1,
    HAL_DMA_STATE_ERROR = 3,
    DMA_CCR_EN = 1,
    DMA_FLAG_TC = 1,
    DMA_FLAG_HT = 2,
    DMA_FLAG_DTE = 4,
    DMA_FLAG_ULE = 8,
    DMA_FLAG_USE = 16,
    DMA_FLAG_SUSP = 32,
    DMA_FLAG_TO = 64
};
typedef struct {
    unsigned RDR;
} uart_registers_t;
typedef struct {
    void *hdmarx;
    uart_registers_t *Instance;
    int gState;
    unsigned flags;
} UART_HandleTypeDef;
static uart_registers_t uart_registers;
static UART_HandleTypeDef huart3 = {.Instance = &uart_registers};
static struct {
    bool cota_quarantined, cota_delivery_enabled;
} g_s3_uart_adapter;
static struct {
    bool recovery;
} g_cota_runtime;
typedef struct {
    unsigned CCR;
} dma_registers_t;
static dma_registers_t dma_registers;
static struct {
    unsigned State;
    dma_registers_t *Instance;
} handle_GPDMA1_Channel1 = {HAL_DMA_STATE_READY, &dma_registers};
static unsigned dma_reinits, dma_flag_clears, invalidations;
static unsigned uart_irq_faults;
static int dma_reinit_result;
static int HAL_DMAEx_List_Init(void *handle) {
    assert(handle == &handle_GPDMA1_Channel1 && (dma_registers.CCR & DMA_CCR_EN) == 0U);
    ++dma_reinits;
    if (dma_reinit_result == HAL_OK)
        handle_GPDMA1_Channel1.State = HAL_DMA_STATE_READY;
    return dma_reinit_result;
}
#define __HAL_DMA_CLEAR_FLAG(handle, flags) ((void)(handle), (void)(flags), ++dma_flag_clears)
static unsigned tx_aborts, recovered;
static int tx_abort_result;
#define __HAL_DMA_GET_COUNTER(handle) ((void)(handle), 0U)
static int HAL_UART_AbortTransmit(UART_HandleTypeDef *handle) {
    assert(handle == &huart3);
    ++tx_aborts;
    if (tx_abort_result == HAL_OK)
        handle->gState = HAL_UART_STATE_READY;
    return tx_abort_result;
}

static bool g_s3_uart_rx_armed;
static volatile bool g_s3_uart_dma_fault;
static volatile bool g_s3_uart_dma_started;
static volatile uint32_t g_s3_uart_dma_wrap_count;
static bool irq_enabled, dma_irq_enabled, due, observed_idle;
static unsigned aborts, resets, arms, clears;
static int abort_result;
static bool start_result;
static uint32_t observed_time;
static bool companion_cota_runtime_recovered(void *runtime) {
    assert(runtime == &g_cota_runtime && resets == 1U && arms == 1U && g_s3_uart_dma_started &&
           !irq_enabled && !dma_irq_enabled);
    ++recovered;
    g_cota_runtime.recovery = false;
    g_s3_uart_adapter.cota_delivery_enabled = true;
    return true;
}
static void companion_cota_runtime_invalidate(void *runtime) {
    assert(runtime == &g_cota_runtime);
    ++invalidations;
    g_cota_runtime.recovery = true;
    g_s3_uart_adapter.cota_quarantined = true;
    g_s3_uart_adapter.cota_delivery_enabled = false;
}
static uint32_t NVIC_GetEnableIRQ(int irq) {
    if (irq == USART3_IRQn) {
        return irq_enabled;
    }
    assert(irq == GPDMA1_Channel1_IRQn);
    return dma_irq_enabled;
}
static void HAL_NVIC_DisableIRQ(int irq) {
    if (irq == USART3_IRQn) {
        irq_enabled = false;
    } else {
        assert(irq == GPDMA1_Channel1_IRQn);
        dma_irq_enabled = false;
    }
}
static void HAL_NVIC_EnableIRQ(int irq) {
    if (irq == USART3_IRQn) {
        irq_enabled = true;
    } else {
        assert(irq == GPDMA1_Channel1_IRQn);
        dma_irq_enabled = true;
    }
}
static void HAL_NVIC_ClearPendingIRQ(int irq) {
    assert(irq == USART3_IRQn || irq == GPDMA1_Channel1_IRQn);
    ++clears;
}
#define __HAL_UART_GET_FLAG(handle, flag) ((handle)->flags & (flag))
static unsigned uart_error_clears;
static void clear_uart_error_flags(UART_HandleTypeDef *handle, unsigned flags) {
    assert(handle == &huart3 &&
           flags == (UART_CLEAR_OREF | UART_CLEAR_NEF | UART_CLEAR_PEF | UART_CLEAR_FEF));
    ++uart_error_clears;
    handle->flags &= ~UART_FLAG_RXNE;
}
#define __HAL_UART_CLEAR_FLAG(handle, flags) clear_uart_error_flags((handle), (flags))
static bool companion_u5_s3_uart_adapter_recovery_due(void *adapter, uint32_t now, bool idle) {
    assert(adapter == &g_s3_uart_adapter && !irq_enabled && !dma_irq_enabled);
    observed_idle = idle;
    observed_time = now;
    return due && idle;
}
static void companion_u5_s3_uart_adapter_irq_fault(void *adapter) {
    assert(adapter == &g_s3_uart_adapter && !irq_enabled && !dma_irq_enabled &&
           g_s3_uart_adapter.cota_quarantined && !g_s3_uart_adapter.cota_delivery_enabled);
    ++uart_irq_faults;
}
static int mock_abort(void) {
    assert(!irq_enabled && !dma_irq_enabled);
    ++aborts;
    return abort_result;
}
#define HAL_UART_AbortReceive(handle) ((void)(handle), mock_abort())
static void companion_u5_s3_uart_adapter_reset_receive(void *adapter) {
    assert(adapter == &g_s3_uart_adapter && !irq_enabled && !dma_irq_enabled && aborts >= 1U);
    ++resets;
}
static bool start_s3_uart_dma(void) {
    assert(!irq_enabled && !dma_irq_enabled && resets == 0U &&
           !g_s3_uart_adapter.cota_delivery_enabled);
    ++arms;
    g_s3_uart_dma_started = start_result;
    return start_result;
}

static int HAL_UARTEx_GetRxEventType(UART_HandleTypeDef *handle) {
    assert(handle == &huart3);
    return HAL_UART_RXEVENT_TC;
}

enum {
    U5_COTA_FRAME_BYTES = 548,
    U5_COTA_MAX_FRAME_BYTES = 564,
    RNG_SR_DRDY = 1,
    RNG_SR_CECS = 2,
    RNG_SR_SECS = 4,
    RNG_SR_CEIS = 8,
    RNG_SR_SEIS = 16
};
typedef enum {
    COMPANION_COTA_RNG_WAIT,
    COMPANION_COTA_RNG_WORD,
    COMPANION_COTA_RNG_FAILED
} companion_cota_rng_result_t;
typedef struct {
    volatile uint32_t SR, DR;
} rng_registers_t;
static rng_registers_t rng_registers;
static struct {
    rng_registers_t *Instance;
} hrng = {&rng_registers};
static bool g_cota_rng_ready;
static const uint8_t *tx_pointer;
static uint16_t tx_length;
static int tx_start_result;
static int HAL_UART_Transmit_IT(UART_HandleTypeDef *handle, const uint8_t *wire, uint16_t n) {
    assert(handle == &huart3);
    tx_pointer = wire;
    tx_length = n;
    return tx_start_result;
}
/* Generated by the runner from the exact target function, not a test copy. */
#include "cota_recovery_binding.inc"

static void setup(void) {
    huart3.hdmarx = NULL;
    huart3.gState = HAL_UART_STATE_READY;
    huart3.flags = UART_FLAG_TC;
    g_s3_uart_rx_armed = true;
    g_s3_uart_dma_fault = true;
    g_s3_uart_dma_started = true;
    g_s3_uart_dma_wrap_count = 0U;
    irq_enabled = true;
    dma_irq_enabled = true;
    due = true;
    g_cota_runtime.recovery = false;
    g_s3_uart_adapter.cota_quarantined = false;
    g_s3_uart_adapter.cota_delivery_enabled = true;
    tx_abort_result = HAL_OK;
    tx_aborts = recovered = 0U;
    abort_result = HAL_OK;
    start_result = true;
    handle_GPDMA1_Channel1.State = HAL_DMA_STATE_READY;
    dma_registers.CCR = 0U;
    dma_reinits = dma_flag_clears = invalidations = 0U;
    uart_irq_faults = 0U;
    uart_error_clears = 0U;
    dma_reinit_result = HAL_OK;
    aborts = resets = arms = clears = 0U;
}

int main(void) {
    setup();
    recover_s3_uart_receive(123U);
    assert(observed_idle && observed_time == 123U);
    assert(aborts == 1U && resets == 1U && arms == 1U && clears == 2U && irq_enabled);
    assert(dma_irq_enabled && g_s3_uart_dma_started && !g_s3_uart_dma_fault);
    assert(invalidations == 1U && recovered == 1U && dma_flag_clears == 1U);
    setup();
    handle_GPDMA1_Channel1.State = HAL_DMA_STATE_ERROR;
    recover_s3_uart_receive(123U);
    assert(dma_reinits == 1U && recovered == 1U && g_s3_uart_dma_started &&
           g_s3_uart_adapter.cota_delivery_enabled && !g_s3_uart_dma_fault);
    setup();
    handle_GPDMA1_Channel1.State = HAL_DMA_STATE_ERROR;
    dma_registers.CCR = DMA_CCR_EN;
    recover_s3_uart_receive(123U);
    assert(dma_reinits == 0U && arms == 0U && recovered == 0U && g_cota_runtime.recovery &&
           !g_s3_uart_adapter.cota_delivery_enabled);
    /* A stale READY handle cannot authorize an enabled hardware channel. */
    setup();
    dma_registers.CCR = DMA_CCR_EN;
    recover_s3_uart_receive(123U);
    assert(arms == 0U && dma_flag_clears == 0U && resets == 0U && recovered == 0U &&
           g_s3_uart_adapter.cota_quarantined && irq_enabled && dma_irq_enabled);
    setup();
    handle_GPDMA1_Channel1.State = HAL_DMA_STATE_ERROR;
    dma_reinit_result = 1;
    recover_s3_uart_receive(123U);
    assert(dma_reinits == 1U && arms == 0U && recovered == 0U && g_s3_uart_dma_fault &&
           g_s3_uart_adapter.cota_quarantined && !g_s3_uart_adapter.cota_delivery_enabled);
    setup();
    start_result = false;
    recover_s3_uart_receive(123U);
    assert(arms == 1U && resets == 0U && recovered == 0U && g_s3_uart_dma_fault &&
           !g_s3_uart_dma_started && g_cota_runtime.recovery &&
           g_s3_uart_adapter.cota_quarantined && !g_s3_uart_adapter.cota_delivery_enabled);
    /* The next authorized quiet interval can retry the physical rearm. */
    arms = aborts = clears = 0U;
    start_result = true;
    recover_s3_uart_receive(373U);
    assert(arms == 1U && resets == 1U && recovered == 1U && g_s3_uart_dma_started &&
           !g_s3_uart_dma_fault && g_s3_uart_adapter.cota_delivery_enabled);
    setup();
    irq_enabled = false;
    recover_s3_uart_receive(123U);
    assert(resets == 1U && !irq_enabled && dma_irq_enabled);
    setup();
    abort_result = 1;
    recover_s3_uart_receive(123U);
    assert(aborts == 1U && resets == 0U && arms == 0U && clears == 0U);
    assert(g_s3_uart_rx_armed && irq_enabled && dma_irq_enabled && g_s3_uart_dma_fault);
    setup();
    due = false;
    recover_s3_uart_receive(123U);
    assert(aborts == 0U && irq_enabled && dma_irq_enabled);
    for (unsigned i = 0U; i < 4U; ++i) {
        setup();
        if (i == 0U) {
            huart3.gState = 1;
            tx_abort_result = 1;
        }
        if (i == 1U) {
            huart3.flags |= UART_FLAG_BUSY;
        }
        if (i == 2U) {
            huart3.flags |= UART_FLAG_RXNE;
            dma_registers.CCR = DMA_CCR_EN;
        }
        if (i == 3U) {
            huart3.flags = 0U;
        }
        recover_s3_uart_receive(123U);
        assert((i == 0U || !observed_idle) && aborts == 0U && resets == 0U && arms == 0U &&
               irq_enabled && dma_irq_enabled);
    }
    setup();
    handle_GPDMA1_Channel1.State = HAL_DMA_STATE_ERROR;
    huart3.flags |= UART_FLAG_RXNE;
    g_s3_uart_adapter.cota_quarantined = true;
    g_s3_uart_adapter.cota_delivery_enabled = false;
    g_cota_runtime.recovery = true;
    recover_s3_uart_receive(123U);
    assert(observed_idle && aborts == 1U && uart_error_clears == 1U &&
           (huart3.flags & UART_FLAG_RXNE) == 0U && arms == 0U && resets == 0U && recovered == 0U &&
           uart_irq_faults == 1U && g_s3_uart_dma_fault && g_s3_uart_adapter.cota_quarantined &&
           !g_s3_uart_adapter.cota_delivery_enabled && irq_enabled && dma_irq_enabled);
    /* A later complete quiet interval is required after the orphan byte is discarded. */
    due = false;
    recover_s3_uart_receive(200U);
    assert(aborts == 1U && arms == 0U && resets == 0U && recovered == 0U);
    due = true;
    recover_s3_uart_receive(373U);
    assert(aborts == 2U && arms == 1U && resets == 1U && recovered == 1U && !g_s3_uart_dma_fault &&
           g_s3_uart_dma_started && g_s3_uart_adapter.cota_delivery_enabled);
    setup();
    dma_irq_enabled = false;
    recover_s3_uart_receive(123U);
    assert(resets == 1U && !dma_irq_enabled && irq_enabled);
    setup();
    g_cota_runtime.recovery = true;
    huart3.gState = 1;
    g_s3_uart_adapter.cota_delivery_enabled = false;
    recover_s3_uart_receive(123U);
    assert(tx_aborts == 1U && recovered == 1U && resets == 1U);
    setup();
    g_cota_runtime.recovery = true;
    huart3.gState = 1;
    g_s3_uart_adapter.cota_delivery_enabled = false;
    tx_abort_result = 1;
    recover_s3_uart_receive(123U);
    assert(tx_aborts == 1U && resets == 0U && recovered == 0U && irq_enabled && dma_irq_enabled);
    uint32_t word = 0xdeadbeefU;
    g_cota_rng_ready = false;
    assert(read_cota_rng_word(NULL, &word) == COMPANION_COTA_RNG_FAILED);
    g_cota_rng_ready = true;
    rng_registers.SR = 0;
    assert(read_cota_rng_word(NULL, &word) == COMPANION_COTA_RNG_WAIT);
    assert(word == 0xdeadbeefU);
    rng_registers.SR = RNG_SR_DRDY;
    rng_registers.DR = 0x31415926U;
    assert(read_cota_rng_word(NULL, &word) == COMPANION_COTA_RNG_WORD && word == 0x31415926U);
    for (unsigned mask = RNG_SR_CECS; mask <= RNG_SR_SEIS; mask <<= 1U) {
        rng_registers.SR = RNG_SR_DRDY | mask;
        word = 0;
        assert(read_cota_rng_word(NULL, &word) == COMPANION_COTA_RNG_FAILED && word == 0);
    }
    assert(read_cota_rng_word(NULL, NULL) == COMPANION_COTA_RNG_FAILED);
    uint8_t wire[U5_COTA_MAX_FRAME_BYTES] = {0};
    tx_start_result = HAL_OK;
    assert(!start_cota_tx(NULL, wire, 0) &&
           !start_cota_tx(NULL, wire, U5_COTA_MAX_FRAME_BYTES + 1U));
    assert(start_cota_tx(NULL, wire, sizeof(wire)) && tx_pointer == wire &&
           tx_length == U5_COTA_MAX_FRAME_BYTES);
    tx_start_result = 1;
    assert(!start_cota_tx(NULL, wire, 1));
    puts("U5 recovery target binding: idle, stale RX drain, quiet restart, abort failure, "
         "disabled ERROR repair, failed-rearm quarantine and retry PASS.");
    return 0;
}
