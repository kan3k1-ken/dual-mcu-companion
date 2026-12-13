#ifndef U5_BOOT_RECOVERY_H
#define U5_BOOT_RECOVERY_H

#include "u5_ota_staging.h"
#include "u5_ota_transport.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_U5_BOOT_RECOVERY_ENTRY_VALUE UINT32_C(0x31524342)
#define COMPANION_U5_BOOT_RECOVERY_ENTRY_WINDOW_MS UINT32_C(250)
typedef struct {
    uint8_t frame[COMPANION_U5_OTA_CONTROL_FRAME_BYTES];
    uint8_t count;
} companion_u5_boot_recovery_entry_t;

bool companion_u5_boot_recovery_entry_feed(companion_u5_boot_recovery_entry_t *entry, uint8_t byte);
bool companion_u5_boot_recovery_entry_window_open(uint32_t started_ms, uint32_t now_ms);

typedef enum {
    COMPANION_U5_BOOT_RECOVERY_EVENT_NONE = 0,
    COMPANION_U5_BOOT_RECOVERY_EVENT_ACK,
    COMPANION_U5_BOOT_RECOVERY_EVENT_NACK,
    COMPANION_U5_BOOT_RECOVERY_EVENT_COMPLETE,
    COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL
} companion_u5_boot_recovery_event_kind_t;

typedef struct {
    companion_u5_boot_recovery_event_kind_t kind;
    uint32_t sequence;
} companion_u5_boot_recovery_event_t;

typedef struct {
    companion_u5_ota_stream_decoder_t decoder;
    companion_u5_ota_staging_backend_t backend;
    companion_u5_ota_staging_t staging;
    _Alignas(16) uint8_t write_buffer[COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD];
    uint32_t next_sequence;
    bool started;
    bool faulted;
} companion_u5_boot_recovery_t;

void companion_u5_boot_recovery_init(companion_u5_boot_recovery_t *recovery,
                                     const companion_u5_ota_staging_backend_t *backend);
companion_u5_boot_recovery_event_t
companion_u5_boot_recovery_feed(companion_u5_boot_recovery_t *recovery, uint8_t byte);

bool companion_u5_boot_recovery_pin_requests(uint32_t gpio_idr);
bool companion_u5_boot_recovery_request_test_swap(bool recovery_complete,
                                                  int (*set_pending)(int permanent));
size_t companion_u5_boot_recovery_encode_diagnostic(uint8_t output[6], uint32_t diagnostic);
void companion_u5_boot_recovery_report_diagnostic(uint32_t diagnostic);
bool companion_u5_boot_recovery_requested(void);
bool companion_u5_boot_recovery_run(void);

#endif
