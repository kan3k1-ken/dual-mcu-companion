#include "s3_cota_pair_auth.h"
#include "s3_cota_link.h"

#include "mbedtls/md.h"
#include "mbedtls/sha256.h"
#include <string.h>

static const uint8_t k_pair_domain[] = "COTA-PAIR-AUTH-V1\0";
static const uint8_t k_pair_id_domain[] = "COTA-PAIR-KEY-ID-V1\0";
static const uint8_t k_proof_prefix[] = "COTA-PAIR-AUTH-V1/";
static const uint8_t k_session_domain[] = "COTA-LINK-V2-SESSION\0";
static const uint8_t k_s3_u5_domain[] = "COTA-LINK-V2-KEY/S3-TO-U5\0";
static const uint8_t k_u5_s3_domain[] = "COTA-LINK-V2-KEY/U5-TO-S3\0";
static const uint8_t k_frame_domain[] = "COTA-LINK-V2-FRAME\0";

static bool nonzero(const uint8_t *data, size_t size) {
    uint8_t value = 0U;
    if (data == NULL) return false;
    for (size_t i = 0U; i < size; ++i) value |= data[i];
    return value != 0U;
}

static bool equal_secret(const uint8_t *left, const uint8_t *right, size_t size) {
    uint8_t difference = 0U;
    for (size_t i = 0U; i < size; ++i) difference |= (uint8_t)(left[i] ^ right[i]);
    return difference == 0U;
}

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8U);
}

static void put32(uint8_t *p, uint32_t value) {
    for (size_t i = 0U; i < 4U; ++i) p[i] = (uint8_t)(value >> (8U * i));
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U |
           (uint32_t)p[3] << 24U;
}

static uint32_t crc32(const uint8_t *data, size_t size) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}

static bool hmac_parts(const uint8_t key[32], const uint8_t *const *parts, const size_t *sizes,
                       size_t count, uint8_t output[32]) {
    const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    mbedtls_md_context_t context;
    bool ok = info != NULL && key != NULL && output != NULL;
    mbedtls_md_init(&context);
    if (ok) ok = mbedtls_md_setup(&context, info, 1) == 0 &&
                 mbedtls_md_hmac_starts(&context, key, 32U) == 0;
    for (size_t i = 0U; ok && i < count; ++i) {
        ok = (sizes[i] == 0U || parts[i] != NULL) &&
             mbedtls_md_hmac_update(&context, parts[i], sizes[i]) == 0;
    }
    if (ok) ok = mbedtls_md_hmac_finish(&context, output) == 0;
    mbedtls_md_free(&context);
    return ok;
}

static bool hash_parts(const uint8_t *const *parts, const size_t *sizes, size_t count,
                       uint8_t output[32]) {
    mbedtls_sha256_context context;
    bool ok = output != NULL;
    mbedtls_sha256_init(&context);
    if (ok) ok = mbedtls_sha256_starts(&context, 0) == 0;
    for (size_t i = 0U; ok && i < count; ++i)
        ok = (sizes[i] == 0U || parts[i] != NULL) &&
             mbedtls_sha256_update(&context, parts[i], sizes[i]) == 0;
    if (ok) ok = mbedtls_sha256_finish(&context, output) == 0;
    mbedtls_sha256_free(&context);
    return ok;
}

bool s3_cota_auth_pair_key_id(const uint8_t key[32], uint8_t id[8]) {
    uint8_t digest[32];
    const uint8_t *parts[] = {k_pair_id_domain, key};
    const size_t sizes[] = {sizeof(k_pair_id_domain) - 1U, 32U};
    if (key == NULL || id == NULL || !nonzero(key, 32U) || !hash_parts(parts, sizes, 2U, digest))
        return false;
    memcpy(id, digest, 8U);
    memset(digest, 0, sizeof(digest));
    return true;
}

bool s3_cota_auth_pair_record_valid(const s3_cota_pair_record_t *record) {
    uint8_t expected[8];
    if (record == NULL || record->generation == 0U || !nonzero(record->key, sizeof(record->key)) ||
        !nonzero(record->key_id, sizeof(record->key_id)) ||
        !nonzero(record->s3_mac, sizeof(record->s3_mac)) ||
        !nonzero(record->u5_uid, sizeof(record->u5_uid)) ||
        (record->s3_mac[0] & 1U) != 0U ||
        !s3_cota_auth_pair_key_id(record->key, expected)) {
        return false;
    }
    const bool valid = equal_secret(expected, record->key_id, sizeof(expected));
    memset(expected, 0, sizeof(expected));
    return valid;
}

