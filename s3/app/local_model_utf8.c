#include "local_model_utf8.h"

#include <limits.h>
#include <string.h>

#include "bpe_tokenizer.h"

typedef enum {
    COMPANION_UTF8_CLASS_SPACE = 0,
    COMPANION_UTF8_CLASS_LETTER,
    COMPANION_UTF8_CLASS_NUMBER,
    COMPANION_UTF8_CLASS_PUNCTUATION,
    COMPANION_UTF8_CLASS_OTHER
} companion_utf8_class_t;

static bool is_continuation(uint8_t byte) { return byte >= 0x80U && byte <= 0xbfU; }

static bool decode_code_point(const uint8_t *bytes, size_t remaining, uint32_t *code_point,
                              size_t *width) {
    uint8_t first;
    uint32_t value;

    if (bytes == NULL || code_point == NULL || width == NULL || remaining == 0U) {
        return false;
    }
    first = bytes[0];
    if (first < 0x80U) {
        *code_point = first;
        *width = 1U;
        return first != 0U;
    }
    if (first >= 0xc2U && first <= 0xdfU) {
        if (remaining < 2U || !is_continuation(bytes[1])) {
            return false;
        }
        value = ((uint32_t)(first & 0x1fU) << 6U) | (uint32_t)(bytes[1] & 0x3fU);
        *code_point = value;
        *width = 2U;
        return true;
    }
    if (first >= 0xe0U && first <= 0xefU) {
        if (remaining < 3U || !is_continuation(bytes[2])) {
            return false;
        }
        if ((first == 0xe0U && (bytes[1] < 0xa0U || bytes[1] > 0xbfU)) ||
            (first == 0xedU && (bytes[1] < 0x80U || bytes[1] > 0x9fU)) ||
            (first != 0xe0U && first != 0xedU && !is_continuation(bytes[1]))) {
            return false;
        }
        value = ((uint32_t)(first & 0x0fU) << 12U) | ((uint32_t)(bytes[1] & 0x3fU) << 6U) |
                (uint32_t)(bytes[2] & 0x3fU);
        *code_point = value;
        *width = 3U;
        return value >= 0x800U && (value < 0xd800U || value > 0xdfffU);
    }
    if (first >= 0xf0U && first <= 0xf4U) {
        if (remaining < 4U || !is_continuation(bytes[2]) || !is_continuation(bytes[3])) {
            return false;
        }
        if ((first == 0xf0U && (bytes[1] < 0xa0U || bytes[1] > 0xbfU)) ||
            (first == 0xf4U && (bytes[1] < 0x80U || bytes[1] > 0x8fU)) ||
            (first != 0xf0U && first != 0xf4U && !is_continuation(bytes[1]))) {
            return false;
        }
        value = ((uint32_t)(first & 0x07U) << 18U) | ((uint32_t)(bytes[1] & 0x3fU) << 12U) |
                ((uint32_t)(bytes[2] & 0x3fU) << 6U) | (uint32_t)(bytes[3] & 0x3fU);
        *code_point = value;
        *width = 4U;
        return value <= 0x10ffffU;
    }
    return false;
}

bool companion_s3_local_model_utf8_validate(const char *text, size_t text_bytes) {
    size_t offset = 0U;

    if (text == NULL || text_bytes == 0U ||
        text_bytes > COMPANION_S3_LOCAL_MODEL_UTF8_MAX_INPUT_BYTES) {
        return false;
    }
    while (offset < text_bytes) {
        uint32_t code_point = 0U;
        size_t width = 0U;
        if (!decode_code_point((const uint8_t *)text + offset, text_bytes - offset, &code_point,
                               &width) ||
            width == 0U || width > text_bytes - offset) {
            return false;
        }
        offset += width;
    }
    return offset == text_bytes;
}

static bool ascii_letter(uint32_t code_point) {
    return (code_point >= (uint32_t)'A' && code_point <= (uint32_t)'Z') ||
           (code_point >= (uint32_t)'a' && code_point <= (uint32_t)'z');
}

static bool ascii_digit(uint32_t code_point) {
    return code_point >= (uint32_t)'0' && code_point <= (uint32_t)'9';
}

static bool ascii_space(uint32_t code_point) {
    return code_point == (uint32_t)' ' || code_point == (uint32_t)'\t' ||
           code_point == (uint32_t)'\n' || code_point == (uint32_t)'\r' ||
           code_point == (uint32_t)'\f' || code_point == (uint32_t)'\v' || code_point == 0x3000U;
}

