#include "s3_cota_session_owner.h"

#include <limits.h>
#include <string.h>

static void put32(uint8_t *bytes, uint32_t value) {
    for (size_t index = 0U; index < 4U; ++index) {
        bytes[index] = (uint8_t)(value >> (8U * index));
    }
}

static bool equal_secret(const uint8_t *left, const uint8_t *right, size_t length) {
    uint8_t difference = 0U;
    for (size_t index = 0U; index < length; ++index) {
        difference |= (uint8_t)(left[index] ^ right[index]);
    }
    return difference == 0U;
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;

    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool config_valid(const companion_s3_cota_session_config_t *config) {
#if defined(COMPANION_COTA_PAIR_AUTH_REQUIRED)
    return config != NULL && config->entropy != NULL && config->clock != NULL &&
           config->derive_session != NULL && config->send != NULL &&
           s3_cota_auth_pair_record_valid(config->pair_record) && config->timeout_ms != 0U &&
           config->timeout_ms <= (uint32_t)INT32_MAX;
#else
    return config != NULL && config->entropy != NULL && config->clock != NULL &&
           config->derive_session != NULL && config->send != NULL &&
           (config->pair_record == NULL || s3_cota_auth_pair_record_valid(config->pair_record)) &&
           config->timeout_ms != 0U && config->timeout_ms <= (uint32_t)INT32_MAX;
#endif
}

static void clear_exchange(companion_s3_cota_session_owner_t *owner) {
    memset(owner->s3_nonce, 0, sizeof(owner->s3_nonce));
    memset(owner->u5_nonce, 0, sizeof(owner->u5_nonce));
    memset(owner->session, 0, sizeof(owner->session));
    memset(owner->auth_nonce_s3, 0, sizeof(owner->auth_nonce_s3));
    memset(owner->auth_nonce_u5, 0, sizeof(owner->auth_nonce_u5));
    memset(owner->auth_pending_session, 0, sizeof(owner->auth_pending_session));
    memset(owner->auth_tx_key, 0, sizeof(owner->auth_tx_key));
    memset(owner->auth_rx_key, 0, sizeof(owner->auth_rx_key));
    memset(owner->auth_peer_proof, 0, sizeof(owner->auth_peer_proof));
    memset(owner->request, 0, sizeof(owner->request));
    owner->request_length = 0U;
    memset(owner->response, 0, sizeof(owner->response));
    owner->response_length = 0U;
    owner->next_sequence = 1U;
    memset(owner->incoming_request, 0, sizeof(owner->incoming_request));
    memset(owner->incoming_response, 0, sizeof(owner->incoming_response));
    owner->incoming_length = 0U;
    owner->incoming_response_length = 0U;
    owner->incoming_next_sequence = 1U;
    owner->incoming_pending = false;
    owner->incoming_delivered = false;
    owner->operation_timeout_ms = 0U;
    owner->sent_at_ms = 0U;
    owner->attempts = 0U;
    owner->auth_step = 0U;
    owner->authenticated = false;
    owner->legacy_session = false;
}

static void enter_recovery(companion_s3_cota_session_owner_t *owner) {
    clear_exchange(owner);
    owner->state = COMPANION_S3_COTA_SESSION_RECOVERY;
}

static bool fill_nonce(companion_s3_cota_session_owner_t *owner) {
    if (!owner->config.entropy(owner->config.context, owner->s3_nonce, sizeof(owner->s3_nonce)) ||
        !nonzero(owner->s3_nonce, sizeof(owner->s3_nonce))) {
        memset(owner->s3_nonce, 0, sizeof(owner->s3_nonce));
        return false;
    }
    return true;
}

static bool send_request(companion_s3_cota_session_owner_t *owner, uint32_t now_ms);

static bool begin_pair_auth(companion_s3_cota_session_owner_t *owner, uint32_t now_ms) {
    const s3_cota_pair_record_t *record = owner->config.pair_record;
    uint8_t payload[42U];
    companion_s3_cota_frame_t frame = {0};

    if (record == NULL || !s3_cota_auth_pair_record_valid(record) ||
        !owner->config.entropy(owner->config.context, owner->auth_nonce_s3,
                               sizeof(owner->auth_nonce_s3)) ||
        !nonzero(owner->auth_nonce_s3, sizeof(owner->auth_nonce_s3))) {
        enter_recovery(owner);
        return false;
    }
    memcpy(payload, "CPA1", 4U);
    put32(payload + 4U, record->generation);
    memcpy(payload + 8U, record->s3_mac, sizeof(record->s3_mac));
    memcpy(payload + 14U, record->u5_uid, sizeof(record->u5_uid));
    memcpy(payload + 26U, owner->auth_nonce_s3, sizeof(owner->auth_nonce_s3));
    frame.operation = COMPANION_S3_COTA_OP_PAIR_AUTH;
    frame.flags = 0U;
    frame.sequence = 1U;
    memcpy(frame.session, owner->session, sizeof(frame.session));
    frame.payload = payload;
    frame.payload_length = sizeof(payload);
    owner->request_length =
        companion_s3_cota_encode(&frame, owner->request, sizeof(owner->request));
    memset(payload, 0, sizeof(payload));
    if (owner->request_length == 0U) {
        enter_recovery(owner);
        return false;
    }
    owner->auth_step = 1U;
    owner->attempts = 0U;
    owner->state = COMPANION_S3_COTA_SESSION_WAIT_RESPONSE;
    return send_request(owner, now_ms);
}

static bool decode_v2(const companion_s3_cota_session_owner_t *owner, const uint8_t *wire,
                      size_t length, s3_cota_auth_direction_t direction, const uint8_t key[32],
                      companion_s3_cota_frame_t *frame) {
    s3_cota_auth_frame_t authenticated = {0};
    if (!s3_cota_auth_decode(wire, length, key, direction, owner->session, &authenticated)) {
        return false;
    }
    companion_s3_cota_frame_t decoded = {.operation = authenticated.operation,
                                         .flags = authenticated.flags,
                                         .transaction = authenticated.transaction,
                                         .sequence = authenticated.sequence,
                                         .payload_length = authenticated.payload_length,
                                         .payload = authenticated.payload};
    memcpy(decoded.session, authenticated.session, sizeof(decoded.session));
    *frame = decoded;
    return true;
}

static size_t encode_v2(const companion_s3_cota_frame_t *frame, const uint8_t key[32],
                        s3_cota_auth_direction_t direction, uint8_t *wire, size_t capacity) {
    s3_cota_auth_frame_t authenticated = {.operation = frame->operation,
                                          .flags = frame->flags,
                                          .transaction = frame->transaction,
                                          .sequence = frame->sequence,
                                          .payload = frame->payload,
                                          .payload_length = frame->payload_length};
    memcpy(authenticated.session, frame->session, sizeof(authenticated.session));
    return s3_cota_auth_encode(&authenticated, key, direction, wire, capacity);
}

static bool send_request(companion_s3_cota_session_owner_t *owner, uint32_t now_ms) {
    if (!owner->config.send(owner->config.context, owner->request, owner->request_length)) {
        enter_recovery(owner);
        return false;
    }
    owner->sent_at_ms = now_ms;
    owner->attempts++;
    return true;
}

bool companion_s3_cota_session_owner_init(companion_s3_cota_session_owner_t *owner,
                                          const companion_s3_cota_session_config_t *config) {
    if (owner == NULL || !config_valid(config)) {
        return false;
    }
    *owner = (companion_s3_cota_session_owner_t){
        .config = *config,
        .state = COMPANION_S3_COTA_SESSION_IDLE,
        .initialized = true,
    };
    return true;
}

bool companion_s3_cota_session_owner_begin(companion_s3_cota_session_owner_t *owner) {
    uint8_t payload[17U];
    companion_s3_cota_frame_t frame = {0};
    uint32_t now_ms;

    if (owner == NULL || !owner->initialized ||
#if defined(COMPANION_COTA_PAIR_AUTH_REQUIRED)
        !s3_cota_auth_pair_record_valid(owner->config.pair_record) ||
#else
        (owner->config.pair_record != NULL &&
         !s3_cota_auth_pair_record_valid(owner->config.pair_record)) ||
#endif
        (owner->state != COMPANION_S3_COTA_SESSION_IDLE &&
         owner->state != COMPANION_S3_COTA_SESSION_RECOVERY) ||
        !owner->config.clock(owner->config.context, &now_ms)) {
        return false;
    }
    clear_exchange(owner);
    if (!fill_nonce(owner)) {
        enter_recovery(owner);
        return false;
    }
    payload[0] = 2U;
    memcpy(payload + 1U, owner->s3_nonce, sizeof(owner->s3_nonce));
    frame.operation = COMPANION_S3_COTA_OP_HELLO;
    frame.flags = 0U;
    frame.sequence = 1U;
    frame.payload = payload;
    frame.payload_length = sizeof(payload);
    owner->request_length =
        companion_s3_cota_encode(&frame, owner->request, sizeof(owner->request));
    if (owner->request_length == 0U) {
        enter_recovery(owner);
        return false;
    }
    owner->state = COMPANION_S3_COTA_SESSION_WAIT_RESPONSE;
    if (!send_request(owner, now_ms)) {
        return false;
    }
    return true;
}

bool companion_s3_cota_session_owner_request(companion_s3_cota_session_owner_t *owner,
                                             uint8_t operation, uint32_t transaction,
                                             const uint8_t *payload, size_t payload_length,
                                             uint32_t timeout_ms) {
    uint32_t now_ms;
    if (owner == NULL || !owner->initialized ||
        owner->state != COMPANION_S3_COTA_SESSION_ESTABLISHED ||
        (!owner->authenticated && !owner->legacy_session) ||
        operation <= COMPANION_S3_COTA_OP_HELLO || operation > COMPANION_S3_COTA_OP_SESSION_PROBE ||
        payload_length > COMPANION_S3_COTA_PAYLOAD_BYTES ||
        (payload_length != 0U && payload == NULL) || timeout_ms == 0U ||
        timeout_ms > (uint32_t)INT32_MAX) {
        return false;
    }
    if (owner->next_sequence == 0U || !owner->config.clock(owner->config.context, &now_ms)) {
        enter_recovery(owner);
        return false;
    }
    companion_s3_cota_frame_t frame = {.operation = operation,
                                       .transaction = transaction,
                                       .sequence = owner->next_sequence,
                                       .payload = payload,
                                       .payload_length = payload_length};
    memcpy(frame.session, owner->session, sizeof(frame.session));
    owner->request_length =
        owner->authenticated
            ? encode_v2(&frame, owner->auth_tx_key, S3_COTA_AUTH_S3_TO_U5, owner->request,
                        sizeof(owner->request))
            : companion_s3_cota_encode(&frame, owner->request, sizeof(owner->request));
    if (owner->request_length == 0U) {
        enter_recovery(owner);
        return false;
    }
    owner->next_sequence = frame.sequence == UINT32_MAX ? 0U : frame.sequence + 1U;
    owner->attempts = 0U;
    owner->operation_timeout_ms = timeout_ms;
    owner->state = COMPANION_S3_COTA_SESSION_WAIT_OPERATION;
    return send_request(owner, now_ms);
}

bool companion_s3_cota_session_owner_take_response(companion_s3_cota_session_owner_t *owner,
                                                   uint8_t *wire, size_t capacity, size_t *length) {
    if (owner == NULL || !owner->initialized || wire == NULL || length == NULL ||
        owner->state != COMPANION_S3_COTA_SESSION_RESPONSE_READY ||
        capacity < owner->response_length) {
        return false;
    }
    memcpy(wire, owner->response, owner->response_length);
    *length = owner->response_length;
    owner->state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
    return true;
}

static bool established(const companion_s3_cota_session_owner_t *owner) {
    return owner != NULL && owner->initialized &&
           (owner->state == COMPANION_S3_COTA_SESSION_ESTABLISHED ||
            owner->state == COMPANION_S3_COTA_SESSION_WAIT_OPERATION ||
            owner->state == COMPANION_S3_COTA_SESSION_RESPONSE_READY);
}

static bool send_incoming_response(companion_s3_cota_session_owner_t *owner) {
    if (!owner->config.send(owner->config.context, owner->incoming_response,
                            owner->incoming_response_length)) {
        enter_recovery(owner);
        return false;
    }
    return true;
}

static bool receive_request(companion_s3_cota_session_owner_t *owner,
                            const companion_s3_cota_frame_t *frame, const uint8_t *wire,
                            size_t length) {
    if (!established(owner) || (!owner->authenticated && !owner->legacy_session) ||
        frame->operation == COMPANION_S3_COTA_OP_HELLO ||
        frame->operation == COMPANION_S3_COTA_OP_PAIR_AUTH) {
        return false;
    }
    if (frame->operation == COMPANION_S3_COTA_OP_SESSION_PROBE ||
        memcmp(frame->session, owner->session, sizeof(owner->session)) != 0) {
        enter_recovery(owner);
        return false;
    }
    if (owner->incoming_length == length && memcmp(owner->incoming_request, wire, length) == 0) {
        // The handler may be working. Do not dispatch twice or invent an ACK.
        return owner->incoming_pending || send_incoming_response(owner);
    }
    if (owner->incoming_next_sequence == 0U || frame->sequence != owner->incoming_next_sequence) {
        enter_recovery(owner);
        return false;
    }
    // Valid next request is backpressured until the previous handler completes.
    if (owner->incoming_pending) {
        return false;
    }
    memcpy(owner->incoming_request, wire, length);
    owner->incoming_length = length;
    owner->incoming_response_length = 0U;
    owner->incoming_pending = true;
    owner->incoming_delivered = false;
    owner->incoming_next_sequence = frame->sequence == UINT32_MAX ? 0U : frame->sequence + 1U;
    return true;
}

bool companion_s3_cota_session_owner_take_request(companion_s3_cota_session_owner_t *owner,
                                                  uint8_t *wire, size_t capacity, size_t *length) {
    if (!established(owner) || wire == NULL || length == NULL || !owner->incoming_pending ||
        owner->incoming_delivered || capacity < owner->incoming_length) {
        return false;
    }
    memcpy(wire, owner->incoming_request, owner->incoming_length);
    *length = owner->incoming_length;
    owner->incoming_delivered = true;
    return true;
}

bool companion_s3_cota_session_owner_respond(companion_s3_cota_session_owner_t *owner,
                                             const uint8_t *request, size_t request_length,
                                             uint8_t flags, const uint8_t *payload,
                                             size_t payload_length) {
    companion_s3_cota_frame_t frame;
    if (!established(owner) || !owner->incoming_pending || !owner->incoming_delivered ||
        request == NULL || request_length != owner->incoming_length ||
        (flags != 1U && flags != 3U) || payload_length > COMPANION_S3_COTA_PAYLOAD_BYTES ||
        (payload_length != 0U && payload == NULL) ||
        memcmp(request, owner->incoming_request, request_length) != 0 ||
        !(owner->authenticated ? decode_v2(owner, request, request_length, S3_COTA_AUTH_U5_TO_S3,
                                           owner->auth_rx_key, &frame)
                               : companion_s3_cota_decode(request, request_length, &frame))) {
        return false;
    }
    frame.flags = flags;
    frame.payload = payload;
    frame.payload_length = payload_length;
    owner->incoming_response_length =
        owner->authenticated ? encode_v2(&frame, owner->auth_tx_key, S3_COTA_AUTH_S3_TO_U5,
                                         owner->incoming_response, sizeof(owner->incoming_response))
                             : companion_s3_cota_encode(&frame, owner->incoming_response,
                                                        sizeof(owner->incoming_response));
    if (owner->incoming_response_length == 0U) {
        enter_recovery(owner);
        return false;
    }
    owner->incoming_pending = false;
    return send_incoming_response(owner);
}

bool companion_s3_cota_session_owner_poll(companion_s3_cota_session_owner_t *owner) {
    uint32_t now_ms;
    uint32_t elapsed;

    if (owner == NULL || !owner->initialized ||
        owner->state == COMPANION_S3_COTA_SESSION_RECOVERY) {
        return false;
    }
    if (owner->state != COMPANION_S3_COTA_SESSION_WAIT_RESPONSE &&
        owner->state != COMPANION_S3_COTA_SESSION_WAIT_OPERATION) {
        return true;
    }
    if (!owner->config.clock(owner->config.context, &now_ms)) {
        enter_recovery(owner);
        return false;
    }
    elapsed = now_ms - owner->sent_at_ms;
    if (elapsed > (uint32_t)INT32_MAX) {
        enter_recovery(owner);
        return false;
    }
    const uint32_t timeout = owner->state == COMPANION_S3_COTA_SESSION_WAIT_OPERATION
                                 ? owner->operation_timeout_ms
                                 : owner->config.timeout_ms;
    if (elapsed < timeout) {
        return true;
    }
    if (owner->attempts >= COMPANION_S3_COTA_HELLO_ATTEMPTS) {
        enter_recovery(owner);
        return false;
    }
    return send_request(owner, now_ms);
}

bool companion_s3_cota_session_owner_receive(companion_s3_cota_session_owner_t *owner,
                                             const uint8_t *wire, size_t length) {
    companion_s3_cota_frame_t response = {0};
    const s3_cota_pair_record_t *record;

    if (owner == NULL || !owner->initialized || owner->state == COMPANION_S3_COTA_SESSION_IDLE ||
        owner->state == COMPANION_S3_COTA_SESSION_RECOVERY || wire == NULL) {
        return false;
    }
    if (length < COMPANION_S3_COTA_HEADER_BYTES + 4U) {
        enter_recovery(owner);
        return false;
    }
    if (wire[2] == 1U) {
        if (owner->authenticated) {
            if (owner->response_length == length && memcmp(owner->response, wire, length) == 0) {
                return true;
            }
            enter_recovery(owner);
            return false;
        }
        if (!companion_s3_cota_decode(wire, length, &response)) {
            enter_recovery(owner);
            return false;
        }
        if (owner->legacy_session) {
            if (response.flags == 0U) {
                return receive_request(owner, &response, wire, length);
            }
            if (owner->response_length == length && memcmp(owner->response, wire, length) == 0) {
                return true;
            }
            if (owner->state != COMPANION_S3_COTA_SESSION_WAIT_OPERATION) {
                return false;
            }
            companion_s3_cota_frame_t pending = {0};
            if (!companion_s3_cota_decode(owner->request, owner->request_length, &pending) ||
                !companion_s3_cota_response_matches(&pending, &response)) {
                enter_recovery(owner);
                return false;
            }
            memcpy(owner->response, wire, length);
            owner->response_length = length;
            owner->request_length = 0U;
            owner->attempts = 0U;
            owner->state = COMPANION_S3_COTA_SESSION_RESPONSE_READY;
            return true;
        }
        if (response.flags == 0U || owner->state != COMPANION_S3_COTA_SESSION_WAIT_RESPONSE) {
            enter_recovery(owner);
            return false;
        }
        companion_s3_cota_frame_t request = {0};
        if (!companion_s3_cota_decode(owner->request, owner->request_length, &request) ||
            !companion_s3_cota_response_matches(&request, &response) || response.flags != 1U) {
            enter_recovery(owner);
            return false;
        }
        if (owner->auth_step == 0U) {
            uint8_t derived[COMPANION_S3_COTA_SESSION_BYTES];
            if (request.operation != COMPANION_S3_COTA_OP_HELLO || response.payload_length != 33U ||
                !owner->config.derive_session(owner->config.context, owner->s3_nonce,
                                              response.payload + 17U, derived) ||
                !nonzero(derived, sizeof(derived))) {
                memset(derived, 0, sizeof(derived));
                enter_recovery(owner);
                return false;
            }
            memcpy(owner->u5_nonce, response.payload + 17U, sizeof(owner->u5_nonce));
            memcpy(owner->session, derived, sizeof(owner->session));
            memset(derived, 0, sizeof(derived));
            owner->request_length = 0U;
            owner->attempts = 0U;
            if (owner->config.pair_record == NULL) {
#if defined(COMPANION_COTA_PAIR_AUTH_REQUIRED)
                enter_recovery(owner);
                return false;
#else
                owner->legacy_session = true;
                owner->state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
                return true;
#endif
            }
            uint32_t now_ms;
            if (!owner->config.clock(owner->config.context, &now_ms)) {
                enter_recovery(owner);
                return false;
            }
            return begin_pair_auth(owner, now_ms);
        }
        record = owner->config.pair_record;
        if (record == NULL || !s3_cota_auth_pair_record_valid(record)) {
            enter_recovery(owner);
            return false;
        }
        if (owner->auth_step == 1U) {
            uint8_t transcript[S3_COTA_AUTH_TRANSCRIPT_BYTES];
            uint8_t proof[32];
            uint8_t payload[36U];
            companion_s3_cota_frame_t auth_request = {0};
            uint32_t now_ms;
            if (response.payload_length != 42U || memcmp(response.payload, "CPB1", 4U) != 0 ||
                response.payload[4] != (uint8_t)record->generation ||
                response.payload[5] != (uint8_t)(record->generation >> 8U) ||
                response.payload[6] != (uint8_t)(record->generation >> 16U) ||
                response.payload[7] != (uint8_t)(record->generation >> 24U) ||
                memcmp(response.payload + 8U, record->s3_mac, sizeof(record->s3_mac)) != 0 ||
                memcmp(response.payload + 14U, record->u5_uid, sizeof(record->u5_uid)) != 0 ||
                !nonzero(response.payload + 26U, sizeof(owner->auth_nonce_u5)) ||
                !owner->config.clock(owner->config.context, &now_ms)) {
                enter_recovery(owner);
                return false;
            }
            memcpy(owner->auth_nonce_u5, response.payload + 26U, sizeof(owner->auth_nonce_u5));
            if (!s3_cota_auth_transcript(owner->session, record->s3_mac, record->u5_uid,
                                         record->generation, owner->auth_nonce_s3,
                                         owner->auth_nonce_u5, 1U, 1U, transcript) ||
                !s3_cota_auth_proof(record->key, true, transcript, proof) ||
                !s3_cota_auth_proof(record->key, false, transcript, owner->auth_peer_proof) ||
                !s3_cota_auth_derive(record->key, transcript, owner->auth_pending_session,
                                     owner->auth_tx_key, owner->auth_rx_key)) {
                memset(transcript, 0, sizeof(transcript));
                memset(proof, 0, sizeof(proof));
                enter_recovery(owner);
                return false;
            }
            memcpy(payload, "CPC1", 4U);
            memcpy(payload + 4U, proof, sizeof(proof));
            auth_request.operation = COMPANION_S3_COTA_OP_PAIR_AUTH;
            auth_request.flags = 0U;
            auth_request.sequence = 2U;
            memcpy(auth_request.session, owner->session, sizeof(auth_request.session));
            auth_request.payload = payload;
            auth_request.payload_length = sizeof(payload);
            owner->request_length =
                companion_s3_cota_encode(&auth_request, owner->request, sizeof(owner->request));
            memset(transcript, 0, sizeof(transcript));
            memset(proof, 0, sizeof(proof));
            memset(payload, 0, sizeof(payload));
            if (owner->request_length == 0U) {
                enter_recovery(owner);
                return false;
            }
            owner->auth_step = 2U;
            owner->attempts = 0U;
            return send_request(owner, now_ms);
        }
        if (owner->auth_step != 2U || response.payload_length != 36U ||
            memcmp(response.payload, "CPD1", 4U) != 0 ||
            !equal_secret(response.payload + 4U, owner->auth_peer_proof,
                          sizeof(owner->auth_peer_proof))) {
            enter_recovery(owner);
            return false;
        }
        memcpy(owner->session, owner->auth_pending_session, sizeof(owner->session));
        owner->next_sequence = 1U;
        owner->incoming_next_sequence = 1U;
        owner->request_length = 0U;
        owner->attempts = 0U;
        owner->auth_step = 0U;
        owner->authenticated = true;
        memcpy(owner->response, wire, length);
        owner->response_length = length;
        owner->state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
        memset(owner->auth_nonce_s3, 0, sizeof(owner->auth_nonce_s3));
        memset(owner->auth_nonce_u5, 0, sizeof(owner->auth_nonce_u5));
        memset(owner->auth_pending_session, 0, sizeof(owner->auth_pending_session));
        memset(owner->auth_peer_proof, 0, sizeof(owner->auth_peer_proof));
        return true;
    }

    if (wire[2] != 2U || !owner->authenticated ||
        !decode_v2(owner, wire, length, S3_COTA_AUTH_U5_TO_S3, owner->auth_rx_key, &response)) {
        enter_recovery(owner);
        return false;
    }
    if (response.flags == 0U) {
        return receive_request(owner, &response, wire, length);
    }
    // An exact authenticated retry may arrive while the next request is pending.
    if (owner->response_length == length && memcmp(owner->response, wire, length) == 0) {
        return true;
    }
    if (owner->state != COMPANION_S3_COTA_SESSION_WAIT_OPERATION) {
        return false;
    }
    {
        companion_s3_cota_frame_t pending = {0};
        if (!decode_v2(owner, owner->request, owner->request_length, S3_COTA_AUTH_S3_TO_U5,
                       owner->auth_tx_key, &pending) ||
            !companion_s3_cota_response_matches(&pending, &response)) {
            enter_recovery(owner);
            return false;
        }
        memcpy(owner->response, wire, length);
        owner->response_length = length;
        owner->request_length = 0U;
        owner->attempts = 0U;
        owner->state = COMPANION_S3_COTA_SESSION_RESPONSE_READY;
        return true;
    }
}

void companion_s3_cota_session_owner_invalidate(companion_s3_cota_session_owner_t *owner) {
    if (owner == NULL || !owner->initialized) {
        return;
    }
    enter_recovery(owner);
}

companion_s3_cota_session_state_t
companion_s3_cota_session_owner_state(const companion_s3_cota_session_owner_t *owner) {
    return owner == NULL || !owner->initialized ? COMPANION_S3_COTA_SESSION_RECOVERY : owner->state;
}

bool companion_s3_cota_session_owner_needs_recovery(
    const companion_s3_cota_session_owner_t *owner) {
    return companion_s3_cota_session_owner_state(owner) == COMPANION_S3_COTA_SESSION_RECOVERY;
}

bool companion_s3_cota_session_owner_get_session(const companion_s3_cota_session_owner_t *owner,
                                                 uint8_t session[COMPANION_S3_COTA_SESSION_BYTES]) {
    if (owner == NULL || session == NULL || !owner->initialized ||
        (!owner->authenticated && !owner->legacy_session) ||
        (owner->state != COMPANION_S3_COTA_SESSION_ESTABLISHED &&
         owner->state != COMPANION_S3_COTA_SESSION_WAIT_OPERATION &&
         owner->state != COMPANION_S3_COTA_SESSION_RESPONSE_READY) ||
        !nonzero(owner->session, sizeof(owner->session))) {
        return false;
    }
    memcpy(session, owner->session, sizeof(owner->session));
    return true;
}
