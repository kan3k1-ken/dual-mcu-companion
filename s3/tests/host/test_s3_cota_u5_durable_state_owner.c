#include "s3_cota_u5_durable_state_owner.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t sent[COMPANION_S3_COTA_FRAME_BYTES];
    size_t sent_length;
} fixture_t;

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static bool entropy(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    memset(bytes, 0x31, length);
    return true;
}

static bool clock_now(void *context, uint32_t *now_ms) {
    (void)context;
    *now_ms = 1U;
    return true;
}

static bool derive(void *context, const uint8_t s3_nonce[16], const uint8_t u5_nonce[16],
                   uint8_t session[16]) {
    (void)context;
    (void)s3_nonce;
    (void)u5_nonce;
    memset(session, 0xa5, 16U);
    return true;
}

static bool send_frame(void *context, const uint8_t *wire, size_t length) {
    fixture_t *fixture = context;
    if (length > sizeof(fixture->sent)) {
        return false;
    }
    memcpy(fixture->sent, wire, length);
    fixture->sent_length = length;
    return true;
}

static bool setup(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                  companion_s3_cota_u5_durable_state_owner_t *owner) {
    const companion_s3_cota_session_config_t config = {
        .entropy = entropy,
        .clock = clock_now,
        .derive_session = derive,
        .send = send_frame,
        .context = fixture,
        .timeout_ms = 100U,
    };
    companion_s3_cota_frame_t hello;
    companion_s3_cota_frame_t hello_response = {0};
    uint8_t hello_payload[33] = {1U};
    uint8_t hello_wire[COMPANION_S3_COTA_FRAME_BYTES];
    if (!companion_s3_cota_session_owner_init(session, &config) ||
        !companion_s3_cota_session_owner_begin(session) ||
        !companion_s3_cota_decode(fixture->sent, fixture->sent_length, &hello)) {
        return false;
    }
    memcpy(hello_payload + 1U, hello.payload + 1U, 16U);
    memset(hello_payload + 17U, 0x42, 16U);
    hello_response.operation = COMPANION_S3_COTA_OP_HELLO;
    hello_response.flags = 1U;
    hello_response.sequence = hello.sequence;
    hello_response.payload = hello_payload;
    hello_response.payload_length = sizeof(hello_payload);
    size_t hello_length = companion_s3_cota_encode(&hello_response, hello_wire, sizeof(hello_wire));
    if (hello_length == 0U ||
        !companion_s3_cota_session_owner_receive(session, hello_wire, hello_length)) {
        return false;
    }
    return companion_s3_cota_u5_durable_state_owner_init(owner, session);
}

static void enable_test_auth(companion_s3_cota_session_owner_t *session) {
    memset(session->auth_tx_key, 0x61, sizeof(session->auth_tx_key));
    memset(session->auth_rx_key, 0x72, sizeof(session->auth_rx_key));
    session->legacy_session = false;
    session->authenticated = true;
}

static bool reply(fixture_t *fixture, companion_s3_cota_session_owner_t *session,
                  uint8_t payload[COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES], uint8_t flags) {
    companion_s3_cota_frame_t response;
    s3_cota_auth_frame_t authenticated_response;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    if (!companion_s3_cota_decode(fixture->sent, fixture->sent_length, &response)) {
        return false;
    }
    response.flags = flags;
    response.payload = payload;
    response.payload_length = flags == 3U ? 2U : COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES;
    authenticated_response.operation = response.operation;
    authenticated_response.flags = response.flags;
    authenticated_response.transaction = response.transaction;
    memcpy(authenticated_response.session, response.session, sizeof(response.session));
    authenticated_response.sequence = response.sequence;
    authenticated_response.payload = response.payload;
    authenticated_response.payload_length = response.payload_length;
    size_t length = s3_cota_auth_encode(&authenticated_response, session->auth_rx_key,
                                        S3_COTA_AUTH_U5_TO_S3, wire, sizeof(wire));
    return length != 0U && companion_s3_cota_session_owner_receive(session, wire, length);
}

static void valid_payload(uint8_t payload[COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES]) {
    memset(payload, 0, COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES);
    memcpy(payload, "U5DS", 4U);
    payload[4] = COMPANION_S3_COTA_U5_DURABLE_STATE_VERSION;
    payload[8] = 3U;
    payload[12] = 3U;
    payload[13] = 1U;
    payload[14] = 1U;
    payload[16] = 0x44U;
    payload[17] = 0x33U;
    payload[18] = 0x22U;
    payload[19] = 0x11U;
    payload[20] = 1U;
    payload[21] = 1U;
    payload[22] = 0x88U;
    payload[23] = 0x77U;
    payload[24] = 0x66U;
    payload[25] = 0x55U;
}

