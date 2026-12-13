#include "u5_cota_pair_auth.h"
#include "u5_cota_link.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t from_hex(const char *hex, uint8_t *out, size_t capacity) {
    size_t length = strlen(hex);
    assert((length & 1U) == 0U && length / 2U <= capacity);
    for (size_t i = 0U; i < length / 2U; ++i) {
        unsigned value = 0U;
        assert(sscanf(hex + i * 2U, "%2x", &value) == 1);
        out[i] = (uint8_t)value;
    }
    return length / 2U;
}

static void check_hex(const uint8_t *bytes, size_t size, const char *expected) {
    uint8_t decoded[128];
    assert(from_hex(expected, decoded, sizeof(decoded)) == size);
    if (memcmp(bytes, decoded, size) != 0) {
        fprintf(stderr, "vector mismatch:");
        for (size_t i = 0U; i < size; ++i)
            fprintf(stderr, "%02x", bytes[i]);
        fprintf(stderr, "\nexpected: %s\n", expected);
    }
    assert(memcmp(bytes, decoded, size) == 0);
}

int main(int argc, char **argv) {
    assert(argc == 11);
    uint8_t key[32], hello[16], mac[6], uid[12], nonce_s3[16], nonce_u5[16];
    uint8_t transcript[78], id[8], proof_s3[32], proof_u5[32], session[16], tx_key[32], rx_key[32];
    uint8_t request_wire[564], response_wire[564], encoded[564];
    const size_t key_len = from_hex(argv[1], key, sizeof(key));
    assert(key_len == sizeof(key));
    from_hex("3c63f4200fbd2964c39cdada35641a15", hello, sizeof(hello));
    from_hex("020000000001", mac, sizeof(mac));
    from_hex("a0a1a2a3a4a5a6a7a8a9aaab", uid, sizeof(uid));
    from_hex("2122232425262728292a2b2c2d2e2f30", nonce_s3, sizeof(nonce_s3));
    from_hex("3132333435363738393a3b3c3d3e3f40", nonce_u5, sizeof(nonce_u5));
    assert(u5_cota_auth_transcript(hello, mac, uid, 3U, nonce_s3, nonce_u5, 4U, 5U, transcript));
    uint8_t expected_transcript[128];
    const size_t expected_transcript_length =
        from_hex(argv[2], expected_transcript, sizeof(expected_transcript));
    static const uint8_t transcript_domain[] = "COTA-PAIR-AUTH-V1\0";
    assert(expected_transcript_length == sizeof(transcript_domain) - 1U + sizeof(transcript));
    assert(memcmp(expected_transcript, transcript_domain, sizeof(transcript_domain) - 1U) == 0);
    assert(memcmp(expected_transcript + sizeof(transcript_domain) - 1U, transcript,
                  sizeof(transcript)) == 0);
    assert(u5_cota_auth_pair_key_id(key, id));
    check_hex(id, sizeof(id), argv[3]);
    assert(u5_cota_auth_proof(key, true, transcript, proof_s3));
    check_hex(proof_s3, 32U, argv[4]);
    assert(u5_cota_auth_proof(key, false, transcript, proof_u5));
    check_hex(proof_u5, 32U, argv[5]);
    assert(memcmp(proof_s3, proof_u5, 32U) != 0);
    assert(u5_cota_auth_derive(key, transcript, session, tx_key, rx_key));
    check_hex(session, sizeof(session), argv[6]);
    check_hex(tx_key, sizeof(tx_key), argv[7]);
    check_hex(rx_key, sizeof(rx_key), argv[8]);
    const size_t req_len = from_hex(argv[9], request_wire, sizeof(request_wire));
    const size_t rsp_len = from_hex(argv[10], response_wire, sizeof(response_wire));
    u5_cota_auth_frame_t frame;
    assert(
        u5_cota_auth_decode(request_wire, req_len, tx_key, U5_COTA_AUTH_S3_TO_U5, session, &frame));
    assert(frame.operation == 2U && frame.flags == 0U && frame.sequence == 6U &&
           frame.payload_length == 4U && memcmp(frame.payload, "COTS", 4U) == 0);
    assert(u5_cota_auth_encode(&frame, tx_key, U5_COTA_AUTH_S3_TO_U5, encoded, sizeof(encoded)) ==
           req_len);
    assert(memcmp(encoded, request_wire, req_len) == 0);
    assert(!u5_cota_auth_decode(request_wire, req_len, rx_key, U5_COTA_AUTH_S3_TO_U5, session,
                                &frame));
    assert(!u5_cota_auth_decode(request_wire, req_len, tx_key, U5_COTA_AUTH_U5_TO_S3, session,
                                &frame));
    uint8_t changed_session[16];
    memcpy(changed_session, session, sizeof(session));
    changed_session[0] ^= 1U;
    assert(!u5_cota_auth_decode(request_wire, req_len, tx_key, U5_COTA_AUTH_S3_TO_U5,
                                changed_session, &frame));
    uint8_t bad[564];
    memcpy(bad, request_wire, req_len);
    bad[req_len - 5U] ^= 1U;
    assert(!u5_cota_auth_decode(bad, req_len, tx_key, U5_COTA_AUTH_S3_TO_U5, session, &frame));
    memcpy(bad, request_wire, req_len);
    bad[req_len - 1U] ^= 1U;
    assert(!u5_cota_auth_decode(bad, req_len, tx_key, U5_COTA_AUTH_S3_TO_U5, session, &frame));
    memcpy(bad, request_wire, req_len);
    bad[2] = 1U;
    assert(!u5_cota_auth_decode(bad, req_len, tx_key, U5_COTA_AUTH_S3_TO_U5, session, &frame));
    assert(!u5_cota_auth_decode(request_wire, req_len - 1U, tx_key, U5_COTA_AUTH_S3_TO_U5, session,
                                &frame));
    assert(u5_cota_auth_decode(response_wire, rsp_len, rx_key, U5_COTA_AUTH_U5_TO_S3, session,
                               &frame));
    assert(frame.operation == 2U && frame.flags == 1U && frame.sequence == 6U &&
           frame.payload_length == 13U && memcmp(frame.payload, "COTS-response", 13U) == 0);
    assert(u5_cota_auth_encode(&frame, rx_key, U5_COTA_AUTH_U5_TO_S3, encoded, sizeof(encoded)) ==
           rsp_len);
    assert(memcmp(encoded, response_wire, rsp_len) == 0);

    u5_cota_request_window_t inbound;
    assert(u5_cota_request_init_auth(&inbound, session, tx_key, rx_key));
    frame = (u5_cota_auth_frame_t){.operation = 2U,
                                   .flags = 0U,
                                   .transaction = 91U,
                                   .sequence = 1U,
                                   .payload = (const uint8_t *)"COTS",
                                   .payload_length = 4U};
    memcpy(frame.session, session, sizeof(frame.session));
    size_t test_len = u5_cota_auth_encode(&frame, tx_key, U5_COTA_AUTH_S3_TO_U5, encoded,
                                          sizeof(encoded));
    assert(test_len != 0U &&
           u5_cota_request_receive(&inbound, encoded, test_len) == U5_COTA_REQUEST_NEW);
    u5_cota_frame_t normal = {.operation = 2U,
                              .flags = 0U,
                              .transaction = 91U,
                              .sequence = 1U,
                              .payload = (const uint8_t *)"COTS-response",
                              .payload_length = 13U};
    memcpy(normal.session, session, sizeof(normal.session));
    u5_cota_auth_frame_t reply = {.operation = normal.operation,
                                  .flags = 1U,
                                  .transaction = normal.transaction,
                                  .sequence = normal.sequence,
                                  .payload = normal.payload,
                                  .payload_length = normal.payload_length};
    memcpy(reply.session, session, sizeof(reply.session));
    test_len = u5_cota_auth_encode(&reply, rx_key, U5_COTA_AUTH_U5_TO_S3, encoded,
                                   sizeof(encoded));
    assert(test_len != 0U && u5_cota_request_finish(&inbound, encoded, test_len));
    assert(inbound.response_length == test_len &&
           u5_cota_request_receive(&inbound, inbound.request, inbound.request_length) ==
               U5_COTA_REQUEST_REPLAY);

    u5_cota_tx_window_t outbound;
    assert(u5_cota_tx_init_auth(&outbound, session, tx_key, rx_key));
    frame.operation = 2U;
    frame.flags = 0U;
    frame.transaction = 92U;
    frame.sequence = 1U;
    test_len = u5_cota_auth_encode(&frame, rx_key, U5_COTA_AUTH_U5_TO_S3, encoded,
                                  sizeof(encoded));
    assert(test_len != 0U && u5_cota_tx_start(&outbound, encoded, test_len, 100U));
    const uint8_t *to_send = NULL;
    size_t to_send_len = 0U;
    assert(u5_cota_tx_next(&outbound, 0U, &to_send, &to_send_len) == U5_COTA_TX_SEND);
    assert(to_send_len == test_len && memcmp(to_send, encoded, test_len) == 0);
    reply.transaction = 92U;
    test_len = u5_cota_auth_encode(&reply, tx_key, U5_COTA_AUTH_S3_TO_U5, encoded,
                                   sizeof(encoded));
    assert(test_len != 0U && u5_cota_tx_receive(&outbound, encoded, test_len, 1U));
    assert(!u5_cota_auth_transcript(hello, mac, uid, 3U, nonce_s3, nonce_u5, 4U, 0U, transcript));
    puts("U5 COTA pair-auth: public transcript, proof, KDF and V2 frame vectors PASS");
    return 0;
}
