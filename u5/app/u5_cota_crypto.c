#include "u5_cota_crypto.h"

#include <string.h>

#include <tinycrypt/ecc.h>
#include <tinycrypt/ecc_dsa.h>
#include <tinycrypt/ecc_platform_specific.h>
#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

/*
 * TinyCrypt's ECC translation unit exposes a default RNG symbol even when the
 * caller only verifies signatures. Signing is intentionally unavailable in
 * this target-side admission module; the real STM32 RNG binding belongs to a
 * later provisioning task. Keeping the symbol fail-closed avoids accidentally
 * allowing a caller to use this verifier as a signer.
 */
int default_CSPRNG(uint8_t *dest, unsigned int size) {
    (void)dest;
    (void)size;
    return 0;
}

static const uint8_t p256_order[32] = {0xffU, 0xffU, 0xffU, 0xffU, 0x00U, 0x00U, 0x00U, 0x00U,
                                       0xffU, 0xffU, 0xffU, 0xffU, 0xffU, 0xffU, 0xffU, 0xffU,
                                       0xbcU, 0xe6U, 0xfaU, 0xadU, 0xa7U, 0x17U, 0x9eU, 0x84U,
                                       0xf3U, 0xb9U, 0xcaU, 0xc2U, 0xfcU, 0x63U, 0x25U, 0x51U};

static const uint8_t p256_half_order[32] = {0x7fU, 0xffU, 0xffU, 0xffU, 0x80U, 0x00U, 0x00U, 0x00U,
                                            0x7fU, 0xffU, 0xffU, 0xffU, 0xffU, 0xffU, 0xffU, 0xffU,
                                            0xdeU, 0x73U, 0x7dU, 0x56U, 0xd3U, 0x8bU, 0xcfU, 0x42U,
                                            0x79U, 0xdcU, 0xe5U, 0x61U, 0x7eU, 0x31U, 0x92U, 0xa8U};

static int compare_be(const uint8_t *left, const uint8_t *right, size_t bytes) {
    int result = 0;
    for (size_t i = 0U; i < bytes; ++i) {
        if (result == 0 && left[i] < right[i]) {
            result = -1;
        } else if (result == 0 && left[i] > right[i]) {
            result = 1;
        }
    }
    return result;
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < length; ++i) {
        value |= bytes[i];
    }
    return value != 0U;
}

bool companion_u5_cota_public_key_valid(const uint8_t *public_key, size_t public_key_bytes) {
    if (public_key == NULL || public_key_bytes != COMPANION_U5_COTA_PUBLIC_KEY_BYTES ||
        public_key[0] != 0x04U) {
        return false;
    }

    uECC_Curve curve = uECC_secp256r1();
    uECC_word_t point[NUM_ECC_WORDS * 2U] = {0U};
    uECC_vli_bytesToNative(point, public_key + 1U, NUM_ECC_BYTES);
    uECC_vli_bytesToNative(point + NUM_ECC_WORDS, public_key + 1U + NUM_ECC_BYTES, NUM_ECC_BYTES);
    return curve != NULL && uECC_valid_point(point, curve) == 0;
}

bool companion_u5_cota_verify_es256(const uint8_t *public_key, size_t public_key_bytes,
                                    const uint8_t *digest, size_t digest_bytes,
                                    const uint8_t *signature, size_t signature_bytes) {
    if (digest == NULL || signature == NULL || digest_bytes != COMPANION_U5_COTA_HASH_BYTES ||
        signature_bytes != COMPANION_U5_COTA_SIGNATURE_BYTES ||
        !companion_u5_cota_public_key_valid(public_key, public_key_bytes)) {
        return false;
    }

    const uint8_t *r = signature;
    const uint8_t *s = signature + 32U;
    if (!nonzero(r, 32U) || !nonzero(s, 32U) || compare_be(r, p256_order, 32U) >= 0 ||
        compare_be(s, p256_order, 32U) >= 0 || compare_be(s, p256_half_order, 32U) > 0) {
        return false;
    }

    return uECC_verify(public_key + 1U, digest, (unsigned)digest_bytes, signature,
                       uECC_secp256r1()) == 1;
}

bool companion_u5_cota_hash_region(companion_u5_cota_read_fn read, void *context,
                                   uint32_t package_bytes, uint32_t offset, uint32_t bytes,
                                   uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]) {
    if (read == NULL || digest == NULL || package_bytes == 0U ||
        package_bytes > COMPANION_U5_COTA_MAX_PACKAGE_BYTES || bytes == 0U ||
        offset > package_bytes || bytes > package_bytes - offset) {
        return false;
    }

    struct tc_sha256_state_struct state;
    uint8_t computed[COMPANION_U5_COTA_HASH_BYTES];
    uint8_t buffer[512];
    uint32_t consumed = 0U;
    bool ok = tc_sha256_init(&state) == TC_CRYPTO_SUCCESS;
    while (ok && consumed < bytes) {
        uint32_t remaining = bytes - consumed;
        size_t count = remaining < sizeof(buffer) ? (size_t)remaining : sizeof(buffer);
        ok = consumed <= UINT32_MAX - offset && read(context, offset + consumed, buffer, count) &&
             tc_sha256_update(&state, buffer, count) == TC_CRYPTO_SUCCESS;
        if (ok) {
            consumed += (uint32_t)count;
        }
    }
    ok = ok && tc_sha256_final(computed, &state) == TC_CRYPTO_SUCCESS;
    if (ok) {
        memcpy(digest, computed, sizeof(computed));
    }
    return ok;
}
