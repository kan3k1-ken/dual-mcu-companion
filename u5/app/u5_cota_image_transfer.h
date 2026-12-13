#ifndef COMPANION_U5_COTA_IMAGE_TRANSFER_H
#define COMPANION_U5_COTA_IMAGE_TRANSFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_COTA_IMAGE_IDENTITY_BYTES 112U
#define COMPANION_U5_COTA_IMAGE_RESPONSE_BYTES 48U
#define COMPANION_U5_COTA_IMAGE_WRITE_HEADER_BYTES 16U
#define COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES 496U
#define COMPANION_U5_COTA_IMAGE_HASH_BYTES 32U

typedef enum {
    COMPANION_U5_COTA_IMAGE_ACTION_START = 1,
    COMPANION_U5_COTA_IMAGE_ACTION_STATUS = 2,
} companion_u5_cota_image_action_t;

typedef enum {
    /* Internal callback success; never encoded as a flags=3 wire error. */
    COMPANION_U5_COTA_IMAGE_ERROR_NONE = 0,
    COMPANION_U5_COTA_IMAGE_ERROR_MALFORMED = 1,
    COMPANION_U5_COTA_IMAGE_ERROR_BINDING = 2,
    COMPANION_U5_COTA_IMAGE_ERROR_UNAVAILABLE = 3,
    COMPANION_U5_COTA_IMAGE_ERROR_BUSY = 4,
    COMPANION_U5_COTA_IMAGE_ERROR_POWER = 5,
    COMPANION_U5_COTA_IMAGE_ERROR_SAFETY = 6,
    COMPANION_U5_COTA_IMAGE_ERROR_RANGE = 7,
    COMPANION_U5_COTA_IMAGE_ERROR_IO = 8,
    COMPANION_U5_COTA_IMAGE_ERROR_VERIFY = 9,
    COMPANION_U5_COTA_IMAGE_ERROR_STATE = 10,
    COMPANION_U5_COTA_IMAGE_ERROR_DURABILITY = 11,
    COMPANION_U5_COTA_IMAGE_ERROR_BOOT_IMAGE = 12,
} companion_u5_cota_image_error_t;

typedef struct {
    uint32_t image_bytes;
    uint32_t security_counter;
    uint8_t manifest_sha256[COMPANION_U5_COTA_IMAGE_HASH_BYTES];
    uint8_t admission_sha256[COMPANION_U5_COTA_IMAGE_HASH_BYTES];
    uint8_t image_sha256[COMPANION_U5_COTA_IMAGE_HASH_BYTES];
} companion_u5_cota_image_identity_t;

typedef struct {
    companion_u5_cota_image_action_t action;
    companion_u5_cota_image_identity_t identity;
} companion_u5_cota_image_request_t;

typedef struct {
    uint32_t offset;
    uint16_t data_bytes;
    uint32_t image_bytes;
    uint8_t data[COMPANION_U5_COTA_IMAGE_WRITE_MAX_BYTES];
} companion_u5_cota_image_write_t;

bool companion_u5_cota_image_identity_equal(const companion_u5_cota_image_identity_t *left,
                                            const companion_u5_cota_image_identity_t *right);
bool companion_u5_cota_image_request_decode(const uint8_t *payload, size_t length,
                                            const char marker[4],
                                            companion_u5_cota_image_request_t *request);
bool companion_u5_cota_image_trial_decode(const uint8_t *payload, size_t length,
                                          companion_u5_cota_image_identity_t *identity);
bool companion_u5_cota_image_write_decode(const uint8_t *payload, size_t length,
                                          companion_u5_cota_image_write_t *write);
bool companion_u5_cota_image_response_encode(const char marker[4], uint8_t action, uint8_t state,
                                             uint8_t flags, uint32_t image_bytes,
                                             uint32_t committed_bytes,
                                             const uint8_t image_sha256[32], uint8_t output[48]);
bool companion_u5_cota_image_write_response_encode(uint8_t state, uint8_t flags,
                                                   uint32_t image_bytes, uint32_t committed_bytes,
                                                   const uint8_t image_sha256[32],
                                                   uint8_t output[48]);
bool companion_u5_cota_image_trial_response_encode(uint32_t image_bytes,
                                                   const uint8_t image_sha256[32],
                                                   uint8_t output[48]);
void companion_u5_cota_image_error_encode(companion_u5_cota_image_error_t error, uint8_t output[2]);

#endif
