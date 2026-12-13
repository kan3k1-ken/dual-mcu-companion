#include "s3_u5_uart_multiplexer.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void add_discarded_bytes(companion_s3_u5_uart_multiplexer_t *multiplexer, size_t count) {
    if (count > UINT32_MAX - multiplexer->discarded_byte_count) {
        multiplexer->discarded_byte_count = UINT32_MAX;
    } else {
        multiplexer->discarded_byte_count += (uint32_t)count;
    }
}

static void increment_saturated(uint32_t *count) {
    if (*count != UINT32_MAX) {
        (*count)++;
    }
}

static void remove_prefix(companion_s3_u5_uart_multiplexer_t *multiplexer, size_t count) {
    size_t index;

    if (count >= multiplexer->bytes_length) {
        memset(multiplexer->bytes, 0, multiplexer->bytes_length);
        multiplexer->bytes_length = 0U;
        return;
    }
    for (index = count; index < multiplexer->bytes_length; ++index) {
        multiplexer->bytes[index - count] = multiplexer->bytes[index];
    }
    memset(multiplexer->bytes + multiplexer->bytes_length - count, 0, count);
    multiplexer->bytes_length -= count;
}

static void discard_prefix(companion_s3_u5_uart_multiplexer_t *multiplexer, size_t count) {
    const size_t discarded = count >= multiplexer->bytes_length ? multiplexer->bytes_length : count;

    add_discarded_bytes(multiplexer, discarded);
    remove_prefix(multiplexer, count);
}

static bool retain_sync_prefix(companion_s3_u5_uart_multiplexer_t *multiplexer) {
    size_t index;

    for (index = 0U; index + 1U < multiplexer->bytes_length; ++index) {
        if (multiplexer->bytes[index] == COMPANION_UART_SYNC_0 &&
            multiplexer->bytes[index + 1U] == COMPANION_UART_SYNC_1) {
            discard_prefix(multiplexer, index);
            return true;
        }
    }
    if (multiplexer->bytes_length > 0U &&
        multiplexer->bytes[multiplexer->bytes_length - 1U] == COMPANION_UART_SYNC_0) {
        add_discarded_bytes(multiplexer, multiplexer->bytes_length - 1U);
        multiplexer->bytes[0] = COMPANION_UART_SYNC_0;
        multiplexer->bytes_length = 1U;
    } else {
        add_discarded_bytes(multiplexer, multiplexer->bytes_length);
        multiplexer->bytes_length = 0U;
    }
    return false;
}

static size_t frame_size_for(uint8_t type) {
    if (type == (uint8_t)COMPANION_UART_FRAME_PIN_VERIFY) {
        return COMPANION_UART_PIN_VERIFY_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_OWNER_RESULT) {
        return COMPANION_UART_OWNER_RESULT_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_DECISION) {
        return COMPANION_UART_DECISION_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_AFFECT_CONTEXT) {
        return COMPANION_UART_AFFECT_CONTEXT_FRAME_SIZE;
    }
    if (type == (uint8_t)COMPANION_UART_FRAME_U5_TELEMETRY) {
        return COMPANION_UART_U5_TELEMETRY_FRAME_SIZE;
    }
    return 0U;
}

static uint32_t read32(const uint8_t *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8U | (uint32_t)data[2] << 16U |
           (uint32_t)data[3] << 24U;
}

static uint32_t crc32(const uint8_t *data, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}

static bool v2_envelope_valid(const uint8_t *wire, size_t size) {
    if (wire == NULL || size < 52U || wire[0] != 0xc3U || wire[1] != 0x3cU || wire[2] != 2U ||
        wire[3] != 6U || wire[4] <= COMPANION_S3_COTA_OP_HELLO ||
        wire[4] >= COMPANION_S3_COTA_OP_PAIR_AUTH ||
        (wire[5] != 0U && wire[5] != 1U && wire[5] != 3U) || read32(wire + 28U) == 0U)
        return false;
    const size_t payload = (size_t)wire[6] | (size_t)wire[7] << 8U;
    const size_t body = COMPANION_S3_COTA_HEADER_BYTES + payload;
    if (payload > COMPANION_S3_COTA_PAYLOAD_BYTES || size != body + 20U ||
        read32(wire + body + 16U) != crc32(wire, body + 16U))
        return false;
    uint8_t session = 0U;
    for (size_t i = 0U; i < COMPANION_S3_COTA_SESSION_BYTES; ++i)
        session |= wire[12U + i];
    return session != 0U;
}

