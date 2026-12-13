#include "cota_crypto.h"

#include "mbedtls/bignum.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"
#include <string.h>

bool companion_cota_public_key_valid(const uint8_t *public_key, size_t public_key_bytes) {
    if (public_key == NULL || public_key_bytes != COMPANION_COTA_PUBLIC_KEY_BYTES ||
        public_key[0] != 4U) {
        return false;
    }
    mbedtls_ecp_group group;
    mbedtls_ecp_point point;
    mbedtls_ecp_group_init(&group);
    mbedtls_ecp_point_init(&point);
    const bool ok =
        mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_ecp_point_read_binary(&group, &point, public_key, public_key_bytes) == 0 &&
        mbedtls_ecp_check_pubkey(&group, &point) == 0;
    mbedtls_ecp_point_free(&point);
    mbedtls_ecp_group_free(&group);
    return ok;
}

bool companion_cota_verify_es256(const uint8_t *public_key, size_t public_key_bytes,
                                 const uint8_t *digest, size_t digest_bytes,
                                 const uint8_t *signature, size_t signature_bytes) {
    if (public_key == NULL || digest == NULL || signature == NULL ||
        public_key_bytes != COMPANION_COTA_PUBLIC_KEY_BYTES || public_key[0] != 4U ||
        digest_bytes != COMPANION_COTA_HASH_BYTES ||
        signature_bytes != COMPANION_COTA_SIGNATURE_BYTES) {
        return false;
    }
    mbedtls_ecp_group group;
    mbedtls_ecp_point point;
    mbedtls_mpi r, s, half_order;
    mbedtls_ecp_group_init(&group);
    mbedtls_ecp_point_init(&point);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);
    mbedtls_mpi_init(&half_order);
    // Public group N is the P-256 order from mbedTLS, not a caller-supplied curve.
    const bool ok =
        mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_ecp_point_read_binary(&group, &point, public_key, public_key_bytes) == 0 &&
        mbedtls_ecp_check_pubkey(&group, &point) == 0 &&
        mbedtls_mpi_read_binary(&r, signature, 32U) == 0 &&
        mbedtls_mpi_read_binary(&s, signature + 32U, 32U) == 0 &&
        mbedtls_mpi_copy(&half_order, &group.N) == 0 && mbedtls_mpi_shift_r(&half_order, 1U) == 0 &&
        mbedtls_mpi_cmp_int(&r, 0) > 0 && mbedtls_mpi_cmp_mpi(&r, &group.N) < 0 &&
        mbedtls_mpi_cmp_int(&s, 0) > 0 && mbedtls_mpi_cmp_mpi(&s, &half_order) <= 0 &&
        mbedtls_ecdsa_verify(&group, digest, digest_bytes, &point, &r, &s) == 0;
    mbedtls_mpi_free(&half_order);
    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&point);
    mbedtls_ecp_group_free(&group);
    return ok;
}

bool companion_cota_hash_region(companion_cota_read_fn read, void *context, uint32_t package_bytes,
                                uint32_t offset, uint32_t bytes,
                                uint8_t digest[COMPANION_COTA_HASH_BYTES]) {
    if (read == NULL || digest == NULL || package_bytes == 0U ||
        package_bytes > COMPANION_COTA_MAX_PACKAGE_BYTES || bytes == 0U || offset > package_bytes ||
        bytes > package_bytes - offset) {
        return false;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    uint8_t buffer[512], computed[COMPANION_COTA_HASH_BYTES];
    bool ok = mbedtls_sha256_starts(&sha, 0) == 0;
    uint32_t consumed = 0U;
    while (ok && consumed < bytes) {
        const uint32_t left = bytes - consumed;
        const size_t count = left < sizeof(buffer) ? left : sizeof(buffer);
        ok = read(context, offset + consumed, buffer, count) &&
             mbedtls_sha256_update(&sha, buffer, count) == 0;
        consumed += (uint32_t)count;
    }
    ok = ok && mbedtls_sha256_finish(&sha, computed) == 0;
    mbedtls_sha256_free(&sha);
    if (ok) {
        memcpy(digest, computed, sizeof(computed));
    }
    return ok;
}
