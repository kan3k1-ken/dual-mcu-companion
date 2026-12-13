#include "administrator_pairing.h"

#include <string.h>

#define COMPANION_S3_ADMINISTRATOR_PAIRING_MIN_CODE (10000000U)
#define COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_RANGE (90000000U)

static void clear_bytes(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;

    if (bytes == NULL) {
        return;
    }
    for (size_t index = 0U; index < length; ++index) {
        bytes[index] = 0U;
    }
}

static void clear_grant(companion_s3_session_grant_t *grant) {
    if (grant != NULL) {
        *grant = (companion_s3_session_grant_t){
            .role = COMPANION_ROLE_UNKNOWN,
            .session_id = 0U,
            .started_ms = 0U,
            .temporary_photo_granted = false,
        };
    }
}

static void close_window(companion_s3_administrator_pairing_t *pairing) {
    if (pairing == NULL) {
        return;
    }
    clear_bytes(pairing->code, sizeof(pairing->code));
    pairing->started_ms = 0U;
    pairing->failed_attempts = 0U;
    pairing->active = false;
}

static bool window_current(const companion_s3_administrator_pairing_t *pairing, uint32_t now_ms) {
    return pairing != NULL && pairing->initialized && pairing->active &&
           (uint32_t)(now_ms - pairing->started_ms) < COMPANION_S3_ADMINISTRATOR_PAIRING_TTL_MS;
}

static void encode_code(uint32_t value,
                        char code[COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY]) {
    for (size_t index = COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_DIGITS; index > 0U; --index) {
        code[index - 1U] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    code[COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_DIGITS] = '\0';
}

bool companion_s3_administrator_pairing_init(
    companion_s3_administrator_pairing_t *pairing,
    const companion_s3_administrator_pairing_config_t *config) {
    if (pairing == NULL) {
        return false;
    }
    *pairing = (companion_s3_administrator_pairing_t){0};
    if (config == NULL || config->read_entropy == NULL || config->next_session_id == NULL) {
        return false;
    }
    pairing->config = *config;
    pairing->initialized = true;
    return true;
}

bool companion_s3_administrator_pairing_begin(companion_s3_administrator_pairing_t *pairing,
                                              uint32_t now_ms, char *code, size_t code_capacity,
                                              bool *generated) {
    uint32_t entropy = 0U;

    if (code != NULL && code_capacity > 0U) {
        code[0] = '\0';
    }
    if (generated != NULL) {
        *generated = false;
    }
    if (pairing == NULL || code == NULL || generated == NULL ||
        code_capacity < COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_CAPACITY || !pairing->initialized ||
        pairing->config.read_entropy == NULL) {
        return false;
    }
    if (pairing->active && !window_current(pairing, now_ms)) {
        close_window(pairing);
    }
    if (pairing->active) {
        if (pairing->failed_attempts >= COMPANION_S3_ADMINISTRATOR_PAIRING_MAX_FAILURES) {
            return false;
        }
        (void)memcpy(code, pairing->code, sizeof(pairing->code));
        return true;
    }
    for (uint32_t attempt = 0U; attempt < COMPANION_S3_ADMINISTRATOR_PAIRING_ENTROPY_ATTEMPTS;
         ++attempt) {
        entropy = pairing->config.read_entropy(pairing->config.context);
        if (entropy != 0U) {
            break;
        }
    }
    if (entropy == 0U) {
        return false;
    }
    encode_code(COMPANION_S3_ADMINISTRATOR_PAIRING_MIN_CODE +
                    (entropy % COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_RANGE),
                pairing->code);
    pairing->started_ms = now_ms;
    pairing->failed_attempts = 0U;
    pairing->active = true;
    (void)memcpy(code, pairing->code, sizeof(pairing->code));
    *generated = true;
    return true;
}

bool companion_s3_administrator_pairing_issue(companion_s3_administrator_pairing_t *pairing,
                                              const char *proof, size_t proof_length,
                                              uint32_t now_ms,
                                              companion_s3_session_grant_t *grant) {
    uint32_t session_id = 0U;
    uint8_t difference = proof_length == COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_DIGITS ? 0U : 1U;

    clear_grant(grant);
    if (pairing == NULL || proof == NULL || grant == NULL || !pairing->initialized ||
        pairing->config.next_session_id == NULL) {
        return false;
    }
    if (!window_current(pairing, now_ms)) {
        close_window(pairing);
        return false;
    }
    if (pairing->failed_attempts >= COMPANION_S3_ADMINISTRATOR_PAIRING_MAX_FAILURES) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_ADMINISTRATOR_PAIRING_CODE_DIGITS; ++index) {
        const uint8_t actual = index < proof_length ? (uint8_t)proof[index] : (uint8_t)0U;
        difference |= (uint8_t)(actual ^ (uint8_t)pairing->code[index]);
    }
    if (difference != 0U) {
        ++pairing->failed_attempts;
        return false;
    }
    if (!pairing->config.next_session_id(pairing->config.context, &session_id) ||
        session_id == 0U) {
        return false;
    }
    *grant = (companion_s3_session_grant_t){
        .role = COMPANION_ROLE_ADMINISTRATOR,
        .session_id = session_id,
        .started_ms = now_ms,
        .temporary_photo_granted = false,
    };
    close_window(pairing);
    return true;
}