static void consume_available(companion_s3_u5_uart_multiplexer_t *multiplexer) {
    while (multiplexer->bytes_length >= 2U) {
        size_t frame_size;
        uint8_t type;

        if (multiplexer->cota_present) {
            return;
        }
        if (!retain_sync_prefix(multiplexer) || multiplexer->bytes_length < 4U) {
            return;
        }
        type = multiplexer->bytes[3];
        if (type == 6U) {
            size_t payload_length;

            if (multiplexer->bytes_length < 8U) {
                return;
            }
            payload_length = (size_t)multiplexer->bytes[6] | ((size_t)multiplexer->bytes[7] << 8U);
            const uint8_t version = multiplexer->bytes[2];
            if (payload_length > COMPANION_S3_COTA_PAYLOAD_BYTES ||
                (version != 1U && version != 2U)) {
                if (multiplexer->invalid_frame_count != UINT32_MAX) {
                    multiplexer->invalid_frame_count++;
                }
                discard_prefix(multiplexer, 1U);
                continue;
            }
            frame_size =
                COMPANION_S3_COTA_HEADER_BYTES + payload_length + (version == 1U ? 4U : 20U);
        } else {
            frame_size = frame_size_for(type);
        }
        if (frame_size == 0U) {
            if (multiplexer->unknown_type_count != UINT32_MAX) {
                multiplexer->unknown_type_count++;
            }
            discard_prefix(multiplexer, 1U);
            continue;
        }
        if (multiplexer->bytes_length < frame_size) {
            return;
        }
        if (type == 6U) {
            companion_s3_cota_frame_t decoded = {0};

            const bool valid_frame =
                multiplexer->bytes[2] == 1U
                    ? companion_s3_cota_decode(multiplexer->bytes, frame_size, &decoded)
                    : v2_envelope_valid(multiplexer->bytes, frame_size);
            if (!valid_frame) {
                if (multiplexer->invalid_frame_count != UINT32_MAX) {
                    multiplexer->invalid_frame_count++;
                }
                discard_prefix(multiplexer, 1U);
                continue;
            }
            for (size_t index = 0U; index < frame_size; ++index) {
                multiplexer->cota_frame[index] = multiplexer->bytes[index];
            }
            multiplexer->cota_frame_length = frame_size;
            multiplexer->cota_present = true;
            increment_saturated(&multiplexer->accepted_frame_count);
            increment_saturated(&multiplexer->accepted_cota_frame_count);
            remove_prefix(multiplexer, frame_size);
            continue;
        }
        if (type == (uint8_t)COMPANION_UART_FRAME_PIN_VERIFY) {
            if (multiplexer->pin_verify_present) {
                return;
            }
            if (companion_uart_decode_pin_verify(multiplexer->bytes, frame_size,
                                                 &multiplexer->pin_verify) == COMPANION_UART_OK) {
                multiplexer->pin_verify_present = true;
                increment_saturated(&multiplexer->accepted_frame_count);
                remove_prefix(multiplexer, frame_size);
            } else {
                increment_saturated(&multiplexer->invalid_frame_count);
                discard_prefix(multiplexer, 1U);
            }
            continue;
        }
        if (type == (uint8_t)COMPANION_UART_FRAME_OWNER_RESULT) {
            companion_uart_owner_result_frame_t decoded = {0};
            if (multiplexer->owner_result_present) {
                return;
            }
            if (companion_uart_decode_owner_result(multiplexer->bytes, frame_size, &decoded) ==
                COMPANION_UART_OK) {
                multiplexer->owner_result = decoded;
                multiplexer->owner_result_present = true;
                increment_saturated(&multiplexer->accepted_frame_count);
                remove_prefix(multiplexer, frame_size);
            } else {
                increment_saturated(&multiplexer->invalid_frame_count);
                discard_prefix(multiplexer, 1U);
            }
            continue;
        }
        if (type == (uint8_t)COMPANION_UART_FRAME_DECISION) {
            companion_uart_decision_frame_t decoded = {0};

            if (multiplexer->decision_present) {
                return;
            }
            if (companion_uart_decode_decision(multiplexer->bytes, frame_size, &decoded) ==
                COMPANION_UART_OK) {
                multiplexer->decision = decoded;
                multiplexer->decision_present = true;
                increment_saturated(&multiplexer->accepted_frame_count);
                remove_prefix(multiplexer, frame_size);
            } else {
                if (multiplexer->invalid_frame_count != UINT32_MAX) {
                    multiplexer->invalid_frame_count++;
                }
                discard_prefix(multiplexer, 1U);
            }
            continue;
        }
        if (type == (uint8_t)COMPANION_UART_FRAME_U5_TELEMETRY) {
            companion_uart_u5_telemetry_frame_t decoded = {0};

            if (multiplexer->telemetry_present) {
                return;
            }
            if (companion_uart_decode_u5_telemetry(multiplexer->bytes, frame_size, &decoded) ==
                COMPANION_UART_OK) {
                multiplexer->telemetry = decoded;
                multiplexer->telemetry_present = true;
                increment_saturated(&multiplexer->accepted_frame_count);
                remove_prefix(multiplexer, frame_size);
            } else {
                if (multiplexer->invalid_frame_count != UINT32_MAX) {
                    multiplexer->invalid_frame_count++;
                }
                discard_prefix(multiplexer, 1U);
            }
            continue;
        }
        {
            companion_uart_affect_context_frame_t decoded = {0};

            if (multiplexer->affect_context_present) {
                return;
            }
            if (companion_uart_decode_affect_context(multiplexer->bytes, frame_size, &decoded) ==
                COMPANION_UART_OK) {
                multiplexer->affect_context = decoded;
                multiplexer->affect_context_present = true;
                increment_saturated(&multiplexer->accepted_frame_count);
                remove_prefix(multiplexer, frame_size);
            } else {
                if (multiplexer->invalid_frame_count != UINT32_MAX) {
                    multiplexer->invalid_frame_count++;
                }
                discard_prefix(multiplexer, 1U);
            }
        }
    }
}

