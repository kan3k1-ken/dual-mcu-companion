#include "u5_cota_pair_uart.h"

#ifndef COMPANION_U5_COTA_PAIR_PROVISION
#define COMPANION_U5_COTA_PAIR_PROVISION 0
#endif

#if COMPANION_U5_COTA_PAIR_PROVISION == 1
#include "u5_cota_pair_commission.h"
#include "u5_cota_pair_record_target.h"
#include "u5_cota_admission_target.h"
#include "u5_cota_deployment_target.h"
#include "u5_ota_rollback_counter_target.h"
#include "bootutil/bootutil_public.h"
#include "usart.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define RX_BYTES 128U
static uint8_t ring[RX_BYTES], rx_byte;
static atomic_uint head, tail;
static atomic_uint generation;
static atomic_bool reserved, busy, rx_armed, tx_done, fault;
static u5_pair_commission_t owner;
static u5_pair_commission_config_t config;
static u5_pair_uart_local_fn local_ready;
static u5_pair_uart_random_fn local_random;
static void *local_context;
static uint8_t packet[U5_PAIR_COMMAND_BYTES], tx[448U];
static size_t used;
static uint32_t requested_ms;
static bool sending, result_pending, durable;
static atomic_uint observed_stage, observed_gate, received_bytes;
static atomic_uint observed_link, observed_activity, observed_rx_generation;
static atomic_uint observed_complete_frames, observed_hello_accepted;
static atomic_uint observed_tx_start_success, observed_tx_start_failure;
static atomic_uint observed_tx_completions, observed_tx_faults, observed_admit_reason;
static atomic_bool observation_ready;
static uint32_t status_at_ms, status_stage, status_generation, status_reason;
static bool status_sent;

