#ifndef COMPANION_S3_COTA_LINK_H
#define COMPANION_S3_COTA_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_COTA_HEADER_BYTES 32U
#define COMPANION_S3_COTA_PAYLOAD_BYTES 512U
#define COMPANION_S3_COTA_FRAME_BYTES 564U
#define COMPANION_S3_COTA_SESSION_BYTES 16U

typedef enum {
    COMPANION_S3_COTA_OP_HELLO = 1,
    COMPANION_S3_COTA_OP_SNAPSHOT = 2,
    COMPANION_S3_COTA_OP_ADMIT = 3,
    COMPANION_S3_COTA_OP_PACKAGE_READ = 4,
    COMPANION_S3_COTA_OP_IMAGE_BEGIN = 5,
    COMPANION_S3_COTA_OP_IMAGE_WRITE = 6,
    COMPANION_S3_COTA_OP_IMAGE_FINISH = 7,
    COMPANION_S3_COTA_OP_TRIAL = 8,
    COMPANION_S3_COTA_OP_HEALTH = 9,
    COMPANION_S3_COTA_OP_DECIDE = 10,
    COMPANION_S3_COTA_OP_CONFIRM = 11,
    COMPANION_S3_COTA_OP_ROLLBACK = 12,
    COMPANION_S3_COTA_OP_RETIRE = 13,
    COMPANION_S3_COTA_OP_TRUST_PREPARE = 14,
    COMPANION_S3_COTA_OP_TRUST_APPLY = 15,
    COMPANION_S3_COTA_OP_TRUST_FINISH = 16,
    /* S3-to-U5 only; operation IDs are direction-authenticated on the wire. */
    COMPANION_S3_COTA_OP_U5_DURABLE_STATE = 17,
    COMPANION_S3_COTA_OP_SESSION_PROBE = 18,
    COMPANION_S3_COTA_OP_PAIR_AUTH = 19
} companion_s3_cota_operation_t;

typedef struct {
    uint8_t operation;
    uint8_t flags;
    uint32_t transaction;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    uint32_t sequence;
    size_t payload_length;
    const uint8_t *payload;
} companion_s3_cota_frame_t;

/* Checks V1 frames fully and V2 envelope structure/CRC only. V2 callers must
 * authenticate with the pair-auth session owner before dispatch. */
bool companion_s3_cota_decode(const uint8_t *wire, size_t length,
                              companion_s3_cota_frame_t *frame);
size_t companion_s3_cota_encode(const companion_s3_cota_frame_t *frame, uint8_t *wire,
                                size_t capacity);
bool companion_s3_cota_response_matches(const companion_s3_cota_frame_t *request,
                                        const companion_s3_cota_frame_t *response);

typedef struct {
    uint8_t bytes[COMPANION_S3_COTA_FRAME_BYTES];
    size_t used;
    size_t expected;
    bool ready;
} companion_s3_cota_stream_t;

void companion_s3_cota_stream_reset(companion_s3_cota_stream_t *stream);
size_t companion_s3_cota_stream_feed(companion_s3_cota_stream_t *stream, const uint8_t *bytes,
                                     size_t length);
bool companion_s3_cota_stream_peek(const companion_s3_cota_stream_t *stream,
                                   companion_s3_cota_frame_t *frame);

#endif
