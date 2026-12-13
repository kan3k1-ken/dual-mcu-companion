#include "u5_cota_hello.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t bytes[U5_COTA_HELLO_NONCE_BYTES];
    bool fail;
} entropy_fixture_t;

static bool entropy(void *context, uint8_t *output, size_t length) {
    entropy_fixture_t *fixture = (entropy_fixture_t *)context;
    if (fixture == NULL || output == NULL || length != sizeof(fixture->bytes) || fixture->fail) {
        return false;
    }
    memcpy(output, fixture->bytes, length);
    return true;
}

static void fill(entropy_fixture_t *fixture, uint8_t seed) {
    for (size_t i = 0U; i < sizeof(fixture->bytes); ++i) {
        fixture->bytes[i] = (uint8_t)(seed + i);
    }
    fixture->fail = false;
}

static void fill_vector(entropy_fixture_t *fixture, uint8_t first) {
    for (size_t i = 0U; i < sizeof(fixture->bytes); ++i) {
        fixture->bytes[i] = (uint8_t)(first + i);
    }
    fixture->fail = false;
}

static void test_shared_s3_to_u5_vector(void) {
    static const uint8_t expected_session[U5_COTA_SESSION_BYTES] = {
        0x3cU, 0x63U, 0xf4U, 0x20U, 0x0fU, 0xbdU, 0x29U, 0x64U,
        0xc3U, 0x9cU, 0xdaU, 0xdaU, 0x35U, 0x64U, 0x1aU, 0x15U,
    };
    static const uint8_t expected_request[U5_COTA_HELLO_REQUEST_BYTES] = {
        0xc3U, 0x3cU, 0x01U, 0x06U, 0x01U, 0x00U, 0x11U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U,
        0x02U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U,
        0x08U, 0x09U, 0x0aU, 0x0bU, 0x0cU, 0x0dU, 0x0eU, 0x0fU,
        0x10U, 0xfdU, 0x42U, 0xb4U, 0x2dU,
    };
    static const uint8_t expected_response[U5_COTA_HELLO_RESPONSE_BYTES] = {
        0xc3U, 0x3cU, 0x01U, 0x06U, 0x01U, 0x01U, 0x21U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U,
        0x01U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U,
        0x08U, 0x09U, 0x0aU, 0x0bU, 0x0cU, 0x0dU, 0x0eU, 0x0fU,
        0x10U, 0x11U, 0x12U, 0x13U, 0x14U, 0x15U, 0x16U, 0x17U,
        0x18U, 0x19U, 0x1aU, 0x1bU, 0x1cU, 0x1dU, 0x1eU, 0x1fU,
        0x20U, 0x2dU, 0x99U, 0xe7U, 0xd2U,
    };
    entropy_fixture_t u5_entropy;
    u5_cota_hello_state_t u5;
    uint8_t response[U5_COTA_HELLO_RESPONSE_BYTES];
    uint8_t session[U5_COTA_SESSION_BYTES];
    size_t response_length = 0U;

    fill_vector(&u5_entropy, 0x11U);
    assert(u5_cota_hello_responder_accept(&u5, expected_request, sizeof(expected_request), entropy,
                                          &u5_entropy, response, sizeof(response), &response_length));
    assert(response_length == U5_COTA_HELLO_RESPONSE_BYTES);
    assert(memcmp(response, expected_response, sizeof(expected_response)) == 0);
    assert(u5_cota_hello_session(&u5, session));
    assert(memcmp(session, expected_session, sizeof(session)) == 0);
}

int main(void) {
    entropy_fixture_t initiator_entropy;
    entropy_fixture_t responder_entropy;
    u5_cota_hello_state_t initiator;
    u5_cota_hello_state_t responder;
    uint8_t request[U5_COTA_HELLO_REQUEST_BYTES];
    uint8_t response[U5_COTA_HELLO_RESPONSE_BYTES];
    uint8_t initiator_session[U5_COTA_SESSION_BYTES];
    uint8_t responder_session[U5_COTA_SESSION_BYTES];
    size_t request_length = 0U;
    size_t response_length = 0U;

    test_shared_s3_to_u5_vector();

    fill(&initiator_entropy, 0x10U);
    fill(&responder_entropy, 0x80U);
    assert(u5_cota_hello_initiator_begin(&initiator, entropy, &initiator_entropy, request,
                                         sizeof(request), &request_length));
    assert(request_length == U5_COTA_HELLO_REQUEST_BYTES);
    assert(!u5_cota_hello_session(&initiator, initiator_session));
    assert(u5_cota_hello_responder_accept(&responder, request, request_length, entropy,
                                          &responder_entropy, response, sizeof(response),
                                          &response_length));
    assert(response_length == U5_COTA_HELLO_RESPONSE_BYTES);
    assert(u5_cota_hello_initiator_finish(&initiator, response, response_length));
    assert(u5_cota_hello_session(&initiator, initiator_session));
    assert(u5_cota_hello_session(&responder, responder_session));
    assert(memcmp(initiator_session, responder_session, sizeof(initiator_session)) == 0);
    assert(!u5_cota_hello_initiator_finish(&initiator, response, response_length));

    response[U5_COTA_HEADER_BYTES + 1U] ^= 1U;
    assert(!u5_cota_hello_initiator_finish(&initiator, response, response_length));
    memset(initiator_entropy.bytes, 0, sizeof(initiator_entropy.bytes));
    initiator_entropy.fail = false;
    assert(!u5_cota_hello_initiator_begin(&initiator, entropy, &initiator_entropy, request,
                                          sizeof(request), &request_length));
    fill(&initiator_entropy, 0x10U);
    initiator_entropy.fail = true;
    assert(!u5_cota_hello_initiator_begin(&initiator, entropy, &initiator_entropy, request,
                                          sizeof(request), &request_length));

    puts("U5 COTA HELLO: fixed nonce exchange, SHA-256 session agreement and fail-closed errors "
         "PASS.");
    return 0;
}
