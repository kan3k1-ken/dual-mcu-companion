#ifndef COMPANION_S3_COTA_PARTITION_IDENTITY_H
#define COMPANION_S3_COTA_PARTITION_IDENTITY_H

#include "esp_partition.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_S3_COTA_IDENTITY_HASH_BYTES 32U
#define COMPANION_S3_COTA_IDENTITY_MAX_BYTES UINT32_C(0x500000)

/* Measure the executing slot before the UART session starts. A failed
 * measurement clears its prior identity. Call again at confirmation readback. */
bool companion_s3_cota_measure_running_image(void);

/* Serialized OTA owner only; never ISR/HTTP context or concurrent partition
 * writes. Require the compiled update-signature verifier and actual security
 * state. Verify native Secure Boot v2 first, then hash the exact decrypted
 * signed image, including its signature sector but not unused partition tail.
 * The running slot uses the measurement from this boot. Inactive partitions
 * are measured on each call because staging can change their contents.
 * The SDK's appended app-content digest is NOT the COTA manifest image hash.
 * expected_bytes=0 discovers a trusted source extent; candidate callers may
 * bind the exact admitted byte count. Outputs must not alias inputs and are
 * cleared on failure. No write, allocation, boot/floor change or physical
 * power/safety/binding authority is introduced. Those gates remain independent. */
bool companion_s3_cota_partition_identity(const esp_partition_t *partition, uint32_t expected_bytes,
                                          uint8_t digest[COMPANION_S3_COTA_IDENTITY_HASH_BYTES],
                                          uint32_t *image_bytes);

#endif
