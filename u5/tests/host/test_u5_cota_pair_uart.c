#define COMPANION_COTA_USB_BOARD_ONLY 1
#include "u5_cota_pair_uart.h"
#include "u5_cota_pair_commission.h"
#include "u5_cota_pair_record_target.h"
#include "u5_cota_admission_target.h"
#include "u5_cota_deployment_target.h"
#include "u5_ota_rollback_counter_target.h"
#include "pair_uart_test_pins.h"
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static uint32_t clock_ms;
static unsigned failure, effects, restarts, driver_calls;
static uint8_t actual_uid[12], storage[2][U5_COTA_PAIR_STORAGE_BYTES], output[1024];
static size_t output_bytes;
#define UID_BASE ((uintptr_t)actual_uid)
typedef struct {
    unsigned gState, RxState;
} UART_HandleTypeDef;
enum { HAL_OK, HAL_ERROR, HAL_UART_STATE_READY, HAL_UART_STATE_BUSY };
static UART_HandleTypeDef huart1;
static uint8_t *rx_target;
static const uint8_t *tx_target;
static size_t tx_bytes;
static uint32_t HAL_GetTick(void) { return clock_ms; }
static int HAL_UART_Receive_IT(UART_HandleTypeDef *uart, uint8_t *out, uint16_t bytes) {
    assert(uart == &huart1 && bytes == 1U);
    ++driver_calls;
    if (failure == 10U)
        return HAL_ERROR;
    rx_target = out;
    uart->RxState = HAL_UART_STATE_BUSY;
    return HAL_OK;
}
static int HAL_UART_Transmit_IT(UART_HandleTypeDef *uart, const uint8_t *in, uint16_t bytes) {
    assert(uart == &huart1 && tx_target == NULL && bytes <= sizeof(output) - output_bytes);
    if (failure == 6U)
        return HAL_ERROR;
    tx_target = in;
    tx_bytes = bytes;
    uart->gState = HAL_UART_STATE_BUSY;
    return HAL_OK;
}
static int HAL_UART_AbortTransmit(UART_HandleTypeDef *uart) {
    assert(uart == &huart1);
    if (failure == 11U)
        return HAL_ERROR;
    tx_target = NULL;
    tx_bytes = 0U;
    uart->gState = HAL_UART_STATE_READY;
    return HAL_OK;
}
static int HAL_UART_AbortReceive(UART_HandleTypeDef *uart) {
    assert(uart == &huart1);
    rx_target = NULL;
    uart->RxState = HAL_UART_STATE_READY;
    return HAL_OK;
}
static void NVIC_SystemReset(void) { ++restarts; }
enum { BOOT_SWAP_TYPE_NONE = 1 };
static int boot_swap_type(void) { return failure == 9U ? 2 : BOOT_SWAP_TYPE_NONE; }
bool companion_u5_cota_deployment_target_initial_trust(
    companion_u5_cota_trust_snapshot_t *initial) {
    memset(initial, 0, sizeof(*initial));
    return failure != 2U;
}
static companion_u5_ota_rollback_storage_t rollback_storage;
const companion_u5_ota_rollback_storage_t *companion_u5_ota_rollback_target_storage(void) {
    return &rollback_storage;
}
bool companion_u5_ota_rollback_counter_load(const companion_u5_ota_rollback_storage_t *source,
                                            companion_u5_ota_rollback_counter_t *counter) {
    assert(source == &rollback_storage);
    counter->counter = failure == 12U ? 21U : 20U;
    return true;
}
bool companion_u5_cota_admission_target_read_running_image_identity(
    uint32_t *bytes, uint8_t digest[32], uint32_t *counter,
    companion_u5_ota_image_state_t *confirmation) {
    *bytes = 8192U;
    *counter = 20U;
    *confirmation = failure == 13U ? COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE
                                   : COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    memset(digest, 0x11, 32U);
    return failure != 5U;
}
static bool read_storage(void *context, uint8_t slot, uint8_t *bytes, size_t length) {
    (void)context;
    if (failure == 7U && effects != 0U)
        return false;
    assert(slot < 2U && length <= sizeof(storage[slot]));
    memcpy(bytes, storage[slot], length);
    return true;
}
static bool program(void *context, uint8_t slot, size_t offset, const uint8_t *bytes,
                    size_t length) {
    (void)context;
    assert(slot < 2U && length == 16U && offset + length <= sizeof(storage[slot]));
    memcpy(storage[slot] + offset, bytes, length);
    ++effects;
    return failure != 8U;
}
u5_cota_pair_install_result_t
companion_u5_cota_pair_record_target_install(const u5_cota_pair_record_t *record,
                                             u5_cota_pair_install_guard_fn guard, void *context) {
    const u5_cota_pair_install_config_t cfg = {
        .context = context, .read = read_storage, .program = program, .guard = guard};
    return u5_cota_pair_record_install(&cfg, actual_uid, record);
}
bool companion_u5_cota_pair_record_target_read(void *context, u5_cota_pair_record_t *record) {
    (void)context;
    return u5_cota_pair_record_load(read_storage, NULL, actual_uid, record);
}

#include "pair_uart_production.inc"

