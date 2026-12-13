#ifndef COMPANION_PROFILE_NAME_H
#define COMPANION_PROFILE_NAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Profile names use canonical UTF-8 without embedded NUL bytes. */
static inline bool companion_profile_name_utf8_valid(const uint8_t *bytes, size_t length) {
    size_t index = 0U;

    if (bytes == NULL || length == 0U) {
        return false;
    }
    while (index < length) {
        const uint8_t lead = bytes[index++];
        uint32_t codepoint;
        uint32_t minimum;
        size_t continuation_count;

        if (lead >= 1U && lead <= 0x7FU) {
            continue;
        }
        if (lead >= 0xC2U && lead <= 0xDFU) {
            codepoint = lead & 0x1FU;
            minimum = 0x80U;
            continuation_count = 1U;
        } else if (lead >= 0xE0U && lead <= 0xEFU) {
            codepoint = lead & 0x0FU;
            minimum = 0x800U;
            continuation_count = 2U;
        } else if (lead >= 0xF0U && lead <= 0xF4U) {
            codepoint = lead & 0x07U;
            minimum = 0x10000U;
            continuation_count = 3U;
        } else {
            return false;
        }
        if (length - index < continuation_count) {
            return false;
        }
        for (size_t count = 0U; count < continuation_count; ++count) {
            const uint8_t next = bytes[index++];
            if (next < 0x80U || next > 0xBFU) {
                return false;
            }
            codepoint = (codepoint << 6U) | (next & 0x3FU);
        }
        if (codepoint < minimum || codepoint > 0x10FFFFU ||
            (codepoint >= 0xD800U && codepoint <= 0xDFFFU)) {
            return false;
        }
    }
    return true;
}

#endif
