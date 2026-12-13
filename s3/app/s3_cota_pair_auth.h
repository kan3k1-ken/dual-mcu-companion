#ifndef S3_COTA_PAIR_AUTH_H
#define S3_COTA_PAIR_AUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define S3_COTA_PAIR_KEY_BYTES 32U
#define S3_COTA_PAIR_PROOF_BYTES 32U
#define S3_COTA_PAIR_TAG_BYTES 16U
#define S3_COTA_AUTH_HEADER_BYTES 32U
#define S3_COTA_AUTH_FRAME_BYTES 564U
#define S3_COTA_AUTH_TRANSCRIPT_BYTES 78U

typedef struct {
    uint8_t operation;
    uint8_t flags;
    uint32_t transaction;
    uint8_t session[16];
    uint32_t sequence;
    const uint8_t *payload;
    size_t payload_length;
} s3_cota_auth_frame_t;

typedef enum {
    S3_COTA_AUTH_S3_TO_U5 = 0,
    S3_COTA_AUTH_U5_TO_S3 = 1
} s3_cota_auth_direction_t;

typedef struct {
    uint8_t key[32];
    uint8_t key_id[8];
    uint8_t s3_mac[6];
    uint8_t u5_uid[12];
    uint32_t generation;
} s3_cota_pair_record_t;

bool s3_cota_auth_pair_key_id(const uint8_t key[32], uint8_t id[8]);
bool s3_cota_auth_pair_record_valid(const s3_cota_pair_record_t *record);
bool s3_cota_auth_transcript(const uint8_t hello_session[16], const uint8_t s3_mac[6],
                             const uint8_t u5_uid[12], uint32_t generation,
                             const uint8_t nonce_s3[16], const uint8_t nonce_u5[16],
                             uint32_t sequence_s3, uint32_t sequence_u5, uint8_t transcript[78]);
bool s3_cota_auth_proof(const uint8_t key[32], bool local_is_s3, const uint8_t transcript[78],
                        uint8_t proof[32]);
bool s3_cota_auth_derive(const uint8_t key[32], const uint8_t transcript[78], uint8_t session[16],
                         uint8_t key_s3_to_u5[32], uint8_t key_u5_to_s3[32]);
size_t s3_cota_auth_encode(const s3_cota_auth_frame_t *frame, const uint8_t key[32],
                           s3_cota_auth_direction_t direction, uint8_t *wire, size_t capacity);
bool s3_cota_auth_decode(const uint8_t *wire, size_t length, const uint8_t key[32],
                         s3_cota_auth_direction_t direction, const uint8_t expected_session[16],
                         s3_cota_auth_frame_t *frame);

#endif
