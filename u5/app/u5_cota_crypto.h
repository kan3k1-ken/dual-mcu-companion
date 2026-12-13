#ifndef COMPANION_U5_COTA_CRYPTO_H
#define COMPANION_U5_COTA_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_COTA_HASH_BYTES 32U
#define COMPANION_U5_COTA_PUBLIC_KEY_BYTES 65U
#define COMPANION_U5_COTA_SIGNATURE_BYTES 64U
#define COMPANION_U5_COTA_MAX_PACKAGE_BYTES                                                        \
    (8192UL + (832UL * 1024UL) + (5UL * 1024UL * 1024UL) + 511UL)

/* The key is an uncompressed SEC1 P-256 point: 0x04 || X || Y. */
bool companion_u5_cota_public_key_valid(const uint8_t *public_key, size_t public_key_bytes);

/* Verify a SHA-256 digest and raw r || s signature using the trusted P-256 key. */
bool companion_u5_cota_verify_es256(const uint8_t *public_key, size_t public_key_bytes,
                                    const uint8_t *digest, size_t digest_bytes,
                                    const uint8_t *signature, size_t signature_bytes);

/* Read exactly one immutable package snapshot. The callback must not write state. */
typedef bool (*companion_u5_cota_read_fn)(void *context, uint32_t offset, uint8_t *out,
                                          size_t bytes);

bool companion_u5_cota_hash_region(companion_u5_cota_read_fn read, void *context,
                                   uint32_t package_bytes, uint32_t offset, uint32_t bytes,
                                   uint8_t digest[COMPANION_U5_COTA_HASH_BYTES]);

#endif
