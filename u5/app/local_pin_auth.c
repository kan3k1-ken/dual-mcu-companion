#include "local_pin_auth.h"

#include <string.h>

static void wipe(void *bytes, size_t length) {
    volatile uint8_t *cursor = bytes;
    while (length-- != 0U) {
        *cursor++ = 0U;
    }
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t combined = 0U;
    for (size_t index = 0U; index < length; ++index) {
        combined |= bytes[index];
    }
    return combined != 0U;
}

static const companion_u5_profile_record_t *
administrator(const companion_u5_profile_emotion_service_t *profiles) {
    if (profiles == NULL || !profiles->profile_state_available) {
        return NULL;
    }
    const companion_u5_profile_record_t *record =
        &profiles->profiles[COMPANION_U5_PROFILE_ADMINISTRATOR_SLOT];
    return record->occupied && record->enabled && record->role == COMPANION_ROLE_ADMINISTRATOR &&
                   nonzero(record->identity_key, sizeof(record->identity_key))
               ? record
               : NULL;
}

static void finish(companion_u5_local_pin_auth_t *auth, companion_uart_pin_status_t status) {
    wipe(auth->request.pin, sizeof(auth->request.pin));
    auth->pending = false;
    auth->authenticated = status == COMPANION_UART_PIN_ACCEPTED;
    auth->status = status;
}

void companion_u5_local_pin_auth_cancel(companion_u5_local_pin_auth_t *auth) {
    if (auth != NULL) {
        wipe(auth, sizeof(*auth));
        auth->status = COMPANION_UART_PIN_UNAVAILABLE;
    }
}

void companion_u5_local_pin_auth_begin(companion_u5_local_pin_auth_t *auth, uint32_t sequence,
                                       const char pin[COMPANION_UART_PIN_DIGITS],
                                       const companion_u5_profile_emotion_service_t *profiles,
                                       uint32_t now_ms, uint32_t generation) {
    if (auth == NULL) {
        return;
    }
    companion_u5_local_pin_auth_cancel(auth);
    auth->request.sequence = sequence;
    if (sequence == 0U || pin == NULL) {
        return;
    }
    const companion_u5_profile_record_t *record = administrator(profiles);
    if (record == NULL) {
        auth->status = profiles != NULL && profiles->profile_state_available
                           ? COMPANION_UART_PIN_OWNER_REQUIRED
                           : COMPANION_UART_PIN_UNAVAILABLE;
        return;
    }
    for (size_t index = 0U; index < COMPANION_UART_PIN_DIGITS; ++index) {
        if (pin[index] < '0' || pin[index] > '9') {
            auth->status = COMPANION_UART_PIN_DENIED;
            return;
        }
    }
    memcpy(auth->identity_key, record->identity_key, sizeof(auth->identity_key));
    memcpy(auth->request.pin, pin, sizeof(auth->request.pin));
    auth->authorization_epoch = record->authorization_epoch;
    auth->started_at_ms = now_ms;
    auth->generation = generation;
    auth->pending = true;
}

void companion_u5_local_pin_auth_poll(companion_u5_local_pin_auth_t *auth,
                                      const companion_u5_profile_emotion_service_t *profiles,
                                      uint32_t now_ms, uint32_t generation,
                                      bool transport_available) {
    if (auth == NULL || (!auth->pending && !auth->authenticated)) {
        return;
    }
    const companion_u5_profile_record_t *record = administrator(profiles);
    if (!transport_available || generation != auth->generation || record == NULL ||
        record->authorization_epoch != auth->authorization_epoch ||
        memcmp(record->identity_key, auth->identity_key, sizeof(auth->identity_key)) != 0 ||
        (auth->pending &&
         (uint32_t)(now_ms - auth->started_at_ms) >= COMPANION_U5_LOCAL_PIN_TIMEOUT_MS)) {
        finish(auth, COMPANION_UART_PIN_UNAVAILABLE);
    }
}

void companion_u5_local_pin_auth_add_entropy(companion_u5_local_pin_auth_t *auth, uint32_t word) {
    if (auth == NULL || !auth->pending || auth->sent ||
        auth->challenge_words >= COMPANION_UART_PIN_CHALLENGE_BYTES / sizeof(word)) {
        return;
    }
    const size_t offset = (size_t)auth->challenge_words * sizeof(word);
    for (size_t index = 0U; index < sizeof(word); ++index) {
        auth->request.challenge[offset + index] = (uint8_t)(word >> (index * 8U));
    }
    ++auth->challenge_words;
    if (auth->challenge_words == COMPANION_UART_PIN_CHALLENGE_BYTES / sizeof(word) &&
        !nonzero(auth->request.challenge, sizeof(auth->request.challenge))) {
        finish(auth, COMPANION_UART_PIN_UNAVAILABLE);
    }
}

bool companion_u5_local_pin_auth_request_ready(const companion_u5_local_pin_auth_t *auth) {
    return auth != NULL && auth->pending && !auth->sent &&
           auth->challenge_words == COMPANION_UART_PIN_CHALLENGE_BYTES / sizeof(uint32_t);
}

void companion_u5_local_pin_auth_mark_sent(companion_u5_local_pin_auth_t *auth) {
    if (companion_u5_local_pin_auth_request_ready(auth)) {
        wipe(auth->request.pin, sizeof(auth->request.pin));
        auth->sent = true;
    }
}

bool companion_u5_local_pin_auth_receive(companion_u5_local_pin_auth_t *auth,
                                         const companion_uart_pin_result_frame_t *result,
                                         uint32_t now_ms) {
    if (auth == NULL || result == NULL || !auth->pending || !auth->sent ||
        result->sequence != auth->request.sequence ||
        memcmp(result->challenge, auth->request.challenge, sizeof(result->challenge)) != 0 ||
        (unsigned)result->status >= COMPANION_UART_PIN_STATUS_COUNT ||
        (uint32_t)(now_ms - auth->started_at_ms) >= COMPANION_U5_LOCAL_PIN_TIMEOUT_MS) {
        return false;
    }
    companion_uart_pin_status_t status = result->status;
    if (status == COMPANION_UART_PIN_ACCEPTED &&
        memcmp(result->identity_key, auth->identity_key, sizeof(auth->identity_key)) != 0) {
        status = COMPANION_UART_PIN_UNAVAILABLE;
    }
    finish(auth, status);
    return true;
}