void companion_s3_u5_uart_multiplexer_init(companion_s3_u5_uart_multiplexer_t *multiplexer) {
    if (multiplexer != NULL) {
        *multiplexer = (companion_s3_u5_uart_multiplexer_t){0};
    }
}

bool companion_s3_u5_uart_multiplexer_push(companion_s3_u5_uart_multiplexer_t *multiplexer,
                                           const uint8_t *bytes, size_t bytes_length) {
    size_t index;

    if (multiplexer == NULL || (bytes == NULL && bytes_length != 0U) ||
        bytes_length > sizeof(multiplexer->bytes) - multiplexer->bytes_length) {
        return false;
    }
    for (index = 0U; index < bytes_length; ++index) {
        multiplexer->bytes[multiplexer->bytes_length + index] = bytes[index];
    }
    multiplexer->bytes_length += bytes_length;
    consume_available(multiplexer);
    return true;
}

bool companion_s3_u5_uart_multiplexer_take_decision(companion_s3_u5_uart_multiplexer_t *multiplexer,
                                                    companion_uart_decision_frame_t *decision) {
    if (multiplexer == NULL || decision == NULL || !multiplexer->decision_present) {
        return false;
    }
    *decision = multiplexer->decision;
    multiplexer->decision_present = false;
    consume_available(multiplexer);
    return true;
}

bool companion_s3_u5_uart_multiplexer_take_affect(
    companion_s3_u5_uart_multiplexer_t *multiplexer,
    companion_uart_affect_context_frame_t *affect_context) {
    if (multiplexer == NULL || affect_context == NULL || !multiplexer->affect_context_present) {
        return false;
    }
    *affect_context = multiplexer->affect_context;
    multiplexer->affect_context_present = false;
    consume_available(multiplexer);
    return true;
}

