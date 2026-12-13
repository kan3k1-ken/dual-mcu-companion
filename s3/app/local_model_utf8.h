#ifndef COMPANION_S3_LOCAL_MODEL_UTF8_H
#define COMPANION_S3_LOCAL_MODEL_UTF8_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_LOCAL_MODEL_UTF8_MAX_INPUT_BYTES (512U)

#define COMPANION_S3_LOCAL_MODEL_UTF8_ERR_INVALID_INPUT (-1)
#define COMPANION_S3_LOCAL_MODEL_UTF8_ERR_INVALID_ENCODING (-2)
#define COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOO_LONG (-3)
#define COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKEN_CAPACITY (-4)
#define COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKENIZER (-5)

/* Validates one bounded, non-empty UTF-8 prompt. The byte span is explicit and
 * does not need to be NUL-terminated. Embedded NUL, overlong encodings,
 * surrogate code points, truncated sequences and code points above U+10FFFF
 * are rejected. Call context: service task or host-test; never an ISR. */
bool companion_s3_local_model_utf8_validate(const char *text, size_t text_bytes);

/* Encodes a validated prompt with the pinned BTK1 byte table and merge table.
 * ASCII input is copied into a bounded NUL-terminated buffer and continues
 * through bpe_encode_ascii. Non-ASCII input is segmented on conservative
 * Unicode letter/number/space/punctuation classes and each segment is passed
 * to btk_encode_piece. No second merge table or dynamic allocation is used.
 * Returns the number of token ids or one of the negative error constants. */
int companion_s3_local_model_utf8_encode(const void *tokenizer, const char *text, size_t text_bytes,
                                         uint16_t *tokens, size_t token_capacity);

#endif
