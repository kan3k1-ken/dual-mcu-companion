#ifndef COMPANION_U5_COTA_HELLO_H
#define COMPANION_U5_COTA_HELLO_H

#include "u5_cota_link.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define U5_COTA_HELLO_NONCE_BYTES U5_COTA_SESSION_BYTES
#define U5_COTA_HELLO_REQUEST_VERSION 2U
#define U5_COTA_HELLO_RESPONSE_VERSION 1U
#define U5_COTA_HELLO_REQUEST_BYTES (U5_COTA_HEADER_BYTES + 17U + 4U)
#define U5_COTA_HELLO_RESPONSE_BYTES (U5_COTA_HEADER_BYTES + 33U + 4U)

typedef bool (*u5_cota_entropy_fn)(void *context, uint8_t *output, size_t length);

typedef struct {
    uint8_t request_nonce[U5_COTA_HELLO_NONCE_BYTES];
    uint8_t response_nonce[U5_COTA_HELLO_NONCE_BYTES];
    uint8_t session[U5_COTA_SESSION_BYTES];
    bool pending;
    bool established;
} u5_cota_hello_state_t;

/* An established session binds the two COTA peers to this exchange only. It
 * never authorizes an image, advances a rollback counter, or permits Flash
 * writes; those decisions remain owned by the signed-admission and staging
 * layers. After a failed exchange, the caller must perform a fresh HELLO
 * before reusing any request or business-message window. Initiator finish
 * clears state on failure; begin/responder argument validation can return
 * before clearing state, so callers must invalidate their owner explicitly. */

/* Start the S3/U5 HELLO exchange as the initiator. The entropy callback must
 * fill all requested bytes and must fail closed; zero nonces are rejected. */
bool u5_cota_hello_initiator_begin(u5_cota_hello_state_t *state, u5_cota_entropy_fn entropy,
                                   void *context, uint8_t *wire, size_t capacity, size_t *length);

/* Accept one HELLO request as the responder and emit the matching response.
 * The response echoes the request nonce and carries a fresh responder nonce. */
bool u5_cota_hello_responder_accept(u5_cota_hello_state_t *state, const uint8_t *request,
                                    size_t request_length, u5_cota_entropy_fn entropy,
                                    void *context, uint8_t *response, size_t capacity,
                                    size_t *length);

/* Complete an initiator exchange. The response must echo the exact request
 * nonce; the derived session is the first 16 bytes of the SHA-256 transcript. */
bool u5_cota_hello_initiator_finish(u5_cota_hello_state_t *state, const uint8_t *response,
                                    size_t response_length);

bool u5_cota_hello_session(const u5_cota_hello_state_t *state,
                           uint8_t session[U5_COTA_SESSION_BYTES]);

#endif