bool companion_s3_u5_uart_multiplexer_take_telemetry(
    companion_s3_u5_uart_multiplexer_t *multiplexer,
    companion_uart_u5_telemetry_frame_t *telemetry) {
    if (multiplexer == NULL || telemetry == NULL || !multiplexer->telemetry_present) {
        return false;
    }
    *telemetry = multiplexer->telemetry;
    multiplexer->telemetry_present = false;
    consume_available(multiplexer);
    return true;
}

bool companion_s3_u5_uart_multiplexer_take_cota(companion_s3_u5_uart_multiplexer_t *multiplexer,
                                                uint8_t *wire, size_t capacity,
                                                size_t *frame_length) {
    size_t copied_length;

    if (multiplexer == NULL || wire == NULL || frame_length == NULL || !multiplexer->cota_present ||
        capacity < multiplexer->cota_frame_length) {
        return false;
    }
    copied_length = multiplexer->cota_frame_length;
    for (size_t index = 0U; index < copied_length; ++index) {
        wire[index] = multiplexer->cota_frame[index];
    }
    *frame_length = copied_length;
    multiplexer->cota_frame_length = 0U;
    multiplexer->cota_present = false;
    consume_available(multiplexer);
    return true;
}

bool companion_s3_u5_uart_multiplexer_reconcile_cota(
    companion_s3_u5_uart_multiplexer_t *multiplexer) {
    if (multiplexer == NULL) {
        return false;
    }
    if (multiplexer->cota_present) {
        add_discarded_bytes(multiplexer, multiplexer->cota_frame_length);
        multiplexer->cota_frame_length = 0U;
        multiplexer->cota_present = false;
        consume_available(multiplexer);
        if (multiplexer->cota_present) {
            return false; /* Reconcile at most one queued COTA frame per poll. */
        }
    }
    if (multiplexer->bytes_length >= 4U) {
        const uint8_t type = multiplexer->bytes[3];
        const bool waiting_for_legacy_slot =
            (type == COMPANION_UART_FRAME_DECISION && multiplexer->decision_present) ||
            (type == COMPANION_UART_FRAME_AFFECT_CONTEXT && multiplexer->affect_context_present) ||
            (type == COMPANION_UART_FRAME_U5_TELEMETRY && multiplexer->telemetry_present) ||
            (type == COMPANION_UART_FRAME_OWNER_RESULT && multiplexer->owner_result_present) ||
            (type == COMPANION_UART_FRAME_PIN_VERIFY && multiplexer->pin_verify_present);
        if (waiting_for_legacy_slot && multiplexer->bytes_length >= frame_size_for(type)) {
            return false;
        }
    }
    /* The parser stopped on an incomplete frame. Its prefix now belongs to
     * the old stream and cannot be combined with the next handshake. */
    discard_prefix(multiplexer, multiplexer->bytes_length);
    return true;
}

bool companion_s3_u5_uart_multiplexer_take_owner_result(
    companion_s3_u5_uart_multiplexer_t *multiplexer, companion_uart_owner_result_frame_t *result) {
    if (multiplexer == NULL || result == NULL || !multiplexer->owner_result_present) {
        return false;
    }
    *result = multiplexer->owner_result;
    multiplexer->owner_result_present = false;
    consume_available(multiplexer);
    return true;
}

bool companion_s3_u5_uart_multiplexer_take_pin_verify(
    companion_s3_u5_uart_multiplexer_t *multiplexer, companion_uart_pin_verify_frame_t *request) {
    if (multiplexer == NULL || request == NULL || !multiplexer->pin_verify_present) {
        return false;
    }
    *request = multiplexer->pin_verify;
    memset(&multiplexer->pin_verify, 0, sizeof(multiplexer->pin_verify));
    multiplexer->pin_verify_present = false;
    consume_available(multiplexer);
    return true;
}
