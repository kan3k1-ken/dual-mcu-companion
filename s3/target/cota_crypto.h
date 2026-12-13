#ifndef COMPANION_S3_COTA_CRYPTO_H
#define COMPANION_S3_COTA_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_COTA_HASH_BYTES 32U
#define COMPANION_COTA_PUBLIC_KEY_BYTES 65U
#define COMPANION_COTA_SIGNATURE_BYTES 64U
#define COMPANION_COTA_MAX_PACKAGE_BYTES (8192U + 832U * 1024U + 5U * 1024U * 1024U + 511U)

bool companion_cota_public_key_valid(const uint8_t *public_key, size_t public_key_bytes);

/* Trusted caller selects an uncompressed SEC1 P-256 public key; no key comes
 * from a package. Digest is SHA-256 of the exact COSE Sig_structure bytes.
 * Signature is raw r||s, low-S. This does not perform package admission. */
bool companion_cota_verify_es256(const uint8_t *public_key, size_t public_key_bytes,
                                 const uint8_t *digest, size_t digest_bytes,
                                 const uint8_t *signature, size_t signature_bytes);

/* Snapshot reader must deliver exactly requested bytes from one immutable
 * staged artifact; false means read failure. No network/Flash writes occur. */
typedef bool (*companion_cota_read_fn)(void *context, uint32_t offset, uint8_t *out, size_t bytes);
bool companion_cota_hash_region(companion_cota_read_fn read, void *context, uint32_t package_bytes,
                                uint32_t offset, uint32_t bytes,
                                uint8_t digest[COMPANION_COTA_HASH_BYTES]);

#endif
