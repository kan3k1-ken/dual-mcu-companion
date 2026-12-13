#include "s3_cota_pair_commission.h"

#include "mbedtls/ccm.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/hkdf.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"

#include <string.h>

static const uint8_t binding_domain[] = "COTA-PAIR-COMMISSION-BINDING-V1";
static const uint8_t info[] = "COTA-PAIR-COMMISSION-V1";
static const uint8_t ack_domain[] = "COTA-PAIR-COMMISSION-ACK-V1";

static void wipe(void *buffer, size_t bytes) {
    volatile uint8_t *p = buffer;
    while (bytes-- != 0U) {
        *p++ = 0U;
    }
}
static bool equal(const uint8_t *a, const uint8_t *b, size_t bytes) {
    uint8_t difference = 0U;
    for (size_t i = 0U; i < bytes; ++i) {
        difference |= a[i] ^ b[i];
    }
    return difference == 0U;
}
static bool nonzero(const uint8_t *p, size_t bytes) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < bytes; ++i) {
        value |= p[i];
    }
    return value != 0U;
}
static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i) {
        p[i] = (uint8_t)(value >> (8U * i));
    }
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static uint32_t crc32(const uint8_t *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}
static bool binding_valid(const companion_s3_pair_commission_config_t *c) {
    uint8_t body[sizeof(binding_domain) + 4U + 6U + 12U + 8U + 65U], digest[32];
    size_t offset = sizeof(binding_domain);
    memcpy(body, binding_domain, offset);
    put32(body + offset, c->generation);
    offset += 4U;
    memcpy(body + offset, c->s3_mac, 6U);
    offset += 6U;
    memcpy(body + offset, c->u5_uid, 12U);
    offset += 12U;
    memcpy(body + offset, c->key_id, 8U);
    offset += 8U;
    memcpy(body + offset, c->host_public, 65U);
    return mbedtls_sha256(body, sizeof(body), digest, 0) == 0 && equal(digest, c->binding, 32U);
}

void companion_s3_pair_commission_clear(companion_s3_pair_commission_t *o) {
    if (o != NULL) {
        wipe(o, sizeof(*o));
    }
}

bool companion_s3_pair_commission_begin(companion_s3_pair_commission_t *o,
                                        const companion_s3_pair_commission_config_t *c,
                                        const uint8_t source[32], const uint8_t probe[24],
                                        uint8_t hello[239]) {
    if (hello != NULL) {
        memset(hello, 0, COMPANION_S3_PAIR_HELLO_BYTES);
    }
    if (o == NULL || c == NULL || source == NULL || probe == NULL || hello == NULL ||
        o->initialized || c->generation == 0U || c->eligible == NULL || c->random == NULL ||
        c->install == NULL || c->read == NULL || c->clock == NULL || !nonzero(c->key_id, 8U) ||
        !nonzero(c->s3_mac, 6U) || (c->s3_mac[0] & 1U) != 0U || !nonzero(c->u5_uid, 12U) ||
        c->host_public[0] != 4U || !binding_valid(c) || !nonzero(source, 32U) ||
        memcmp(probe, "CPQ1", 4U) != 0 || !nonzero(probe + 4U, 16U) ||
        le32(probe + 20U) != crc32(probe, 20U) || !c->eligible(c->context, NULL)) {
        return false;
    }
    o->config = *c;
    uint8_t peer[66] = {65U}, point[66], secret[32], digest[32];
    size_t point_bytes = 0U, secret_bytes = 0U;
    mbedtls_ecdh_context ecdh;
    mbedtls_ecdh_init(&ecdh);
    memcpy(peer + 1U, c->host_public, 65U);
    bool ok = c->clock(c->context, &o->started_ms) &&
              mbedtls_ecdh_setup(&ecdh, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
              mbedtls_ecdh_read_public(&ecdh, peer, sizeof(peer)) == 0 &&
              mbedtls_ecdh_make_public(&ecdh, &point_bytes, point, sizeof(point), c->random,
                                       c->context) == 0 &&
              point_bytes == sizeof(point) && point[0] == 65U && point[1] == 4U &&
              mbedtls_ecdh_calc_secret(&ecdh, &secret_bytes, secret, sizeof(secret), c->random,
                                       c->context) == 0 &&
              secret_bytes == sizeof(secret) && nonzero(secret, sizeof(secret));
    if (ok) {
        memcpy(o->hello, "CPH1", 4U);
        o->hello[4] = 2U;
        memset(o->hello + 5U, 0, 3U);
        put32(o->hello + 8U, c->generation);
        memcpy(o->hello + 12U, c->s3_mac, 6U);
        memcpy(o->hello + 18U, c->u5_uid, 12U);
        memcpy(o->hello + 30U, c->binding, 32U);
        memcpy(o->hello + 62U, source, 32U);
        memcpy(o->hello + 94U, point + 1U, 65U);
        memcpy(o->hello + 223U, probe + 4U, 16U);
        ok = c->random(c->context, o->hello + 159U, 32U) == 0 && nonzero(o->hello + 159U, 32U) &&
             mbedtls_sha256(c->host_public, 65U, o->hello + 191U, 0) == 0 &&
             mbedtls_sha256(o->hello, sizeof(o->hello), digest, 0) == 0 &&
             mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), digest, sizeof(digest),
                          secret, sizeof(secret), info, sizeof(info), o->material,
                          sizeof(o->material)) == 0 &&
             c->eligible(c->context, NULL);
    }
    mbedtls_ecdh_free(&ecdh);
    wipe(secret, sizeof(secret));
    wipe(digest, sizeof(digest));
    if (!ok) {
        companion_s3_pair_commission_clear(o);
        return false;
    }
    o->initialized = o->awaiting = true;
    memcpy(hello, o->hello, sizeof(o->hello));
    return true;
}

