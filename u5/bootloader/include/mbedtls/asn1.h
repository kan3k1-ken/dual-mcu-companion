#ifndef COMPANION_U5_MBEDTLS_ASN1_H
#define COMPANION_U5_MBEDTLS_ASN1_H

#include <stddef.h>
#include <stdint.h>

#define MBEDTLS_ASN1_INTEGER 0x02
#define MBEDTLS_ASN1_BIT_STRING 0x03
#define MBEDTLS_ASN1_OID 0x06
#define MBEDTLS_ASN1_SEQUENCE 0x10
#define MBEDTLS_ASN1_CONSTRUCTED 0x20

typedef struct {
    int tag;
    size_t len;
    uint8_t *p;
} mbedtls_asn1_buf;

int mbedtls_asn1_get_tag(uint8_t **cursor, const uint8_t *end, size_t *len, int tag);
int mbedtls_asn1_get_alg(uint8_t **cursor, const uint8_t *end,
                         mbedtls_asn1_buf *algorithm, mbedtls_asn1_buf *parameters);
int mbedtls_asn1_get_bitstring_null(uint8_t **cursor, const uint8_t *end, size_t *len);

#endif