static bool run_payload_case(unsigned mutation, bool accepted) {
    fixture_t fixture = {0};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_durable_state_owner_t owner;
    uint8_t payload[COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES];
    valid_payload(payload);
    switch (mutation) {
    case 1U:
        payload[0] = 'X';
        break;
    case 2U:
        payload[4] = 2U;
        break;
    case 3U:
        payload[6] = 1U;
        break;
    case 4U:
        payload[5] = 20U;
        break;
    case 5U:
        payload[12] = 4U;
        break;
    case 6U:
        payload[14] = 2U;
        break;
    case 7U:
        payload[13] = 2U;
        break;
    case 8U:
        payload[20] = 6U;
        break;
    case 9U:
        payload[21] = 1U;
        payload[20] = UINT8_MAX;
        break;
    case 10U:
        memset(payload + 22U, 0, 4U);
        break;
    case 11U:
        payload[20] = 0U;
        payload[21] = 0U;
        memset(payload + 16U, 0, 4U);
        memset(payload + 22U, 0, 4U);
        break;
    case 12U:
        payload[13] = 0U;
        payload[14] = 0U;
        payload[20] = 0U;
        payload[21] = 0U;
        memset(payload + 16U, 0, 4U);
        memset(payload + 22U, 0, 4U);
        break;
    default:
        break;
    }
    CHECK(setup(&fixture, &session, &owner));
    CHECK(!companion_s3_cota_u5_durable_state_owner_start(&owner, 100U));
    enable_test_auth(&session);
    CHECK(companion_s3_cota_u5_durable_state_owner_start(&owner, 100U));
    companion_s3_cota_frame_t request;
    CHECK(companion_s3_cota_decode(fixture.sent, fixture.sent_length, &request));
    CHECK(request.operation == COMPANION_S3_COTA_OP_U5_DURABLE_STATE && request.flags == 0U &&
          request.transaction == 0U && request.payload_length == 0U);
    CHECK(reply(&fixture, &session, payload, 1U));
    const bool polled = companion_s3_cota_u5_durable_state_owner_poll(&owner);
    CHECK(polled == accepted);
    companion_s3_cota_u5_durable_state_t state;
    const bool taken = companion_s3_cota_u5_durable_state_owner_take(&owner, &state);
    CHECK(taken == accepted);
    if (accepted) {
        CHECK(state.swap_type == 3U && state.image_state == 3U);
        if (mutation == 11U) {
            CHECK(state.admission_valid == 1U && state.admission_result == 1U &&
                  state.admission_transaction == 0U && state.install_valid == 0U &&
                  state.install_transaction == 0U);
        } else if (mutation == 12U) {
            CHECK(state.admission_valid == 0U && state.admission_result == 0U &&
                  state.admission_transaction == 0U && state.install_valid == 0U &&
                  state.install_transaction == 0U);
        } else {
            CHECK(state.admission_valid == 1U && state.admission_transaction == 0x11223344U &&
                  state.install_valid == 1U && state.install_transaction == 0x55667788U);
        }
    }
    return failures == 0;
}

static void test_authenticated_operation_and_valid_decode(void) {
    (void)run_payload_case(0U, true);
}

static void test_valid_empty_admission_journal(void) {
    (void)run_payload_case(11U, true);
    (void)run_payload_case(12U, true);
}

static void test_rejects_malformed_state(void) {
    for (unsigned mutation = 1U; mutation <= 10U; ++mutation) {
        (void)run_payload_case(mutation, false);
    }
}

static void test_peer_error_is_read_only_diagnostic(void) {
    fixture_t fixture = {0};
    companion_s3_cota_session_owner_t session;
    companion_s3_cota_u5_durable_state_owner_t owner;
    uint8_t payload[COMPANION_S3_COTA_U5_DURABLE_STATE_BYTES] = {4U, 0U};
    companion_s3_cota_u5_durable_state_diagnostic_t diagnostic;
    uint8_t peer_error = 0U;
    CHECK(setup(&fixture, &session, &owner));
    enable_test_auth(&session);
    CHECK(companion_s3_cota_u5_durable_state_owner_start(&owner, 100U));
    CHECK(reply(&fixture, &session, payload, 3U));
    CHECK(companion_s3_cota_u5_durable_state_owner_poll(&owner));
    CHECK(!companion_s3_cota_u5_durable_state_owner_take(&owner, NULL));
    CHECK(
        companion_s3_cota_u5_durable_state_owner_take_diagnostic(&owner, &diagnostic, &peer_error));
    CHECK(diagnostic == COMPANION_S3_COTA_U5_DURABLE_STATE_DIAGNOSTIC_PEER_ERROR &&
          peer_error == 4U);
}

int main(void) {
    test_authenticated_operation_and_valid_decode();
    test_valid_empty_admission_journal();
    test_rejects_malformed_state();
    test_peer_error_is_read_only_diagnostic();
    if (failures != 0) {
        return 1;
    }
    puts("PASS: authenticated U5DS request, strict v1 decoding, and peer-error diagnostics");
    return 0;
}