static bool current(companion_s3_pair_commission_t *o, const s3_cota_pair_record_t *record) {
    uint32_t now_ms;
    return o->config.clock(o->config.context, &now_ms) &&
           (uint32_t)(now_ms - o->started_ms) <= COMPANION_S3_PAIR_COMMAND_TIMEOUT_MS &&
           o->config.eligible(o->config.context, record);
}
static bool record_exact(const s3_cota_pair_record_t *a, const s3_cota_pair_record_t *b) {
    return a->generation == b->generation && equal(a->key, b->key, 32U) &&
           equal(a->key_id, b->key_id, 8U) && equal(a->s3_mac, b->s3_mac, 6U) &&
           equal(a->u5_uid, b->u5_uid, 12U);
}
static bool write_guard(void *context, const s3_cota_pair_record_t *record) {
    companion_s3_pair_commission_t *o = context;
    return o->authenticated && record == &o->record && current(o, record) &&
           s3_cota_auth_pair_record_valid(record) && record->generation == o->config.generation &&
           equal(record->key_id, o->config.key_id, 8U) &&
           equal(record->s3_mac, o->config.s3_mac, 6U) &&
           equal(record->u5_uid, o->config.u5_uid, 12U);
}

bool companion_s3_pair_commission_apply(companion_s3_pair_commission_t *o,
                                        const uint8_t command[90], uint8_t result[84]) {
    if (result != NULL) {
        memset(result, 0, COMPANION_S3_PAIR_RESULT_BYTES);
    }
    if (o == NULL || command == NULL || result == NULL || !o->initialized || !o->awaiting) {
        return false;
    }
    o->awaiting = false; /* Consume before decrypt/effect; never reuse a nonce. */
    uint8_t raw[70] = {0};
    s3_cota_pair_record_t readback = {0};
    mbedtls_ccm_context ccm;
    mbedtls_ccm_init(&ccm);
    bool ok =
        memcmp(command, "CPC1", 4U) == 0 && current(o, NULL) &&
        mbedtls_ccm_setkey(&ccm, MBEDTLS_CIPHER_ID_AES, o->material, 128U) == 0 &&
        mbedtls_ccm_auth_decrypt(&ccm, sizeof(raw), o->material + 16U, 13U, o->hello,
                                 sizeof(o->hello), command + 4U, raw, command + 74U, 16U) == 0 &&
        memcmp(raw, "CPR1", 4U) == 0 && le32(raw + 66U) == crc32(raw, 66U);
    mbedtls_ccm_free(&ccm);
    if (ok) {
        o->record.generation = le32(raw + 4U);
        memcpy(o->record.key, raw + 8U, 32U);
        memcpy(o->record.key_id, raw + 40U, 8U);
        memcpy(o->record.s3_mac, raw + 48U, 6U);
        memcpy(o->record.u5_uid, raw + 54U, 12U);
        o->authenticated = true;
        ok = write_guard(o, &o->record);
    }
    if (ok) {
        companion_s3_cota_pair_install_result_t status =
            o->config.install(o->config.context, &o->record, write_guard, o);
        if (status == COMPANION_S3_COTA_PAIR_INSTALL_PRESENT ||
            status == COMPANION_S3_COTA_PAIR_INSTALL_INSTALLED) {
            if (!write_guard(o, &o->record) || !o->config.read(o->config.context, &readback) ||
                !s3_cota_auth_pair_record_valid(&readback) ||
                !record_exact(&o->record, &readback) || !write_guard(o, &o->record)) {
                status = COMPANION_S3_COTA_PAIR_INSTALL_UNCERTAIN;
            }
        } else if (status != COMPANION_S3_COTA_PAIR_INSTALL_DISABLED &&
                   status != COMPANION_S3_COTA_PAIR_INSTALL_REFUSED &&
                   status != COMPANION_S3_COTA_PAIR_INSTALL_UNCERTAIN) {
            status = COMPANION_S3_COTA_PAIR_INSTALL_UNCERTAIN;
        }
        memcpy(result, "CPA1", 4U);
        result[4] = 2U;
        result[5] = (uint8_t)status;
        if (status == COMPANION_S3_COTA_PAIR_INSTALL_PRESENT ||
            status == COMPANION_S3_COTA_PAIR_INSTALL_INSTALLED) {
            put32(result + 8U, readback.generation);
            memcpy(result + 12U, readback.key_id, 8U);
        }
        uint8_t body[sizeof(ack_domain) + 52U];
        memcpy(body, ack_domain, sizeof(ack_domain));
        ok = mbedtls_sha256(o->hello, sizeof(o->hello), result + 20U, 0) == 0;
        memcpy(body + sizeof(ack_domain), result, 52U);
        ok = ok && mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), o->material + 29U,
                                   32U, body, sizeof(body), result + 52U) == 0;
    }
    wipe(raw, sizeof(raw));
    wipe(&readback, sizeof(readback));
    companion_s3_pair_commission_clear(o);
    if (!ok) {
        memset(result, 0, COMPANION_S3_PAIR_RESULT_BYTES);
    }
    return ok;
}