/* Exact production main-task/persistence-task interlock, modeled local facts. */
static atomic_uint g_pair_runtime_quiesced;
static atomic_bool g_cota_persistence_fault_latched;
static unsigned g_u5_fault_publisher;
static struct {
    bool tx_active;
    unsigned tx_count;
} g_cota_runtime;
static struct {
    unsigned gState;
} huart3;
static bool companion_u5_runtime_fault_publisher_storage_dirty(const unsigned *publisher) {
    (void)publisher;
    return failure == 16U;
}
static bool cota_local_maintenance_allowed(void *context, uint32_t now_ms) {
    (void)context;
    (void)now_ms;
    return failure != 1U && failure != 17U;
}
#include "pair_uart_main_gate.inc"
static bool ready(void *context) { return cota_pair_local_ready(context); }
static int random_bytes_fixture(void *context, uint8_t *out, size_t bytes) {
    (void)context;
    memset(out, 0x31, bytes);
    return failure != 3U;
}
void us_reset(void) {
#if COMPANION_U5_COTA_PAIR_PROVISION == 1
    clear_exchange();
    atomic_store(&observed_stage, 0U);
    atomic_store(&observed_gate, 0U);
    atomic_store(&received_bytes, 0U);
    atomic_store(&observation_ready, false);
    status_at_ms = status_stage = status_generation = status_reason = 0U;
    status_sent = false;
    atomic_store(&generation, 0U);
    atomic_store(&reserved, false);
    atomic_store(&rx_armed, false);
    atomic_store(&fault, false);
    atomic_store(&head, 0U);
    atomic_store(&tail, 0U);
    memset(&config, 0, sizeof(config));
#endif
    huart1.gState = huart1.RxState = HAL_UART_STATE_READY;
    huart3.gState = HAL_UART_STATE_READY;
    atomic_store(&g_pair_runtime_quiesced, 0U);
    atomic_store(&g_cota_persistence_fault_latched, false);
    memset(&g_cota_runtime, 0, sizeof(g_cota_runtime));
    memcpy(actual_uid, "\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c", 12U);
    memset(storage, 0xff, sizeof(storage));
    failure = effects = restarts = driver_calls = 0U;
    clock_ms = 1000U;
    rx_target = NULL;
    tx_target = NULL;
    tx_bytes = output_bytes = 0U;
}
int us_init(void) { return companion_u5_pair_uart_init(ready, random_bytes_fixture, NULL); }
int us_busy(void) { return companion_u5_pair_uart_busy(); }
void us_fault(unsigned code) {
    failure = code;
    if (code == 4U)
        actual_uid[0] ^= 1U;
    if (code == 14U)
        huart1.gState = HAL_UART_STATE_BUSY;
    if (code == 15U)
        atomic_store(&g_cota_persistence_fault_latched, true);
}
void us_input(const uint8_t *data, size_t bytes) {
    for (size_t i = 0U; i < bytes; ++i) {
        assert(rx_target != NULL);
        *rx_target = data[i];
        huart1.RxState = HAL_UART_STATE_READY;
        companion_u5_pair_uart_rx_complete();
    }
}
void us_poll(uint32_t now) {
    clock_ms = now;
    companion_u5_pair_uart_poll(now);
    if (companion_u5_pair_uart_busy() && failure != 1U && failure != 18U) {
        atomic_store(&g_pair_runtime_quiesced, companion_u5_pair_uart_generation());
        companion_u5_pair_uart_poll(now);
    }
}
void us_ack(uint32_t value) { atomic_store(&g_pair_runtime_quiesced, value); }
uint32_t us_generation(void) { return companion_u5_pair_uart_generation(); }
void us_complete(void) {
    assert(tx_target != NULL);
    memcpy(output + output_bytes, tx_target, tx_bytes);
    output_bytes += tx_bytes;
    tx_target = NULL;
    tx_bytes = 0U;
    huart1.gState = HAL_UART_STATE_READY;
    companion_u5_pair_uart_tx_complete();
}
int us_sending(void) { return tx_target != NULL; }
size_t us_take(uint8_t *out, size_t capacity) {
    const size_t count = output_bytes < capacity ? output_bytes : capacity;
    memcpy(out, output, count);
    memmove(output, output + count, output_bytes - count);
    output_bytes -= count;
    return count;
}
unsigned us_effects(void) { return effects; }
unsigned us_restarts(void) { return restarts; }
unsigned us_driver_calls(void) { return driver_calls; }

void us_observe(uint32_t now_ms, uint32_t stage, uint32_t gate, unsigned scheduler_ready) {
    companion_u5_pair_uart_observe(now_ms, stage, gate, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
                                   0U, 0U, scheduler_ready != 0U);
}
void us_observe_diag(uint32_t now_ms, uint32_t stage, uint32_t gate, unsigned scheduler_ready,
                     uint32_t frames, uint32_t hello_accepted, uint32_t tx_start_success,
                     uint32_t tx_start_failure, uint32_t tx_completions, uint32_t tx_faults) {
    companion_u5_pair_uart_observe(now_ms, stage, gate, 0U, 0U, 0U, frames, hello_accepted,
                                   tx_start_success, tx_start_failure, tx_completions, tx_faults,
                                   3U, scheduler_ready != 0U);
}