static bool decode(const char *hex, uint8_t *out, size_t bytes) {
    if (strlen(hex) != bytes * 2U)
        return false;
    for (size_t i = 0U; i < bytes; ++i) {
        unsigned value = 0U;
        for (unsigned j = 0U; j < 2U; ++j) {
            const char c = hex[2U * i + j];
            if (c >= '0' && c <= '9')
                value = (value << 4U) | (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                value = (value << 4U) | (unsigned)(c - 'a' + 10);
            else
                return false;
        }
        out[i] = (uint8_t)value;
    }
    return true;
}
static uint32_t crc32(const uint8_t *data, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < bytes; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}
static bool probe_valid(void) {
    const uint32_t check = (uint32_t)packet[20] | (uint32_t)packet[21] << 8U |
                           (uint32_t)packet[22] << 16U | (uint32_t)packet[23] << 24U;
    return memcmp(packet, "CPQ1", 4U) == 0 && crc32(packet, 20U) == check;
}
static bool arm_rx(void) {
    if (atomic_load(&rx_armed))
        return true;
    atomic_store(&rx_armed, true);
    if (HAL_UART_Receive_IT(&huart1, &rx_byte, 1U) == HAL_OK)
        return true;
    atomic_store(&rx_armed, false);
    return false;
}
static bool clock_now(void *context, uint32_t *now) {
    (void)context;
    *now = HAL_GetTick();
    return true;
}
static bool eligible(void *context, const u5_cota_pair_record_t *record) {
    (void)context;
    companion_u5_cota_trust_snapshot_t initial;
    uint8_t uid[12];
    const volatile uint8_t *actual = (const volatile uint8_t *)(uintptr_t)UID_BASE;
    for (size_t i = 0U; i < sizeof(uid); ++i)
        uid[i] = actual[i];
    return atomic_load(&reserved) && atomic_load(&busy) && !atomic_load(&fault) &&
           local_ready != NULL && local_ready(local_context) &&
           memcmp(uid, config.u5_uid, sizeof(uid)) == 0 &&
           companion_u5_cota_deployment_target_initial_trust(&initial) &&
           boot_swap_type() == BOOT_SWAP_TYPE_NONE &&
           (record == NULL || (record->generation == config.generation &&
                               memcmp(record->u5_uid, config.u5_uid, 12U) == 0 &&
                               memcmp(record->s3_mac, config.s3_mac, 6U) == 0));
}
static int random_bytes(void *context, uint8_t *out, size_t bytes) {
    (void)context;
    return eligible(NULL, NULL) && local_random(local_context, out, bytes) == 1;
}
static u5_cota_pair_install_result_t install(void *context, const u5_cota_pair_record_t *record,
                                             u5_cota_pair_install_guard_fn guard, void *guard_ctx) {
    (void)context;
    return companion_u5_cota_pair_record_target_install(record, guard, guard_ctx);
}
static bool source_identity(uint8_t digest[32]) {
    companion_u5_ota_rollback_counter_t rollback;
    companion_u5_ota_image_state_t confirmation;
    uint32_t count, counter;
    return eligible(NULL, NULL) &&
           companion_u5_ota_rollback_counter_load(companion_u5_ota_rollback_target_storage(),
                                                  &rollback) &&
           companion_u5_cota_admission_target_read_running_image_identity(&count, digest, &counter,
                                                                          &confirmation) &&
           count != 0U && counter != 0U && counter == rollback.counter &&
           confirmation == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED && eligible(NULL, NULL);
}
static void clear_exchange(void) {
    u5_pair_commission_clear(&owner);
    memset(packet, 0, sizeof(packet));
    used = 0U;
    sending = result_pending = durable = false;
    atomic_store(&busy, false);
}

static void status_send(uint32_t now_ms) {
    if (sending || result_pending || huart1.gState != HAL_UART_STATE_READY)
        return;
    const unsigned uart_flags = (atomic_load(&reserved) ? 1U : 0U) |
                                (atomic_load(&busy) ? 2U : 0U) | (atomic_load(&fault) ? 4U : 0U) |
                                (atomic_load(&rx_armed) ? 8U : 0U) | (owner.awaiting ? 16U : 0U);
    const int length = snprintf(
        (char *)tx, sizeof(tx),
        "{\"level\":\"info\",\"event\":\"u5_cota_maintenance\",\"ts_ms\":%lu,\"boot_stage\":%lu,"
        "\"gate\":%lu,\"uart\":%u,\"rx\":%lu,\"reason\":%lu,\"link\":%lu,\"activity\":%lu,"
        "\"generation\":%lu,\"frames\":%lu,\"hello_ok\":%lu,\"tx_start_ok\":%lu,"
        "\"tx_start_fail\":%lu,\"tx_done\":%lu,\"tx_fault\":%lu,\"last_admit_reason\":%lu}\n",
        (unsigned long)now_ms, (unsigned long)atomic_load(&observed_stage),
        (unsigned long)atomic_load(&observed_gate), uart_flags,
        (unsigned long)atomic_load(&received_bytes), (unsigned long)status_reason,
        (unsigned long)atomic_load(&observed_link), (unsigned long)atomic_load(&observed_activity),
        (unsigned long)atomic_load(&observed_rx_generation),
        (unsigned long)atomic_load(&observed_complete_frames),
        (unsigned long)atomic_load(&observed_hello_accepted),
        (unsigned long)atomic_load(&observed_tx_start_success),
        (unsigned long)atomic_load(&observed_tx_start_failure),
        (unsigned long)atomic_load(&observed_tx_completions),
        (unsigned long)atomic_load(&observed_tx_faults),
        (unsigned long)atomic_load(&observed_admit_reason));
    if (length <= 0 || (size_t)length >= sizeof(tx))
        return;
    status_at_ms = now_ms;
    status_stage = atomic_load(&observed_stage);
    status_sent = true;
    atomic_store(&tx_done, false);
    sending = true;
    if (HAL_UART_Transmit_IT(&huart1, tx, (uint16_t)length) != HAL_OK)
        atomic_store(&fault, true);
}

void companion_u5_pair_uart_observe(uint32_t now_ms, uint32_t boot_stage, uint32_t gate_flags,
                                    uint32_t link_flags, uint32_t rx_activity,
                                    uint32_t rx_generation, uint32_t complete_frames,
                                    uint32_t hello_accepted, uint32_t tx_start_success,
                                    uint32_t tx_start_failure, uint32_t tx_completions,
                                    uint32_t tx_faults, uint32_t last_admit_reason,
                                    bool scheduler_ready) {
    if (!atomic_load(&reserved))
        return;
    atomic_store(&observed_stage, boot_stage);
    atomic_store(&observed_gate, gate_flags);
    atomic_store(&observed_link, link_flags);
    atomic_store(&observed_activity, rx_activity);
    atomic_store(&observed_rx_generation, rx_generation);
    atomic_store(&observed_complete_frames, complete_frames);
    atomic_store(&observed_hello_accepted, hello_accepted);
    atomic_store(&observed_tx_start_success, tx_start_success);
    atomic_store(&observed_tx_start_failure, tx_start_failure);
    atomic_store(&observed_tx_completions, tx_completions);
    atomic_store(&observed_tx_faults, tx_faults);
    atomic_store(&observed_admit_reason, last_admit_reason);
    atomic_store(&observation_ready, true);
    /* Before scheduler start there is only this startup caller. Once tasks
     * exist this function never touches TX state or the static wire buffer. */
    if (!scheduler_ready && !atomic_load(&busy)) {
        if (sending && atomic_load(&tx_done))
            sending = false;
        if (!status_sent || status_stage != boot_stage)
            status_send(now_ms);
    }
}

bool companion_u5_pair_uart_init(u5_pair_uart_local_fn ready, u5_pair_uart_random_fn random,
                                 void *context) {
    if (atomic_load(&reserved) || ready == NULL || random == NULL ||
        huart1.gState != HAL_UART_STATE_READY || huart1.RxState != HAL_UART_STATE_READY)
        return false;
    config.generation = COMPANION_U5_COTA_PAIR_GENERATION;
    if (config.generation == 0U ||
        !decode(COMPANION_U5_COTA_PAIR_HOST_PUBLIC, config.host_public, 65U) ||
        !decode(COMPANION_U5_COTA_PAIR_BINDING, config.binding, 32U) ||
        !decode(COMPANION_U5_COTA_PAIR_KEY_ID, config.key_id, 8U) ||
        !decode(COMPANION_U5_COTA_PAIR_S3_MAC, config.s3_mac, 6U) ||
        !decode(COMPANION_U5_COTA_PAIR_U5_UID, config.u5_uid, 12U))
        return false;
    local_ready = ready;
    local_random = random;
    local_context = context;
    config.eligible = eligible;
    config.random = random_bytes;
    config.clock = clock_now;
    config.install = install;
    config.read = companion_u5_cota_pair_record_target_read;
    atomic_store(&reserved, true);
    if (!arm_rx()) {
        atomic_store(&reserved, false);
        return false;
    }
    return true;
}
bool companion_u5_pair_uart_reserved(void) { return atomic_load(&reserved); }
bool companion_u5_pair_uart_busy(void) { return atomic_load(&busy); }
uint32_t companion_u5_pair_uart_generation(void) { return (uint32_t)atomic_load(&generation); }
void companion_u5_pair_uart_rx_complete(void) {
    if (!atomic_load(&reserved))
        return;
    atomic_store(&rx_armed, false);
    atomic_fetch_add(&received_bytes, 1U);
    const unsigned position = atomic_load_explicit(&head, memory_order_relaxed);
    const unsigned next = (position + 1U) % RX_BYTES;
    if (next == atomic_load_explicit(&tail, memory_order_acquire))
        atomic_store(&fault, true);
    else {
        ring[position] = rx_byte;
        atomic_store_explicit(&head, next, memory_order_release);
    }
    if (!arm_rx())
        atomic_store(&fault, true);
}
void companion_u5_pair_uart_tx_complete(void) {
    if (atomic_load(&reserved))
        atomic_store(&tx_done, true);
}
void companion_u5_pair_uart_fault(void) {
    if (atomic_load(&reserved))
        atomic_store(&fault, true);
}
void companion_u5_pair_uart_poll(uint32_t now_ms) {
    if (!atomic_load(&reserved))
        return;
    const bool expired =
        atomic_load(&busy) && (uint32_t)(now_ms - requested_ms) > U5_PAIR_TIMEOUT_MS;
    if (atomic_load(&fault) || expired) {
        /* Never release the static TX buffer while hardware still owns it.
         * Abort RX before discarding a possibly truncated/overrun command. */
        if (HAL_UART_AbortTransmit(&huart1) != HAL_OK || HAL_UART_AbortReceive(&huart1) != HAL_OK)
            return;
        atomic_store(&rx_armed, false);
        atomic_store(&tail, atomic_load(&head));
        clear_exchange();
        atomic_store(&fault, false);
        if (!arm_rx())
            atomic_store(&fault, true);
        return;
    }
    if (sending) {
        if (!atomic_load(&tx_done))
            return;
        sending = false;
        if (result_pending) {
            const bool restart = durable;
            clear_exchange();
            if (restart)
                NVIC_SystemReset();
            return;
        }
    }
    for (unsigned budget = 0U; budget < U5_PAIR_COMMAND_BYTES; ++budget) {
        const size_t expected = owner.awaiting ? U5_PAIR_COMMAND_BYTES : U5_PAIR_PROBE_BYTES;
        if (used == expected)
            break;
        const unsigned position = atomic_load_explicit(&tail, memory_order_relaxed);
        if (position == atomic_load_explicit(&head, memory_order_acquire))
            break;
        packet[used++] = ring[position];
        atomic_store_explicit(&tail, (position + 1U) % RX_BYTES, memory_order_release);
        if (!owner.awaiting && used >= 4U && memcmp(packet, "CPQ1", 4U) != 0)
            memmove(packet, packet + 1U, --used);
        if (!owner.awaiting && used == U5_PAIR_PROBE_BYTES) {
            if (!probe_valid()) {
                used = 0U;
                continue;
            }
            requested_ms = now_ms;
            unsigned next = atomic_load(&generation) + 1U;
            atomic_store(&generation, next != 0U ? next : 1U);
            atomic_store(&busy, true);
            break;
        }
    }
    if (!atomic_load(&busy)) {
        if (atomic_load(&observation_ready) && (!status_sent || now_ms - status_at_ms >= 5000U))
            status_send(now_ms);
        return;
    }
    size_t length = 0U;
    if (!owner.awaiting) {
        if (!eligible(NULL, NULL)) {
            /* Preserve every gate. One diagnostic per accepted probe lets the
             * host distinguish missing RX from a blocked local/native gate. */
            if (atomic_load(&observation_ready) && now_ms - requested_ms >= 500U &&
                status_generation != atomic_load(&generation)) {
                status_generation = atomic_load(&generation);
                status_reason = 1U;
                status_send(now_ms);
            }
            return;
        }
        uint8_t source[32];
        if (!source_identity(source)) {
            clear_exchange();
            status_reason = 2U;
            if (atomic_load(&observation_ready))
                status_send(now_ms);
            return;
        }
        if (!u5_pair_commission_begin(&owner, &config, source, packet, tx)) {
            clear_exchange();
            status_reason = 3U;
            if (atomic_load(&observation_ready))
                status_send(now_ms);
            return;
        }
        status_reason = 0U;
        used = 0U;
        length = U5_PAIR_HELLO_BYTES;
    } else if (used == U5_PAIR_COMMAND_BYTES) {
        if (!u5_pair_commission_apply(&owner, packet, tx)) {
            clear_exchange();
            return;
        }
        durable = tx[5] == U5_COTA_PAIR_INSTALL_PRESENT || tx[5] == U5_COTA_PAIR_INSTALL_INSTALLED;
        result_pending = true;
        length = U5_PAIR_RESULT_BYTES;
    }
    if (length != 0U) {
        atomic_store(&tx_done, false);
        sending = true;
        if (HAL_UART_Transmit_IT(&huart1, tx, (uint16_t)length) != HAL_OK)
            atomic_store(&fault, true);
    }
}
#else
bool companion_u5_pair_uart_init(u5_pair_uart_local_fn ready, u5_pair_uart_random_fn random,
                                 void *context) {
    (void)ready;
    (void)random;
    (void)context;
    return false;
}
bool companion_u5_pair_uart_reserved(void) { return false; }
bool companion_u5_pair_uart_busy(void) { return false; }
uint32_t companion_u5_pair_uart_generation(void) { return 0U; }
void companion_u5_pair_uart_observe(uint32_t now_ms, uint32_t boot_stage, uint32_t gate_flags,
                                    uint32_t link_flags, uint32_t rx_activity,
                                    uint32_t rx_generation, uint32_t complete_frames,
                                    uint32_t hello_accepted, uint32_t tx_start_success,
                                    uint32_t tx_start_failure, uint32_t tx_completions,
                                    uint32_t tx_faults, uint32_t last_admit_reason,
                                    bool scheduler_ready) {
    (void)now_ms;
    (void)boot_stage;
    (void)gate_flags;
    (void)link_flags;
    (void)rx_activity;
    (void)rx_generation;
    (void)complete_frames;
    (void)hello_accepted;
    (void)tx_start_success;
    (void)tx_start_failure;
    (void)tx_completions;
    (void)tx_faults;
    (void)last_admit_reason;
    (void)scheduler_ready;
}
void companion_u5_pair_uart_poll(uint32_t now_ms) { (void)now_ms; }
void companion_u5_pair_uart_rx_complete(void) {}
void companion_u5_pair_uart_tx_complete(void) {}
void companion_u5_pair_uart_fault(void) {}
#endif
