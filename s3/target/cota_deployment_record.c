#include "cota_deployment_record.h"
#include "cota_crypto.h"
#include "mbedtls/sha256.h"

#include <string.h>

const uint8_t companion_cota_deployment_s3_native_root[32] = {
    0x74, 0x3c, 0xdf, 0x83, 0x63, 0xe0, 0xc7, 0xce, 0x8c, 0x82, 0x6d, 0x6e, 0xcc, 0x36, 0xd0, 0x76,
    0x0b, 0x58, 0x85, 0x21, 0x54, 0x43, 0x43, 0xb4, 0xa7, 0x74, 0x23, 0x58, 0x71, 0xaa, 0x2c, 0x70};

static const uint8_t u5_native_root[32] = {
    0x9d, 0x73, 0xbf, 0x0d, 0xd5, 0x86, 0xee, 0x84, 0x80, 0x52, 0x81, 0x08, 0x29, 0xd2, 0xd9, 0xa0,
    0x38, 0x32, 0x60, 0xb0, 0x4d, 0xf7, 0xc5, 0x8b, 0x06, 0x52, 0x5e, 0xbf, 0xb8, 0x68, 0x00, 0xa7};

static bool all_value(const uint8_t *p, size_t bytes, uint8_t value) {
    for (size_t i = 0U; i < bytes; ++i) {
        if (p[i] != value) {
            return false;
        }
    }
    return true;
}

bool companion_cota_deployment_record_validate(const uint8_t *record, size_t bytes,
                                               const uint8_t factory_mac[6],
                                               const uint8_t public_key[65]) {
    static const uint8_t header[16] = {'C', 'D', 'P', '1', 1U, 0U, 32U, 1U,
                                       1U,  0U,  0U,  0U,  3U, 0U, 0U,  0U};
    static const char domain[] = "COTA-DEPLOYMENT-V1";
    static const char profile[] = COMPANION_COTA_DEPLOYMENT_BUS_PROFILE;
    if (record == NULL || factory_mac == NULL || public_key == NULL ||
        bytes != COMPANION_COTA_DEPLOYMENT_BYTES || memcmp(record, header, sizeof(header)) != 0 ||
        all_value(record + 16U, 12U, 0U) || all_value(record + 16U, 12U, 0xffU) ||
        all_value(factory_mac, 6U, 0U) || all_value(factory_mac, 6U, 0xffU) ||
        (factory_mac[0] & 1U) != 0U || memcmp(record + 28U, factory_mac, 6U) != 0 ||
        !all_value(record + 34U, 6U, 0U) || !all_value(record + 200U, 24U, 0U) ||
        all_value(record + 168U, 32U, 0U) ||
        memcmp(record + 40U, companion_cota_deployment_s3_native_root, 32U) != 0 ||
        memcmp(record + 72U, u5_native_root, 32U) != 0) {
        return false;
    }
    uint8_t digest[32];
    if (mbedtls_sha256(public_key, 65U, digest, 0) != 0 ||
        memcmp(digest, record + 104U, 32U) != 0 ||
        mbedtls_sha256((const uint8_t *)profile, sizeof(profile) - 1U, digest, 0) != 0 ||
        memcmp(digest, record + 136U, 32U) != 0) {
        return false;
    }
    uint8_t signed_bytes[sizeof(domain) + COMPANION_COTA_DEPLOYMENT_BODY_BYTES];
    memcpy(signed_bytes, domain, sizeof(domain));
    memcpy(signed_bytes + sizeof(domain), record, COMPANION_COTA_DEPLOYMENT_BODY_BYTES);
    return mbedtls_sha256(signed_bytes, sizeof(signed_bytes), digest, 0) == 0 &&
           companion_cota_verify_es256(public_key, 65U, digest, sizeof(digest),
                                       record + COMPANION_COTA_DEPLOYMENT_BODY_BYTES, 64U);
}
