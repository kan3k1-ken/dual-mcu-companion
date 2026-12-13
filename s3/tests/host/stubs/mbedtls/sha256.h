#ifndef COMPANION_S3_HOST_MBEDTLS_SHA256_STUB_H
#define COMPANION_S3_HOST_MBEDTLS_SHA256_STUB_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t opaque[128];
} mbedtls_sha256_context;

void mbedtls_sha256_init(mbedtls_sha256_context *context);
void mbedtls_sha256_free(mbedtls_sha256_context *context);
int mbedtls_sha256_starts(mbedtls_sha256_context *context, int is224);
int mbedtls_sha256_update(mbedtls_sha256_context *context, const uint8_t *input, size_t length);
int mbedtls_sha256_finish(mbedtls_sha256_context *context, uint8_t output[32]);
int mbedtls_sha256(const uint8_t *input, size_t length, uint8_t output[32], int is224);

#endif