bool s3_cota_auth_transcript(const uint8_t hello[16], const uint8_t mac[6], const uint8_t uid[12],
                             uint32_t generation, const uint8_t nonce_s3[16],
                             const uint8_t nonce_u5[16], uint32_t seq_s3, uint32_t seq_u5,
                             uint8_t transcript[78]) {
    if (hello == NULL || mac == NULL || uid == NULL || nonce_s3 == NULL || nonce_u5 == NULL ||
        transcript == NULL || generation == 0U || seq_s3 == 0U || seq_u5 == 0U ||
        !nonzero(hello, 16U) || !nonzero(mac, 6U) || !nonzero(uid, 12U) ||
        !nonzero(nonce_s3, 16U) || !nonzero(nonce_u5, 16U)) return false;
    size_t at = 0U;
    memcpy(transcript + at, hello, 16U); at += 16U;
    memcpy(transcript + at, mac, 6U); at += 6U;
    memcpy(transcript + at, uid, 12U); at += 12U;
    put32(transcript + at, generation); at += 4U;
    put32(transcript + at, seq_s3); at += 4U;
    put32(transcript + at, seq_u5); at += 4U;
    memcpy(transcript + at, nonce_s3, 16U); at += 16U;
    memcpy(transcript + at, nonce_u5, 16U);
    return true;
}

bool s3_cota_auth_proof(const uint8_t key[32], bool local_is_s3, const uint8_t transcript[78],
                        uint8_t proof[32]) {
    const uint8_t role[] = {local_is_s3 ? 'S' : 'U', local_is_s3 ? '3' : '5'};
    const uint8_t zero = 0U;
    const uint8_t *parts[] = {k_proof_prefix, role, &zero, k_pair_domain, transcript};
    const size_t sizes[] = {sizeof(k_proof_prefix) - 1U, sizeof(role), 1U,
                            sizeof(k_pair_domain) - 1U, 78U};
    if (key == NULL || transcript == NULL || proof == NULL || !nonzero(key, 32U) ||
        !nonzero(transcript, 78U)) return false;
    return hmac_parts(key, parts, sizes, 5U, proof);
}

static bool derive(const uint8_t key[32], const uint8_t *domain, size_t domain_size,
                   uint8_t output[32]) {
    const uint8_t *parts[] = {domain};
    const size_t sizes[] = {domain_size};
    return hmac_parts(key, parts, sizes, 1U, output);
}

bool s3_cota_auth_derive(const uint8_t key[32], const uint8_t transcript[78], uint8_t session[16],
                         uint8_t key_s3_u5[32], uint8_t key_u5_s3[32]) {
    uint8_t master[32], tx[32], rx[32];
    const uint8_t *parts[] = {k_session_domain, k_pair_domain, transcript};
    const size_t sizes[] = {sizeof(k_session_domain) - 1U, sizeof(k_pair_domain) - 1U, 78U};
    if (key == NULL || transcript == NULL || session == NULL || key_s3_u5 == NULL ||
        key_u5_s3 == NULL || !nonzero(key, 32U) || !nonzero(transcript, 78U) ||
        !hmac_parts(key, parts, sizes, 3U, master) ||
        !derive(master, k_s3_u5_domain, sizeof(k_s3_u5_domain) - 1U, tx) ||
        !derive(master, k_u5_s3_domain, sizeof(k_u5_s3_domain) - 1U, rx)) {
        memset(master, 0, sizeof(master));
        return false;
    }
    memcpy(session, master, 16U);
    memcpy(key_s3_u5, tx, 32U);
    memcpy(key_u5_s3, rx, 32U);
    memset(master, 0, sizeof(master));
    memset(tx, 0, sizeof(tx));
    memset(rx, 0, sizeof(rx));
    return true;
}

