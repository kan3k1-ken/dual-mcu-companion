#include "u5_cota_pair_auth.h"
#include "u5_cota_link.h"

#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/hmac.h>
#include <tinycrypt/sha256.h>

static const uint8_t k_pair_domain[] = "COTA-PAIR-AUTH-V1\0";
static const uint8_t k_pair_id_domain[] = "COTA-PAIR-KEY-ID-V1\0";
static const uint8_t k_proof_prefix[] = "COTA-PAIR-AUTH-V1/";
static const uint8_t k_session_domain[] = "COTA-LINK-V2-SESSION\0";
static const uint8_t k_s3_u5_domain[] = "COTA-LINK-V2-KEY/S3-TO-U5\0";
static const uint8_t k_u5_s3_domain[] = "COTA-LINK-V2-KEY/U5-TO-S3\0";
static const uint8_t k_frame_domain[] = "COTA-LINK-V2-FRAME\0";
static const uint8_t k_direction_s3 = 'S';
static const uint8_t k_direction_u5 = 'U';

static bool nonzero(const uint8_t *data, size_t size) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < size; ++i)
        value |= data[i];
    return value != 0U;
}

static void put32(uint8_t *data, uint32_t value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U);
    data[3] = (uint8_t)(value >> 24U);
}

static uint32_t get32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8U) | ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static uint32_t get_crc(const uint8_t *data) { return get32(data); }

static void put16(uint8_t *data, uint16_t value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8U);
}

static bool hmac_parts(const uint8_t key[32], const uint8_t *const *parts, const size_t *sizes,
                       size_t count, uint8_t output[32]) {
    struct tc_hmac_state_struct state;
    if (key == NULL || output == NULL || tc_hmac_set_key(&state, key, 32U) != TC_CRYPTO_SUCCESS ||
        tc_hmac_init(&state) != TC_CRYPTO_SUCCESS)
        return false;
    for (size_t i = 0U; i < count; ++i) {
        if (sizes[i] > UINT32_MAX || (sizes[i] != 0U && parts[i] == NULL) ||
            (sizes[i] != 0U &&
             tc_hmac_update(&state, parts[i], (unsigned int)sizes[i]) != TC_CRYPTO_SUCCESS)) {
            memset(&state, 0, sizeof(state));
            return false;
        }
    }
    return tc_hmac_final(output, 32U, &state) == TC_CRYPTO_SUCCESS;
}

static bool hash_parts(const uint8_t *const *parts, const size_t *sizes, size_t count,
                       uint8_t output[32]) {
    struct tc_sha256_state_struct state;
    if (output == NULL || tc_sha256_init(&state) != TC_CRYPTO_SUCCESS)
        return false;
    for (size_t i = 0U; i < count; ++i) {
        if (tc_sha256_update(&state, parts[i], sizes[i]) != TC_CRYPTO_SUCCESS) {
            memset(&state, 0, sizeof(state));
            return false;
        }
    }
    return tc_sha256_final(output, &state) == TC_CRYPTO_SUCCESS;
}

static bool valid_frame(const u5_cota_auth_frame_t *frame) {
    return frame != NULL && frame->operation > 1U && frame->operation <= 18U &&
           (frame->flags == 0U || frame->flags == 1U || frame->flags == 3U) &&
           frame->sequence != 0U && nonzero(frame->session, sizeof(frame->session)) &&
           frame->payload_length <= 512U && (frame->payload_length == 0U || frame->payload != NULL);
}

static bool valid_direction(u5_cota_auth_direction_t direction) {
    return direction == U5_COTA_AUTH_S3_TO_U5 || direction == U5_COTA_AUTH_U5_TO_S3;
}

bool u5_cota_auth_pair_key_id(const uint8_t key[32], uint8_t id[8]) {
    uint8_t digest[32];
    const uint8_t *parts[] = {k_pair_id_domain, key};
    const size_t sizes[] = {sizeof(k_pair_id_domain) - 1U, 32U};
    if (key == NULL || id == NULL || !nonzero(key, 32U) || !hash_parts(parts, sizes, 2U, digest))
        return false;
    memcpy(id, digest, 8U);
    memset(digest, 0, sizeof(digest));
    return true;
}

