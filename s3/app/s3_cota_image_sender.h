#ifndef COMPANION_S3_COTA_IMAGE_SENDER_H
#define COMPANION_S3_COTA_IMAGE_SENDER_H

#include "s3_cota_session_owner.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_IMAGE_IDENTITY_BYTES 112U
#define COMPANION_S3_COTA_IMAGE_RESPONSE_BYTES 48U
#define COMPANION_S3_COTA_IMAGE_WRITE_HEADER_BYTES 16U
#define COMPANION_S3_COTA_IMAGE_WRITE_MAX_BYTES 496U
#define COMPANION_S3_COTA_IMAGE_MAX_BYTES 851968U
#define COMPANION_S3_COTA_IMAGE_HASH_BYTES 32U

typedef enum {
    COMPANION_S3_COTA_IMAGE_ACTION_START = 1,
    COMPANION_S3_COTA_IMAGE_ACTION_STATUS = 2
} companion_s3_cota_image_action_t;

typedef enum {
    COMPANION_S3_COTA_IMAGE_ERROR_MALFORMED = 1,
    COMPANION_S3_COTA_IMAGE_ERROR_BINDING,
    COMPANION_S3_COTA_IMAGE_ERROR_UNAVAILABLE,
    COMPANION_S3_COTA_IMAGE_ERROR_BUSY,
    COMPANION_S3_COTA_IMAGE_ERROR_POWER,
    COMPANION_S3_COTA_IMAGE_ERROR_SAFETY,
    COMPANION_S3_COTA_IMAGE_ERROR_RANGE,
    COMPANION_S3_COTA_IMAGE_ERROR_IO,
    COMPANION_S3_COTA_IMAGE_ERROR_VERIFY,
    COMPANION_S3_COTA_IMAGE_ERROR_STATE,
    COMPANION_S3_COTA_IMAGE_ERROR_DURABILITY,
    COMPANION_S3_COTA_IMAGE_ERROR_BOOT_IMAGE
} companion_s3_cota_image_error_t;

typedef struct {
    uint32_t image_bytes;
    uint32_t security_counter;
    uint8_t manifest_sha256[COMPANION_S3_COTA_IMAGE_HASH_BYTES];
    uint8_t admission_sha256[COMPANION_S3_COTA_IMAGE_HASH_BYTES];
    uint8_t image_sha256[COMPANION_S3_COTA_IMAGE_HASH_BYTES];
} companion_s3_cota_image_identity_t;

typedef bool (*companion_s3_cota_image_read_fn)(void *context, uint32_t offset, uint8_t *bytes,
                                                size_t length);

typedef enum {
    COMPANION_S3_COTA_IMAGE_SENDER_IDLE = 0,
    COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING,
    COMPANION_S3_COTA_IMAGE_SENDER_WRITE_PENDING,
    COMPANION_S3_COTA_IMAGE_SENDER_FINISH_PENDING,
    COMPANION_S3_COTA_IMAGE_SENDER_READY,
    COMPANION_S3_COTA_IMAGE_SENDER_FAULT,
    COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY
} companion_s3_cota_image_sender_state_t;

typedef struct {
    companion_s3_cota_session_owner_t *session;
    companion_s3_cota_image_read_fn read;
    void *context;
    uint32_t timeout_ms;
} companion_s3_cota_image_sender_config_t;

typedef struct {
    companion_s3_cota_image_sender_config_t config;
    companion_s3_cota_image_identity_t identity;
    uint32_t transaction;
    uint32_t image_offset;
    uint32_t committed_bytes;
    uint32_t pending_offset;
    uint16_t pending_bytes;
    uint8_t pending_action;
    uint8_t pending_operation;
    uint8_t error;
    uint8_t payload[COMPANION_S3_COTA_PAYLOAD_BYTES];
    uint8_t response[COMPANION_S3_COTA_FRAME_BYTES];
    size_t response_length;
    companion_s3_cota_image_sender_state_t state;
    bool initialized;
    bool bound;
} companion_s3_cota_image_sender_t;

/* Zero-initialize before init. The reader must address the exact immutable
 * admitted container; it is never selected by request bytes. All functions
 * run in the existing serialized OTA owner context. */
bool companion_s3_cota_image_sender_init(companion_s3_cota_image_sender_t *sender,
                                         const companion_s3_cota_image_sender_config_t *config);

/* Binds the exact U5 image entry from the locally admitted manifest. image_offset
 * is the container offset, while all wire offsets are relative to that image. */
bool companion_s3_cota_image_sender_bind(companion_s3_cota_image_sender_t *sender,
                                         uint32_t transaction, uint32_t image_offset,
                                         const companion_s3_cota_image_identity_t *identity);

/* Sends IMAGE_BEGIN START. No TRIAL is sent by this owner. */
bool companion_s3_cota_image_sender_start(companion_s3_cota_image_sender_t *sender);

/* Consumes one matched response and submits at most one next operation. */
bool companion_s3_cota_image_sender_poll(companion_s3_cota_image_sender_t *sender);

/* Invalidates volatile sender work after UART loss. A new session and durable
 * reconciliation are required before reset/bind/start can be used again. */
void companion_s3_cota_image_sender_invalidate(companion_s3_cota_image_sender_t *sender);
void companion_s3_cota_image_sender_reset(companion_s3_cota_image_sender_t *sender);

companion_s3_cota_image_sender_state_t
companion_s3_cota_image_sender_state(const companion_s3_cota_image_sender_t *sender);
uint32_t
companion_s3_cota_image_sender_committed_bytes(const companion_s3_cota_image_sender_t *sender);

#endif
