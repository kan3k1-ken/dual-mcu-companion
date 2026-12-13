#ifndef COMPANION_S3_COTA_FE_INSTALL_H
#define COMPANION_S3_COTA_FE_INSTALL_H

#include "cota_nvs_preserve.h"
#include "cota_storage_witness.h"
#include <stddef.h>
#include <stdint.h>

#define COMPANION_COTA_FE_HELLO_BYTES 232U
#define COMPANION_COTA_FE_REPLY_BYTES 49U

typedef enum {
    COMPANION_COTA_FE_DISABLED = 0,
    COMPANION_COTA_FE_VALIDATED,
    COMPANION_COTA_FE_INSTALLED,
    COMPANION_COTA_FE_GATE_REJECTED,
    COMPANION_COTA_FE_SECURITY_REJECTED,
    COMPANION_COTA_FE_CRYPTO_REJECTED,
    COMPANION_COTA_FE_TRANSPORT_REJECTED,
    COMPANION_COTA_FE_COMMAND_REJECTED,
    COMPANION_COTA_FE_WRITE_UNCERTAIN
} companion_cota_fe_result_t;

typedef struct {
    companion_cota_fe_result_t result;
    uint8_t write_attempts;
} companion_cota_fe_status_t;

/* One bounded exchange on the trusted directly connected commissioning USB
 * transport. Only the public hello and authenticated ciphertext cross it. */
typedef bool (*companion_cota_fe_emit_t)(const uint8_t *hello, size_t bytes, void *context);
typedef bool (*companion_cota_fe_receive_t)(uint8_t *reply, size_t bytes, void *context);

companion_cota_fe_status_t
companion_cota_fe_install_run(const companion_cota_nvs_preserve_status_t *keys,
                              const companion_cota_storage_status_t *storage,
                              companion_cota_fe_emit_t emit, companion_cota_fe_receive_t receive,
                              void *context);

#endif