bool u5_cota_auth_transcript(const uint8_t hello_session[16], const uint8_t s3_mac[6],
                             const uint8_t u5_uid[12], uint32_t generation,
                             const uint8_t nonce_s3[16], const uint8_t nonce_u5[16],
                             uint32_t sequence_s3, uint32_t sequence_u5, uint8_t transcript[78]) {
    if (hello_session == NULL || s3_mac == NULL || u5_uid == NULL || nonce_s3 == NULL ||
        nonce_u5 == NULL || transcript == NULL || generation == 0U || sequence_s3 == 0U ||
        sequence_u5 == 0U || !nonzero(hello_session, 16U) || !nonzero(s3_mac, 6U) ||
        !nonzero(u5_uid, 12U) || !nonzero(nonce_s3, 16U) || !nonzero(nonce_u5, 16U))
        return false;
    size_t at = 0U;
    memcpy(transcript + at, hello_session, 16U);
    at += 16U;
    memcpy(transcript + at, s3_mac, 6U);
    at += 6U;
    memcpy(transcript + at, u5_uid, 12U);
    at += 12U;
    put32(transcript + at, generation);
    at += 4U;
    put32(transcript + at, sequence_s3);
    at += 4U;
    put32(transcript + at, sequence_u5);
    at += 4U;
    memcpy(transcript + at, nonce_s3, 16U);
    at += 16U;
    memcpy(transcript + at, nonce_u5, 16U);
    return true;
}

bool u5_cota_auth_proof(const uint8_t key[32], bool local_is_s3, const uint8_t transcript[78],
                        uint8_t proof[32]) {
    const uint8_t role[] = {local_is_s3 ? 'S' : 'U', local_is_s3 ? '3' : '5'};
    const uint8_t zero = 0U;
    const uint8_t *parts[] = {k_proof_prefix, role, &zero, k_pair_domain, transcript};
    const size_t sizes[] = {sizeof(k_proof_prefix) - 1U, sizeof(role), 1U,
                            sizeof(k_pair_domain) - 1U, 78U};
    if (key == NULL || transcript == NULL || proof == NULL || !nonzero(key, 32U) ||
        !nonzero(transcript, 78U))
        return false;
    return hmac_parts(key, parts, sizes, 5U, proof);
}

static bool derive(const uint8_t key[32], const uint8_t *domain, size_t domain_size,
                   const uint8_t *transcript, size_t transcript_size, uint8_t output[32]) {
    const uint8_t *parts[] = {domain, transcript};
    const size_t sizes[] = {domain_size, transcript_size};
    return hmac_parts(key, parts, sizes, 2U, output);
}

bool u5_cota_auth_derive(const uint8_t key[32], const uint8_t transcript[78], uint8_t session[16],
                         uint8_t key_s3_to_u5[32], uint8_t key_u5_to_s3[32]) {
    uint8_t master[32], derived_s3_u5[32], derived_u5_s3[32];
    const uint8_t *master_parts[] = {k_session_domain, k_pair_domain, transcript};
    const size_t master_sizes[] = {sizeof(k_session_domain) - 1U, sizeof(k_pair_domain) - 1U, 78U};
    if (key == NULL || transcript == NULL || session == NULL || key_s3_to_u5 == NULL ||
        key_u5_to_s3 == NULL || !nonzero(key, 32U) || !nonzero(transcript, 78U) ||
        !hmac_parts(key, master_parts, master_sizes, 3U, master) ||
        !derive(master, k_s3_u5_domain, sizeof(k_s3_u5_domain) - 1U, NULL, 0U, derived_s3_u5) ||
        !derive(master, k_u5_s3_domain, sizeof(k_u5_s3_domain) - 1U, NULL, 0U, derived_u5_s3)) {
        memset(master, 0, sizeof(master));
        return false;
    }
    memcpy(session, master, 16U);
    memcpy(key_s3_to_u5, derived_s3_u5, 32U);
    memcpy(key_u5_to_s3, derived_u5_s3, 32U);
    memset(master, 0, sizeof(master));
    memset(derived_s3_u5, 0, sizeof(derived_s3_u5));
    memset(derived_u5_s3, 0, sizeof(derived_u5_s3));
    return true;
}