static companion_utf8_class_t classify_code_point(uint32_t code_point) {
    if (ascii_space(code_point)) {
        return COMPANION_UTF8_CLASS_SPACE;
    }
    if (ascii_letter(code_point) || (code_point >= 0x00c0U && code_point <= 0x02afU) ||
        (code_point >= 0x0370U && code_point <= 0x052fU) ||
        (code_point >= 0x1100U && code_point <= 0x11ffU) ||
        (code_point >= 0x3040U && code_point <= 0x30ffU) ||
        (code_point >= 0x3400U && code_point <= 0x4dbfU) ||
        (code_point >= 0x4e00U && code_point <= 0x9fffU) ||
        (code_point >= 0xac00U && code_point <= 0xd7afU) ||
        (code_point >= 0xf900U && code_point <= 0xfaffU)) {
        return COMPANION_UTF8_CLASS_LETTER;
    }
    if (ascii_digit(code_point) || (code_point >= 0x0660U && code_point <= 0x0669U) ||
        (code_point >= 0x0966U && code_point <= 0x096fU) ||
        (code_point >= 0xff10U && code_point <= 0xff19U)) {
        return COMPANION_UTF8_CLASS_NUMBER;
    }
    if ((code_point >= 0x2000U && code_point <= 0x206fU) ||
        (code_point >= 0x3001U && code_point <= 0x303fU) ||
        (code_point >= 0xff01U && code_point <= 0xff65U) ||
        (code_point < 0x80U && !ascii_letter(code_point) && !ascii_digit(code_point) &&
         !ascii_space(code_point))) {
        return COMPANION_UTF8_CLASS_PUNCTUATION;
    }
    return COMPANION_UTF8_CLASS_OTHER;
}

static int encode_piece(const BpeTokenizer *tokenizer, const uint8_t *piece, size_t piece_bytes,
                        uint16_t *tokens, size_t token_capacity, size_t *written) {
    int count;
    size_t available;

    if (tokenizer == NULL || piece == NULL || tokens == NULL || written == NULL ||
        piece_bytes == 0U || piece_bytes > BTK_MAX_INPUT_BYTES || *written > token_capacity) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_INVALID_INPUT;
    }
    available = token_capacity - *written;
    if (available > (size_t)INT_MAX) {
        available = (size_t)INT_MAX;
    }
    if (available == 0U) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKEN_CAPACITY;
    }
    count = btk_encode_piece(tokenizer, piece, (int)piece_bytes, tokens + *written, (int)available);
    if (count == BTK_ERR_TOO_LONG || count == BTK_ERR_CAPACITY) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKEN_CAPACITY;
    }
    if (count < 0) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKENIZER;
    }
    if ((size_t)count > available) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKEN_CAPACITY;
    }
    *written += (size_t)count;
    return 0;
}

static int encode_ascii(const BpeTokenizer *tokenizer, const char *text, size_t text_bytes,
                        uint16_t *tokens, size_t token_capacity) {
    char copy[COMPANION_S3_LOCAL_MODEL_UTF8_MAX_INPUT_BYTES + 1U];
    int count;

    if (text_bytes > COMPANION_S3_LOCAL_MODEL_UTF8_MAX_INPUT_BYTES ||
        text_bytes > (size_t)INT_MAX || token_capacity > (size_t)INT_MAX) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOO_LONG;
    }
    (void)memcpy(copy, text, text_bytes);
    copy[text_bytes] = '\0';
    count = bpe_encode_ascii(tokenizer, copy, tokens, (int)token_capacity);
    if (count == BTK_ERR_TOO_LONG) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOO_LONG;
    }
    if (count == BTK_ERR_CAPACITY) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKEN_CAPACITY;
    }
    if (count < 0) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOKENIZER;
    }
    return count;
}

int companion_s3_local_model_utf8_encode(const void *tokenizer_reference, const char *text,
                                         size_t text_bytes, uint16_t *tokens,
                                         size_t token_capacity) {
    const BpeTokenizer *tokenizer = tokenizer_reference;
    size_t offset = 0U;
    size_t piece_start = 0U;
    size_t written = 0U;
    companion_utf8_class_t piece_class = COMPANION_UTF8_CLASS_OTHER;
    bool first = true;

    if (tokenizer == NULL || tokens == NULL || token_capacity == 0U ||
        !companion_s3_local_model_utf8_validate(text, text_bytes)) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_INVALID_INPUT;
    }
    if (text_bytes <= (size_t)INT_MAX) {
        bool ascii_only = true;
        for (size_t index = 0U; index < text_bytes; ++index) {
            if ((uint8_t)text[index] >= 0x80U) {
                ascii_only = false;
                break;
            }
        }
        if (ascii_only) {
            return encode_ascii(tokenizer, text, text_bytes, tokens, token_capacity);
        }
    }

    while (offset < text_bytes) {
        uint32_t code_point = 0U;
        size_t width = 0U;
        companion_utf8_class_t current_class;

        if (!decode_code_point((const uint8_t *)text + offset, text_bytes - offset, &code_point,
                               &width)) {
            return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_INVALID_ENCODING;
        }
        current_class = classify_code_point(code_point);
        if (first) {
            piece_class = current_class;
            first = false;
        } else if (current_class != piece_class) {
            int result = encode_piece(tokenizer, (const uint8_t *)text + piece_start,
                                      offset - piece_start, tokens, token_capacity, &written);
            if (result < 0) {
                return result;
            }
            piece_start = offset;
            piece_class = current_class;
        }
        offset += width;
    }

    if (first) {
        return COMPANION_S3_LOCAL_MODEL_UTF8_ERR_INVALID_INPUT;
    }
    {
        int result = encode_piece(tokenizer, (const uint8_t *)text + piece_start,
                                  offset - piece_start, tokens, token_capacity, &written);
        if (result < 0) {
            return result;
        }
    }
    return written > (size_t)INT_MAX ? COMPANION_S3_LOCAL_MODEL_UTF8_ERR_TOO_LONG : (int)written;
}
