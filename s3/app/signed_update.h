#ifndef COMPANION_S3_SIGNED_UPDATE_H
#define COMPANION_S3_SIGNED_UPDATE_H

#include <stdbool.h>
#include <stdint.h>

#define COMPANION_UPDATE_MAX_PAYLOAD_BYTES (16U * 1024U * 1024U)

typedef enum {
    COMPANION_UPDATE_TARGET_S3 = 0,
    COMPANION_UPDATE_TARGET_U5,
    COMPANION_UPDATE_TARGET_ESP12F,
    COMPANION_UPDATE_TARGET_COUNT
} companion_update_target_t;

typedef enum {
    COMPANION_UPDATE_TRANSPORT_LAN = 0,
    COMPANION_UPDATE_TRANSPORT_MICROSD,
    COMPANION_UPDATE_TRANSPORT_MAINTENANCE,
    COMPANION_UPDATE_TRANSPORT_PUBLIC_INTERNET,
    COMPANION_UPDATE_TRANSPORT_COUNT
} companion_update_transport_t;

typedef enum {
    COMPANION_UPDATE_REASON_OK = 0,
    COMPANION_UPDATE_REASON_INVALID_INPUT,
    COMPANION_UPDATE_REASON_SIGNATURE_INVALID,
    COMPANION_UPDATE_REASON_HASH_INVALID,
    COMPANION_UPDATE_REASON_VERSION_INVALID,
    COMPANION_UPDATE_REASON_RECOVERY_METADATA_MISSING,
    COMPANION_UPDATE_REASON_AUTH_REQUIRED,
    COMPANION_UPDATE_REASON_TRANSPORT_REJECTED,
    COMPANION_UPDATE_REASON_SIZE_INVALID
} companion_update_reason_t;

typedef struct {
    companion_update_target_t target;
    companion_update_transport_t transport;
    uint32_t current_version;
    uint32_t package_version;
    uint32_t payload_bytes;
    bool signature_present;
    bool signature_valid;
    bool hash_valid;
    bool rollback_metadata_present;
    bool transport_authenticated;
} companion_update_manifest_t;

typedef struct {
    bool accepted;
    companion_update_reason_t reason;
} companion_update_result_t;

/**
 * Hardware-independent admission contract. Cryptographic verification is
 * performed by the target provider; this function consumes only its result and
 * never writes flash, changes boot state, or contacts a network.
 */
companion_update_result_t companion_update_validate(const companion_update_manifest_t *manifest);

#endif