static size_t build_body(const u5_cota_auth_frame_t *frame, uint8_t *body, size_t capacity) {
    if (!valid_frame(frame) || body == NULL || capacity < 32U + frame->payload_length)
        return 0U;
    body[0] = 0xc3U;
    body[1] = 0x3cU;
    body[2] = 2U;
    body[3] = 6U;
    body[4] = frame->operation;
    body[5] = frame->flags;
    put16(body + 6U, (uint16_t)frame->payload_length);
    put32(body + 8U, frame->transaction);
    memcpy(body + 12U, frame->session, 16U);
    put32(body + 28U, frame->sequence);
    if (frame->payload_length != 0U)
        memcpy(body + 32U, frame->payload, frame->payload_length);
    return 32U + frame->payload_length;
}

static bool frame_tag(const uint8_t key[32], u5_cota_auth_direction_t direction,
                      const uint8_t *body, size_t body_length, uint8_t tag[32]) {
    const uint8_t direction_byte =
        direction == U5_COTA_AUTH_S3_TO_U5 ? k_direction_s3 : k_direction_u5;
    const uint8_t *parts[] = {k_frame_domain, &direction_byte, body};
    const size_t sizes[] = {sizeof(k_frame_domain) - 1U, 1U, body_length};
    return hmac_parts(key, parts, sizes, 3U, tag);
}

size_t u5_cota_auth_encode(const u5_cota_auth_frame_t *frame, const uint8_t key[32],
                           u5_cota_auth_direction_t direction, uint8_t *wire, size_t capacity) {
    uint8_t tag[32];
    const size_t body_length = frame == NULL ? 0U : 32U + frame->payload_length;
    const size_t total = body_length + 20U;
    if (key == NULL || wire == NULL || !nonzero(key, 32U) || !valid_direction(direction) ||
        capacity < total || build_body(frame, wire, capacity) != body_length ||
        !frame_tag(key, direction, wire, body_length, tag))
        return 0U;
    memcpy(wire + body_length, tag, 16U);
    const uint32_t crc = u5_cota_crc32(wire, body_length + 16U);
    put32(wire + body_length + 16U, crc);
    memset(tag, 0, sizeof(tag));
    return total;
}

bool u5_cota_auth_decode(const uint8_t *wire, size_t length, const uint8_t key[32],
                         u5_cota_auth_direction_t direction, const uint8_t expected_session[16],
                         u5_cota_auth_frame_t *frame) {
    uint8_t tag[32];
    if (wire == NULL || key == NULL || expected_session == NULL || frame == NULL || length < 52U ||
        length > U5_COTA_AUTH_FRAME_BYTES || !valid_direction(direction) || !nonzero(key, 32U) ||
        wire[0] != 0xc3U || wire[1] != 0x3cU || wire[2] != 2U || wire[3] != 6U)
        return false;
    const size_t payload_length = (size_t)wire[6] | ((size_t)wire[7] << 8U);
    const size_t body_length = 32U + payload_length;
    if (payload_length > 512U || length != body_length + 20U ||
        !frame_tag(key, direction, wire, body_length, tag))
        return false;
    uint8_t diff = 0U;
    for (size_t i = 0U; i < U5_COTA_PAIR_TAG_BYTES; ++i)
        diff |= (uint8_t)(tag[i] ^ wire[body_length + i]);
    memset(tag, 0, sizeof(tag));
    if (diff != 0U || get_crc(wire + length - 4U) != u5_cota_crc32(wire, length - 4U) ||
        memcmp(wire + 12U, expected_session, 16U) != 0)
        return false;
    u5_cota_auth_frame_t decoded = {.operation = wire[4],
                                    .flags = wire[5],
                                    .transaction = get32(wire + 8U),
                                    .sequence = get32(wire + 28U),
                                    .payload = wire + 32U,
                                    .payload_length = payload_length};
    memcpy(decoded.session, wire + 12U, sizeof(decoded.session));
    if (!valid_frame(&decoded))
        return false;
    *frame = decoded;
    return true;
}
