#ifndef U5_COTA_PAIR_UART_H
#define U5_COTA_PAIR_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*u5_pair_uart_local_fn)(void *);
typedef int (*u5_pair_uart_random_fn)(void *, uint8_t *, size_t);

/* Default OFF. Existing USART1 IRQ and persistence task only. When reserved,
 * telemetry must yield this USART for the entire maintenance boot. Local
 * permission includes an acknowledged pause of the existing runtime owner,
 * current USB power/safety/idle and persistence health. No pin changes. */
bool companion_u5_pair_uart_init(u5_pair_uart_local_fn, u5_pair_uart_random_fn, void *);
bool companion_u5_pair_uart_reserved(void);
bool companion_u5_pair_uart_busy(void);
uint32_t companion_u5_pair_uart_generation(void);
/* Public read-only JSONL-v1 observations, default OFF with maintenance.
 * Before the scheduler this startup owner may queue an asynchronous status;
 * afterward it only publishes atomic facts for the existing persistence owner.
 * Records are diagnostics, never authenticated source or acceptance evidence. */
void companion_u5_pair_uart_observe(uint32_t now_ms, uint32_t boot_stage, uint32_t gate_flags,
                                    uint32_t link_flags, uint32_t rx_activity,
                                    uint32_t rx_generation, uint32_t complete_frames,
                                    uint32_t hello_accepted, uint32_t tx_start_success,
                                    uint32_t tx_start_failure, uint32_t tx_completions,
                                    uint32_t tx_faults, uint32_t last_admit_reason,
                                    bool scheduler_ready);
void companion_u5_pair_uart_poll(uint32_t now_ms);
void companion_u5_pair_uart_rx_complete(void);
void companion_u5_pair_uart_tx_complete(void);
void companion_u5_pair_uart_fault(void);

#endif