static bool valid_frame(const s3_cota_auth_frame_t *frame) {
    return frame != NULL && frame->operation > COMPANION_S3_COTA_OP_HELLO &&
           frame->operation <= COMPANION_S3_COTA_OP_SESSION_PROBE &&
           (frame->flags == 0U || frame->flags == 1U || frame->flags == 3U) &&
           frame->sequence != 0U && nonzero(frame->session, sizeof(frame->session)) &&
           frame->payload_length <= 512U &&
           (frame->payload_length == 0U || frame->payload != NULL);
}

static bool valid_direction(s3_cota_auth_direction_t direction) {
    return direction == S3_COTA_AUTH_S3_TO_U5 || direction == S3_COTA_AUTH_U5_TO_S3;
}

static bool frame_tag(const uint8_t key[32], s3_cota_auth_direction_t direction,
                      const uint8_t *body, size_t bytes, uint8_t tag[32]) {
    const uint8_t direction_byte = direction == S3_COTA_AUTH_S3_TO_U5 ? 'S' : 'U';
    const uint8_t *parts[] = {k_frame_domain, &direction_byte, body};
    const size_t sizes[] = {sizeof(k_frame_domain) - 1U, 1U, bytes};
    return hmac_parts(key, parts, sizes, 3U, tag);
}

size_t s3_cota_auth_encode(const s3_cota_auth_frame_t *frame, const uint8_t key[32],
                           s3_cota_auth_direction_t direction, uint8_t *wire, size_t capacity) {
    uint8_t tag[32];
    const size_t body_bytes = frame == NULL ? 0U : 32U + frame->payload_length;
    const size_t total = body_bytes + 20U;
    if (key == NULL || wire == NULL || !nonzero(key, 32U) || !valid_direction(direction) ||
        !valid_frame(frame) || capacity < total) return 0U;
    wire[0] = 0xc3U; wire[1] = 0x3cU; wire[2] = 2U; wire[3] = 6U;
    wire[4] = frame->operation; wire[5] = frame->flags;
    put16(wire + 6U, (uint16_t)frame->payload_length);
    put32(wire + 8U, frame->transaction);
    memcpy(wire + 12U, frame->session, 16U);
    put32(wire + 28U, frame->sequence);
    if (frame->payload_length != 0U) memcpy(wire + 32U, frame->payload, frame->payload_length);
    if (!frame_tag(key, direction, wire, body_bytes, tag)) return 0U;
    memcpy(wire + body_bytes, tag, 16U);
    put32(wire + body_bytes + 16U, crc32(wire, body_bytes + 16U));
    memset(tag, 0, sizeof(tag));
    return total;
}

bool s3_cota_auth_decode(const uint8_t *wire, size_t length, const uint8_t key[32],
                         s3_cota_auth_direction_t direction, const uint8_t expected_session[16],
                         s3_cota_auth_frame_t *frame) {
    uint8_t tag[32];
    if (wire == NULL || key == NULL || expected_session == NULL || frame == NULL ||
        length < 52U || length > S3_COTA_AUTH_FRAME_BYTES || !valid_direction(direction) ||
        !nonzero(key, 32U) || wire[0] != 0xc3U || wire[1] != 0x3cU || wire[2] != 2U ||
        wire[3] != 6U) return false;
    const size_t payload_bytes = (size_t)wire[6] | ((size_t)wire[7] << 8U);
    const size_t body_bytes = 32U + payload_bytes;
    if (payload_bytes > 512U || length != body_bytes + 20U ||
        !frame_tag(key, direction, wire, body_bytes, tag)) return false;
    const bool valid_tag = equal_secret(tag, wire + body_bytes, 16U);
    memset(tag, 0, sizeof(tag));
    if (!valid_tag || get32(wire + body_bytes + 16U) != crc32(wire, body_bytes + 16U) ||
        memcmp(wire + 12U, expected_session, 16U) != 0) return false;
    s3_cota_auth_frame_t decoded = {.operation = wire[4], .flags = wire[5],
        .transaction = get32(wire + 8U), .sequence = get32(wire + 28U),
        .payload = wire + 32U, .payload_length = payload_bytes};
    memcpy(decoded.session, wire + 12U, sizeof(decoded.session));
    if (!valid_frame(&decoded)) return false;
    *frame = decoded;
    return true;
}
