#include "mbedtls/asn1.h"

static int read_length(uint8_t **cursor, const uint8_t *end, size_t *len) {
    uint8_t first;
    size_t value = 0;
    size_t bytes;

    if (*cursor >= end) {
        return -1;
    }
    first = *(*cursor)++;
    if ((first & 0x80u) == 0u) {
        *len = first;
        return ((size_t)(end - *cursor) >= *len) ? 0 : -1;
    }
    bytes = first & 0x7fu;
    if (bytes == 0u || bytes > sizeof(size_t) || (size_t)(end - *cursor) < bytes) {
        return -1;
    }
    while (bytes-- > 0u) {
        value = (value << 8) | *(*cursor)++;
    }
    if ((size_t)(end - *cursor) < value) {
        return -1;
    }
    *len = value;
    return 0;
}

int mbedtls_asn1_get_tag(uint8_t **cursor, const uint8_t *end, size_t *len, int tag) {
    if (cursor == NULL || *cursor == NULL || len == NULL || *cursor >= end || **cursor != tag) {
        return -1;
    }
    (*cursor)++;
    return read_length(cursor, end, len);
}

static int read_element(uint8_t **cursor, const uint8_t *end, mbedtls_asn1_buf *value) {
    if (*cursor >= end) {
        return -1;
    }
    value->tag = *(*cursor)++;
    if (read_length(cursor, end, &value->len) != 0) {
        return -1;
    }
    value->p = *cursor;
    *cursor += value->len;
    return 0;
}

int mbedtls_asn1_get_alg(uint8_t **cursor, const uint8_t *end,
                         mbedtls_asn1_buf *algorithm, mbedtls_asn1_buf *parameters) {
    size_t sequence_len;
    const uint8_t *sequence_end;

    if (mbedtls_asn1_get_tag(cursor, end, &sequence_len,
                             MBEDTLS_ASN1_CONSTRUCTED | MBEDTLS_ASN1_SEQUENCE) != 0) {
        return -1;
    }
    sequence_end = *cursor + sequence_len;
    if (sequence_end > end || read_element(cursor, sequence_end, algorithm) != 0 ||
        read_element(cursor, sequence_end, parameters) != 0 || *cursor != sequence_end ||
        algorithm->tag != MBEDTLS_ASN1_OID || parameters->tag != MBEDTLS_ASN1_OID) {
        return -1;
    }
    return 0;
}

int mbedtls_asn1_get_bitstring_null(uint8_t **cursor, const uint8_t *end, size_t *len) {
    if (mbedtls_asn1_get_tag(cursor, end, len, MBEDTLS_ASN1_BIT_STRING) != 0 ||
        *len == 0u || **cursor != 0u) {
        return -1;
    }
    (*cursor)++;
    (*len)--;
    return 0;
}
