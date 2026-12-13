#include "u5_cota_hello.h"

#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < length; ++i) {
        value |= bytes[i];
    }
    return value != 0U;
}

static void clear_state(u5_cota_hello_state_t *state) {
    if (state != NULL) {
        memset(state, 0, sizeof(*state));
    }
}

static bool fill_nonce(u5_cota_entropy_fn entropy, void *context, uint8_t *nonce) {
    if (entropy == NULL || nonce == NULL || !entropy(context, nonce, U5_COTA_HELLO_NONCE_BYTES) ||
        !nonzero(nonce, U5_COTA_HELLO_NONCE_BYTES)) {
        if (nonce != NULL) {
            memset(nonce, 0, U5_COTA_HELLO_NONCE_BYTES);
        }
        return false;
    }
    return true;
}

static bool derive_session(const uint8_t *u5_nonce, const uint8_t *s3_nonce,
                           uint8_t session[U5_COTA_SESSION_BYTES]) {
    static const uint8_t domain[] = "COTA-LINK-V1\0";
    struct tc_sha256_state_struct sha;
    uint8_t digest[TC_SHA256_DIGEST_SIZE];
    if (u5_nonce == NULL || s3_nonce == NULL || session == NULL) {
        return false;
    }
    if (!nonzero(u5_nonce, U5_COTA_HELLO_NONCE_BYTES) ||
        !nonzero(s3_nonce, U5_COTA_HELLO_NONCE_BYTES) ||
        tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, domain, sizeof(domain) - 1U) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, u5_nonce, U5_COTA_HELLO_NONCE_BYTES) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, s3_nonce, U5_COTA_HELLO_NONCE_BYTES) != TC_CRYPTO_SUCCESS ||
        tc_sha256_final(digest, &sha) != TC_CRYPTO_SUCCESS) {
        memset(session, 0, U5_COTA_SESSION_BYTES);
        return false;
    }
    memcpy(session, digest, U5_COTA_SESSION_BYTES);
    memset(digest, 0, sizeof(digest));
    return nonzero(session, U5_COTA_SESSION_BYTES);
}

bool u5_cota_hello_initiator_begin(u5_cota_hello_state_t *state, u5_cota_entropy_fn entropy,
                                   void *context, uint8_t *wire, size_t capacity, size_t *length) {
    uint8_t payload[17U];
    u5_cota_frame_t frame = {0};
    if (state == NULL || wire == NULL || length == NULL) {
        return false;
    }
    clear_state(state);
    if (!fill_nonce(entropy, context, state->request_nonce)) {
        return false;
    }
    payload[0] = U5_COTA_HELLO_REQUEST_VERSION;
    memcpy(payload + 1U, state->request_nonce, U5_COTA_HELLO_NONCE_BYTES);
    frame.operation = 1U;
    frame.flags = 0U;
    frame.sequence = 1U;
    frame.payload = payload;
    frame.payload_length = sizeof(payload);
    const size_t encoded = u5_cota_encode(&frame, wire, capacity);
    if (encoded == 0U) {
        clear_state(state);
        return false;
    }
    state->pending = true;
    *length = encoded;
    return true;
}

bool u5_cota_hello_responder_accept(u5_cota_hello_state_t *state, const uint8_t *request,
                                    size_t request_length, u5_cota_entropy_fn entropy,
                                    void *context, uint8_t *response, size_t capacity,
                                    size_t *length) {
    uint8_t response_payload[33U];
    u5_cota_frame_t request_frame;
    u5_cota_frame_t response_frame = {0};
    if (state == NULL || request == NULL || response == NULL || length == NULL ||
        !u5_cota_decode(request, request_length, &request_frame) || request_frame.operation != 1U ||
        request_frame.flags != 0U || request_frame.sequence != 1U ||
        request_frame.payload_length != 17U ||
        request_frame.payload[0] != U5_COTA_HELLO_REQUEST_VERSION) {
        return false;
    }
    clear_state(state);
    memcpy(state->request_nonce, request_frame.payload + 1U, U5_COTA_HELLO_NONCE_BYTES);
    if (!nonzero(state->request_nonce, U5_COTA_HELLO_NONCE_BYTES) ||
        !fill_nonce(entropy, context, state->response_nonce) ||
        !derive_session(state->response_nonce, state->request_nonce, state->session)) {
        clear_state(state);
        return false;
    }
    response_payload[0] = U5_COTA_HELLO_RESPONSE_VERSION;
    memcpy(response_payload + 1U, state->request_nonce, U5_COTA_HELLO_NONCE_BYTES);
    memcpy(response_payload + 17U, state->response_nonce, U5_COTA_HELLO_NONCE_BYTES);
    response_frame.operation = 1U;
    response_frame.flags = 1U;
    response_frame.sequence = 1U;
    response_frame.payload = response_payload;
    response_frame.payload_length = sizeof(response_payload);
    const size_t encoded = u5_cota_encode(&response_frame, response, capacity);
    if (encoded == 0U) {
        clear_state(state);
        return false;
    }
    state->established = true;
    *length = encoded;
    return true;
}

bool u5_cota_hello_initiator_finish(u5_cota_hello_state_t *state, const uint8_t *response,
                                    size_t response_length) {
    u5_cota_frame_t frame;
    if (state == NULL || response == NULL || !state->pending || state->established ||
        !u5_cota_decode(response, response_length, &frame) || frame.operation != 1U ||
        frame.flags != 1U || frame.sequence != 1U || frame.payload_length != 33U ||
        frame.payload[0] != U5_COTA_HELLO_RESPONSE_VERSION ||
        memcmp(frame.payload + 1U, state->request_nonce, U5_COTA_HELLO_NONCE_BYTES) != 0 ||
        !nonzero(frame.payload + 17U, U5_COTA_HELLO_NONCE_BYTES) ||
        !derive_session(frame.payload + 17U, state->request_nonce, state->session)) {
        clear_state(state);
        return false;
    }
    memcpy(state->response_nonce, frame.payload + 17U, U5_COTA_HELLO_NONCE_BYTES);
    state->pending = false;
    state->established = true;
    return true;
}

bool u5_cota_hello_session(const u5_cota_hello_state_t *state,
                           uint8_t session[U5_COTA_SESSION_BYTES]) {
    if (state == NULL || session == NULL || !state->established ||
        !nonzero(state->session, U5_COTA_SESSION_BYTES)) {
        return false;
    }
    memcpy(session, state->session, U5_COTA_SESSION_BYTES);
    return true;
}
