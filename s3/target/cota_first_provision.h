#ifndef COMPANION_S3_COTA_FIRST_PROVISION_H
#define COMPANION_S3_COTA_FIRST_PROVISION_H

#include <stdint.h>

typedef enum {
    COMPANION_COTA_PROVISION_DISABLED = 0,
    COMPANION_COTA_PROVISION_READY,
    COMPANION_COTA_PROVISION_SECURITY_REJECTED,
    COMPANION_COTA_PROVISION_SOURCE_REJECTED,
    COMPANION_COTA_PROVISION_STORAGE_REJECTED,
    COMPANION_COTA_PROVISION_HISTORY_REJECTED,
    COMPANION_COTA_PROVISION_WRITE_UNCERTAIN
} companion_cota_provision_result_t;

typedef struct {
    companion_cota_provision_result_t result;
    uint32_t source_counter;
    uint32_t policy_epoch;
    unsigned records_written;
} companion_cota_provision_status_t;

/* Dedicated native-signed maintenance image only; call once at app_main entry,
 * before any service, UART, runtime owner or NVS initializer. Requires actual
 * Secure Boot, release Flash Encryption and already provisioned NVS keys.
 * Seeds only six missing records, never erases/repairs/rotates existing data.
 * Public-only output; uncertain writes require reboot with identical signed seeds.
 * Normal builds return DISABLED without touching any SDK or storage. */
companion_cota_provision_status_t companion_cota_first_provision_run(void);

#endif
