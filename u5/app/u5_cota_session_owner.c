#include "u5_cota_session_owner.h"
#include "u5_cota_pair_auth.h"
#include <string.h>

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    for (size_t i = 0U; i < length; ++i)
        value |= bytes[i];
    return value != 0U;
}

static bool equal_secret(const uint8_t *left, const uint8_t *right, size_t length) {
    uint8_t difference = 0U;
    for (size_t i = 0U; i < length; ++i)
        difference |= (uint8_t)(left[i] ^ right[i]);
    return difference == 0U;
}

static uint32_t read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write_le32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

bool u5_cota_session_owner_decode(const u5_cota_session_owner_t *owner, const uint8_t *wire,
                                  size_t length, u5_cota_frame_t *frame) {
    if (owner == NULL || wire == NULL || frame == NULL || length < 3U) {
        return false;
    }
    if (wire[2] == 1U) {
        return !owner->pair_authenticated && u5_cota_decode(wire, length, frame);
    }
    if (wire[2] != 2U || !owner->pair_authenticated) {
        return false;
    }
    u5_cota_auth_frame_t auth;
    if (!u5_cota_auth_decode(wire, length, owner->key_s3_to_u5, U5_COTA_AUTH_S3_TO_U5,
                             owner->authenticated_session, &auth)) {
        return false;
    }
    u5_cota_frame_t decoded = {.operation = auth.operation,
                               .flags = auth.flags,
                               .transaction = auth.transaction,
                               .sequence = auth.sequence,
                               .payload_length = auth.payload_length,
                               .payload = auth.payload};
    memcpy(decoded.session, auth.session, sizeof(decoded.session));
    *frame = decoded;
    return true;
}

bool u5_cota_session_owner_session(const u5_cota_session_owner_t *owner,
                                   uint8_t session[U5_COTA_SESSION_BYTES]) {
    if (owner == NULL || session == NULL || owner->state != U5_COTA_OWNER_ACTIVE ||
        (owner->pair_record_bound && !owner->pair_authenticated)) {
        return false;
    }
    memcpy(session, owner->pair_authenticated ? owner->authenticated_session : owner->hello.session,
           U5_COTA_SESSION_BYTES);
    return true;
}

static uint32_t generation(const u5_cota_session_owner_t *owner) {
    return (uint32_t)atomic_load_explicit(&owner->uart->rx_discontinuity_sequence,
                                          memory_order_acquire);
}
void u5_cota_session_owner_invalidate(u5_cota_session_owner_t *owner) {
    if (owner != NULL) {
        (void)u5_cota_tx_init(&owner->outgoing, NULL);
        memset(&owner->incoming, 0, sizeof(owner->incoming));
        memset(&owner->reader, 0, sizeof(owner->reader));
        owner->reader.state = U5_COTA_READER_FAILED;
        memset(owner->snapshot_response, 0, sizeof(owner->snapshot_response));
        owner->snapshot_response_length = 0U;
        owner->snapshot_transaction = 0U;
        owner->snapshot_request_sequence = 0U;
        owner->snapshot_received_at_ms = 0U;
        owner->snapshot_error = 0U;
        owner->snapshot_state = U5_COTA_SNAPSHOT_IDLE;
        memset(owner->authenticated_session, 0, sizeof(owner->authenticated_session));
        memset(owner->key_s3_to_u5, 0, sizeof(owner->key_s3_to_u5));
        memset(owner->key_u5_to_s3, 0, sizeof(owner->key_u5_to_s3));
        owner->pair_authenticated = false;
        owner->pair_auth_cpa_request_length = 0U;
        owner->pair_auth_cpa_response_length = 0U;
        owner->pair_auth_cpc_request_length = 0U;
        owner->pair_auth_cpd_response_length = 0U;
        owner->pair_auth_stage = 0U;
        owner->pair_auth_generation = 0U;
        memset(owner->pair_auth_s3_mac, 0, sizeof(owner->pair_auth_s3_mac));
        memset(owner->pair_auth_u5_uid, 0, sizeof(owner->pair_auth_u5_uid));
        memset(owner->pair_auth_s3_nonce, 0, sizeof(owner->pair_auth_s3_nonce));
        memset(owner->pair_auth_u5_nonce, 0, sizeof(owner->pair_auth_u5_nonce));
        memset(owner->pair_auth_key, 0, sizeof(owner->pair_auth_key));
        memset(owner->pair_auth_cpa_request, 0, sizeof(owner->pair_auth_cpa_request));
        memset(owner->pair_auth_cpa_response, 0, sizeof(owner->pair_auth_cpa_response));
        memset(owner->pair_auth_cpc_request, 0, sizeof(owner->pair_auth_cpc_request));
        memset(owner->pair_auth_cpd_response, 0, sizeof(owner->pair_auth_cpd_response));
        memset(&owner->hello, 0, sizeof(owner->hello));
        owner->delivered = false;
        owner->state = U5_COTA_OWNER_RECOVERY;
    }
}
static bool intact(u5_cota_session_owner_t *owner) {
    if (owner == NULL || owner->uart == NULL || owner->state == U5_COTA_OWNER_RECOVERY)
        return false;
    if (generation(owner) != owner->generation || owner->uart->cota_quarantined ||
        !owner->uart->cota_delivery_enabled ||
        (owner->state == U5_COTA_OWNER_ACTIVE && !owner->outgoing.initialized)) {
        u5_cota_session_owner_invalidate(owner);
        return false;
    }
    return true;
}

bool u5_cota_session_owner_request_authenticated(u5_cota_session_owner_t *owner,
                                                 const u5_cota_frame_t *request) {
    u5_cota_frame_t pending;
    if (request == NULL || !intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE ||
        !owner->pair_authenticated || !owner->incoming.authenticated || !owner->delivered ||
        owner->incoming.response_length != 0U || owner->incoming.request_length < 3U ||
        owner->incoming.request[2] != 2U || request->flags != 0U ||
        (request->payload_length != 0U && request->payload == NULL) ||
        !u5_cota_session_owner_decode(owner, owner->incoming.request,
                                      owner->incoming.request_length, &pending)) {
        return false;
    }
    return pending.flags == 0U && request->operation == pending.operation &&
           request->transaction == pending.transaction && request->sequence == pending.sequence &&
           request->payload_length == pending.payload_length &&
           memcmp(request->session, pending.session, sizeof(pending.session)) == 0 &&
           (pending.payload_length == 0U ||
            memcmp(request->payload, pending.payload, pending.payload_length) == 0);
}
static bool transmit(u5_cota_session_owner_t *owner, const uint8_t *wire, size_t length) {
    if (!intact(owner))
        return false;
    if (!owner->send(owner->context, wire, length) || !intact(owner)) {
        u5_cota_session_owner_invalidate(owner);
        return false;
    }
    return true;
}
bool u5_cota_session_owner_init(u5_cota_session_owner_t *owner,
                                companion_u5_s3_uart_adapter_t *uart, u5_cota_entropy_fn entropy,
                                u5_cota_owner_send_fn send, void *context) {
    if (owner == NULL || uart == NULL || entropy == NULL || send == NULL ||
        !companion_u5_s3_uart_adapter_enable_cota(uart, true))
        return false;
    memset(owner, 0, sizeof(*owner));
    atomic_init(&owner->complete_frame_count, 0U);
    atomic_init(&owner->hello_accepted_count, 0U);
    owner->uart = uart;
    owner->entropy = entropy;
    owner->send = send;
    owner->context = context;
    owner->generation = generation(owner);
    return true;
}
bool u5_cota_session_owner_rearm(u5_cota_session_owner_t *owner) {
    if (owner == NULL || owner->uart == NULL || owner->state != U5_COTA_OWNER_RECOVERY ||
        generation(owner) == owner->generation ||
        !companion_u5_s3_uart_adapter_enable_cota(owner->uart, true))
        return false;
    owner->generation = generation(owner);
    /* Invalidation discarded the old read; a fresh session must be able to
     * reconcile its snapshot before selecting another package. */
    owner->reader.state = U5_COTA_READER_IDLE;
    owner->state = U5_COTA_OWNER_HELLO;
    return true;
}
bool u5_cota_session_owner_bind_pair_record(u5_cota_session_owner_t *owner,
                                            u5_cota_pair_record_read_fn read_record,
                                            void *context) {
    if (owner == NULL || read_record == NULL || owner->state != U5_COTA_OWNER_HELLO ||
        owner->hello.established || owner->pair_authenticated || owner->pair_record_bound) {
        return false;
    }
    owner->pair_record_read = read_record;
    owner->pair_record_context = context;
    owner->pair_record_bound = true;
    return true;
}
bool u5_cota_session_owner_enable_pair_auth(u5_cota_session_owner_t *owner,
                                            const uint8_t session[U5_COTA_SESSION_BYTES],
                                            const uint8_t key_s3_to_u5[32],
                                            const uint8_t key_u5_to_s3[32]) {
    if (owner == NULL || session == NULL || key_s3_to_u5 == NULL || key_u5_to_s3 == NULL ||
        owner->state != U5_COTA_OWNER_ACTIVE || owner->pair_authenticated ||
        owner->pair_auth_stage != 2U || owner->incoming.sequence != 2U ||
        owner->incoming.response_length == 0U || owner->outgoing.pending ||
        owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE ||
        owner->reader.state != U5_COTA_READER_IDLE) {
        return false;
    }
    if (!u5_cota_request_init_auth(&owner->incoming, session, key_s3_to_u5, key_u5_to_s3) ||
        !u5_cota_tx_init_auth(&owner->outgoing, session, key_s3_to_u5, key_u5_to_s3)) {
        return false;
    }
    memcpy(owner->authenticated_session, session, sizeof(owner->authenticated_session));
    memcpy(owner->key_s3_to_u5, key_s3_to_u5, sizeof(owner->key_s3_to_u5));
    memcpy(owner->key_u5_to_s3, key_u5_to_s3, sizeof(owner->key_u5_to_s3));
    owner->pair_authenticated = true;
    return true;
}
static bool receive_frame(u5_cota_session_owner_t *owner, size_t length, uint32_t now_ms) {
    u5_cota_frame_t frame;
    if (length >= 3U && owner->wire[2] == 1U) {
        if (owner->pair_auth_cpa_request_length != 0U &&
            length == owner->pair_auth_cpa_request_length &&
            memcmp(owner->wire, owner->pair_auth_cpa_request, length) == 0) {
            return transmit(owner, owner->pair_auth_cpa_response,
                            owner->pair_auth_cpa_response_length);
        }
        if (owner->pair_auth_cpc_request_length != 0U &&
            length == owner->pair_auth_cpc_request_length &&
            memcmp(owner->wire, owner->pair_auth_cpc_request, length) == 0) {
            return transmit(owner, owner->pair_auth_cpd_response,
                            owner->pair_auth_cpd_response_length);
        }
        if (owner->pair_authenticated) {
            return false;
        }
    }
    if (!u5_cota_session_owner_decode(owner, owner->wire, length, &frame))
        return false;
    atomic_fetch_add_explicit(&owner->complete_frame_count, 1U, memory_order_relaxed);
    if (frame.operation == 1U) {
        if (frame.flags != 0U || length != sizeof(owner->hello_request))
            return false;
        bool duplicate = owner->hello_response_length != 0U &&
                         memcmp(owner->wire, owner->hello_request, length) == 0;
        if (owner->state == U5_COTA_OWNER_ACTIVE) {
            return duplicate &&
                   transmit(owner, owner->hello_response, owner->hello_response_length);
        }
        if (duplicate || !u5_cota_hello_responder_accept(
                             &owner->hello, owner->wire, length, owner->entropy, owner->context,
                             owner->hello_response, sizeof(owner->hello_response),
                             &owner->hello_response_length))
            return false;
        memcpy(owner->hello_request, owner->wire, length);
        if (!u5_cota_tx_init(&owner->outgoing, owner->hello.session) ||
            !u5_cota_request_init(&owner->incoming, owner->hello.session) ||
            !transmit(owner, owner->hello_response, owner->hello_response_length))
            return false;
        owner->state = U5_COTA_OWNER_ACTIVE;
        atomic_fetch_add_explicit(&owner->hello_accepted_count, 1U, memory_order_relaxed);
        return true;
    }
    if (owner->state != U5_COTA_OWNER_ACTIVE)
        return false;
    if (owner->pair_record_bound && !owner->pair_authenticated &&
        frame.operation != U5_COTA_OP_PAIR_AUTH) {
        return false;
    }
    if (frame.flags != 0U && owner->snapshot_response_length != 0U &&
        length == owner->snapshot_response_length &&
        memcmp(owner->wire, owner->snapshot_response, length) == 0) {
        return true;
    }
    if (frame.flags != 0U && frame.operation == 2U &&
        owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE) {
        if (owner->snapshot_state != U5_COTA_SNAPSHOT_WAIT ||
            !u5_cota_tx_receive(&owner->outgoing, owner->wire, length, now_ms) ||
            frame.transaction != owner->snapshot_transaction ||
            (frame.flags == 1U && frame.payload_length != 288U) ||
            (frame.flags == 3U && (frame.payload_length != 2U || frame.payload[0] < 1U ||
                                   frame.payload[0] > 5U || frame.payload[1] != 0U))) {
            return false;
        }
        memcpy(owner->snapshot_response, owner->wire, length);
        owner->snapshot_response_length = length;
        owner->snapshot_error = frame.flags == 3U ? frame.payload[0] : 0U;
        owner->snapshot_received_at_ms = now_ms;
        owner->snapshot_state = frame.flags == 1U ? U5_COTA_SNAPSHOT_READY : U5_COTA_SNAPSHOT_ERROR;
        return true;
    }
    if (frame.flags != 0U) {
        return u5_cota_reader_receive(&owner->reader, owner->wire, length, now_ms);
    }
    u5_cota_request_result_t result =
        u5_cota_request_receive(&owner->incoming, owner->wire, length);
    if (result == U5_COTA_REQUEST_NEW)
        owner->delivered = false;
    if (result == U5_COTA_REQUEST_REPLAY)
        return transmit(owner, owner->incoming.response, owner->incoming.response_length);
    if (result == U5_COTA_REQUEST_NEW && frame.operation == U5_COTA_OP_PAIR_AUTH) {
        u5_cota_pair_record_t record = {0};
        uint8_t response[42];
        if (!owner->pair_record_bound || owner->pair_record_read == NULL ||
            !owner->pair_record_read(owner->pair_record_context, &record) ||
            record.generation == 0U || !nonzero(record.pair_key, sizeof(record.pair_key)) ||
            !nonzero(record.s3_mac, sizeof(record.s3_mac)) ||
            !nonzero(record.u5_uid, sizeof(record.u5_uid))) {
            memset(&record, 0, sizeof(record));
            return false;
        }
        if (frame.sequence == 1U && owner->pair_auth_cpa_request_length == 0U &&
            frame.transaction == 0U && frame.payload_length == sizeof(response) &&
            memcmp(frame.payload, "CPA1", 4U) == 0 &&
            read_le32(frame.payload + 4U) == record.generation &&
            memcmp(frame.payload + 8U, record.s3_mac, sizeof(record.s3_mac)) == 0 &&
            memcmp(frame.payload + 14U, record.u5_uid, sizeof(record.u5_uid)) == 0 &&
            nonzero(frame.payload + 26U, 16U) &&
            owner->entropy(owner->context, owner->pair_auth_u5_nonce,
                           sizeof(owner->pair_auth_u5_nonce))) {
            memcpy(owner->pair_auth_s3_nonce, frame.payload + 26U,
                   sizeof(owner->pair_auth_s3_nonce));
            memcpy(owner->pair_auth_key, record.pair_key, sizeof(owner->pair_auth_key));
            owner->pair_auth_generation = record.generation;
            memcpy(owner->pair_auth_s3_mac, record.s3_mac, sizeof(record.s3_mac));
            memcpy(owner->pair_auth_u5_uid, record.u5_uid, sizeof(record.u5_uid));
            memcpy(response, "CPB1", 4U);
            write_le32(response + 4U, record.generation);
            memcpy(response + 8U, record.s3_mac, sizeof(record.s3_mac));
            memcpy(response + 14U, record.u5_uid, sizeof(record.u5_uid));
            memcpy(response + 26U, owner->pair_auth_u5_nonce, sizeof(owner->pair_auth_u5_nonce));
            owner->delivered = true;
            bool sent = u5_cota_session_owner_respond(owner, owner->incoming.request,
                                                      owner->incoming.request_length, 1U, response,
                                                      sizeof(response));
            if (sent && owner->incoming.request_length <= sizeof(owner->pair_auth_cpa_request) &&
                owner->incoming.response_length <= sizeof(owner->pair_auth_cpa_response)) {
                memcpy(owner->pair_auth_cpa_request, owner->incoming.request,
                       owner->incoming.request_length);
                owner->pair_auth_cpa_request_length = owner->incoming.request_length;
                memcpy(owner->pair_auth_cpa_response, owner->incoming.response,
                       owner->incoming.response_length);
                owner->pair_auth_cpa_response_length = owner->incoming.response_length;
                owner->pair_auth_stage = 1U;
            }
            memset(&record, 0, sizeof(record));
            memset(response, 0, sizeof(response));
            return sent;
        }
        uint8_t transcript[78], expected[32], session[16], rx_key[32], tx_key[32],
            response_proof[32];
        if (frame.sequence != 2U || owner->pair_auth_stage != 1U || frame.transaction != 0U ||
            frame.payload_length != 36U || memcmp(frame.payload, "CPC1", 4U) != 0 ||
            record.generation != owner->pair_auth_generation ||
            !equal_secret(record.pair_key, owner->pair_auth_key, sizeof(owner->pair_auth_key)) ||
            !equal_secret(record.s3_mac, owner->pair_auth_s3_mac, sizeof(record.s3_mac)) ||
            !equal_secret(record.u5_uid, owner->pair_auth_u5_uid, sizeof(record.u5_uid)) ||
            !u5_cota_auth_transcript(owner->hello.session, record.s3_mac, record.u5_uid,
                                     record.generation, owner->pair_auth_s3_nonce,
                                     owner->pair_auth_u5_nonce, 1U, 1U, transcript) ||
            !u5_cota_auth_proof(record.pair_key, true, transcript, expected) ||
            !equal_secret(frame.payload + 4U, expected, sizeof(expected)) ||
            !u5_cota_auth_proof(record.pair_key, false, transcript, response_proof) ||
            !u5_cota_auth_derive(record.pair_key, transcript, session, rx_key, tx_key)) {
            memset(&record, 0, sizeof(record));
            return false;
        }
        owner->delivered = true;
        uint8_t proof_payload[36];
        memcpy(proof_payload, "CPD1", 4U);
        memcpy(proof_payload + 4U, response_proof, sizeof(response_proof));
        bool sent = u5_cota_session_owner_respond(owner, owner->incoming.request,
                                                  owner->incoming.request_length, 1U, proof_payload,
                                                  sizeof(proof_payload));
        if (sent && owner->incoming.request_length <= sizeof(owner->pair_auth_cpc_request) &&
            owner->incoming.response_length <= sizeof(owner->pair_auth_cpd_response)) {
            memcpy(owner->pair_auth_cpc_request, owner->incoming.request,
                   owner->incoming.request_length);
            owner->pair_auth_cpc_request_length = owner->incoming.request_length;
            memcpy(owner->pair_auth_cpd_response, owner->incoming.response,
                   owner->incoming.response_length);
            owner->pair_auth_cpd_response_length = owner->incoming.response_length;
            owner->pair_auth_stage = 2U;
            sent = u5_cota_session_owner_enable_pair_auth(owner, session, rx_key, tx_key);
        }
        memset(&record, 0, sizeof(record));
        memset(transcript, 0, sizeof(transcript));
        memset(expected, 0, sizeof(expected));
        memset(session, 0, sizeof(session));
        memset(rx_key, 0, sizeof(rx_key));
        memset(tx_key, 0, sizeof(tx_key));
        memset(response_proof, 0, sizeof(response_proof));
        memset(proof_payload, 0, sizeof(proof_payload));
        memset(owner->pair_auth_key, 0, sizeof(owner->pair_auth_key));
        owner->pair_auth_generation = 0U;
        memset(owner->pair_auth_s3_mac, 0, sizeof(owner->pair_auth_s3_mac));
        memset(owner->pair_auth_u5_uid, 0, sizeof(owner->pair_auth_u5_uid));
        owner->pair_auth_stage = 0U;
        memset(owner->pair_auth_s3_nonce, 0, sizeof(owner->pair_auth_s3_nonce));
        memset(owner->pair_auth_u5_nonce, 0, sizeof(owner->pair_auth_u5_nonce));
        return sent;
    }
    if (result == U5_COTA_REQUEST_NEW && frame.operation == U5_COTA_OP_SESSION_PROBE) {
        static const uint8_t response[] = {'C', 'P', 'R', '1'};
        /* Session-only service: no read grant, boot facts or durable effects.
         * Complete through the common cache before publishing the response. */
        owner->delivered = true;
        return u5_cota_session_owner_respond(owner, owner->incoming.request,
                                             owner->incoming.request_length, 1U, response,
                                             sizeof(response));
    }
    return result == U5_COTA_REQUEST_NEW || result == U5_COTA_REQUEST_PENDING;
}
bool u5_cota_session_owner_select_read(u5_cota_session_owner_t *owner, uint32_t transaction,
                                       const uint8_t hash[32], uint32_t bytes) {
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE || hash == NULL ||
        (owner->pair_record_bound && !owner->pair_authenticated))
        return false;
    if (owner->reader.tx != NULL) {
        return owner->reader.tx == &owner->outgoing &&
               owner->reader.state != U5_COTA_READER_FAILED &&
               owner->reader.transaction == transaction && owner->reader.package_bytes == bytes &&
               memcmp(owner->reader.package_hash, hash, sizeof(owner->reader.package_hash)) == 0;
    }
    return u5_cota_reader_init(&owner->reader, &owner->outgoing, transaction, hash, bytes);
}
bool u5_cota_session_owner_read_start(u5_cota_session_owner_t *owner, uint32_t offset, size_t count,
                                      uint32_t timeout_ms) {
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE ||
        owner->reader.tx != &owner->outgoing || owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE)
        return false;
    bool started = u5_cota_reader_start(&owner->reader, offset, count, timeout_ms);
    return intact(owner) && started;
}
bool u5_cota_session_owner_read_take(u5_cota_session_owner_t *owner, uint8_t *out,
                                     size_t capacity) {
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE ||
        owner->reader.tx != &owner->outgoing)
        return false;
    return u5_cota_reader_take(&owner->reader, out, capacity);
}
bool u5_cota_session_owner_snapshot_start(u5_cota_session_owner_t *owner, uint32_t transaction,
                                          uint32_t timeout_ms) {
    u5_cota_frame_t frame;
    size_t length;
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE ||
        (owner->pair_record_bound && !owner->pair_authenticated) || timeout_ms == 0U ||
        timeout_ms > INT32_MAX || owner->outgoing.pending ||
        owner->outgoing.sequence == UINT32_MAX || owner->reader.state != U5_COTA_READER_IDLE ||
        owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE) {
        return false;
    }
    memset(&frame, 0, sizeof(frame));
    frame.operation = 2U;
    frame.transaction = transaction;
    frame.sequence = owner->outgoing.sequence + 1U;
    memcpy(frame.session,
           owner->pair_authenticated ? owner->authenticated_session : owner->hello.session,
           sizeof(frame.session));
    if (owner->pair_authenticated) {
        u5_cota_auth_frame_t auth = {.operation = frame.operation,
                                     .flags = frame.flags,
                                     .transaction = frame.transaction,
                                     .sequence = frame.sequence,
                                     .payload = frame.payload,
                                     .payload_length = frame.payload_length};
        memcpy(auth.session, frame.session, sizeof(auth.session));
        length = u5_cota_auth_encode(&auth, owner->key_u5_to_s3, U5_COTA_AUTH_U5_TO_S3, owner->wire,
                                     sizeof(owner->wire));
    } else {
        length = u5_cota_encode(&frame, owner->wire, sizeof(owner->wire));
    }
    if (length == 0U || !u5_cota_tx_start(&owner->outgoing, owner->wire, length, timeout_ms)) {
        return false;
    }
    /* A retry of the last accepted reply may still be in flight when the
     * next request starts. Keep its exact bytes for duplicate suppression.
     * Only the matching new reply can leave WAIT or set its observation time. */
    owner->snapshot_transaction = transaction;
    owner->snapshot_request_sequence = frame.sequence;
    owner->snapshot_received_at_ms = 0U;
    owner->snapshot_error = 0U;
    owner->snapshot_state = U5_COTA_SNAPSHOT_WAIT;
    return true;
}
bool u5_cota_session_owner_snapshot_take(u5_cota_session_owner_t *owner, uint32_t transaction,
                                         uint8_t *out, size_t capacity, size_t *length) {
    return u5_cota_session_owner_snapshot_take_provenance(owner, transaction, out, capacity, length,
                                                          NULL);
}
bool u5_cota_session_owner_snapshot_take_provenance(u5_cota_session_owner_t *owner,
                                                    uint32_t transaction, uint8_t *out,
                                                    size_t capacity, size_t *length,
                                                    u5_cota_snapshot_provenance_t *provenance) {
    u5_cota_frame_t frame;
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE || out == NULL || length == NULL ||
        transaction != owner->snapshot_transaction ||
        owner->snapshot_state != U5_COTA_SNAPSHOT_READY ||
        !u5_cota_session_owner_decode(owner, owner->snapshot_response,
                                      owner->snapshot_response_length, &frame) ||
        frame.operation != 2U || frame.flags != 1U || frame.transaction != transaction ||
        frame.sequence != owner->snapshot_request_sequence ||
        (provenance != NULL && owner->snapshot_received_at_ms == 0U) ||
        capacity < frame.payload_length) {
        return false;
    }
    memcpy(out, frame.payload, frame.payload_length);
    *length = frame.payload_length;
    if (provenance != NULL) {
        memcpy(provenance->session, frame.session, sizeof(provenance->session));
        provenance->request_sequence = frame.sequence;
        provenance->received_at_ms = owner->snapshot_received_at_ms;
    }
    owner->snapshot_state = U5_COTA_SNAPSHOT_IDLE;
    return true;
}
bool u5_cota_session_owner_snapshot_reject_take(u5_cota_session_owner_t *owner,
                                                uint32_t transaction, uint8_t *reason) {
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE || reason == NULL ||
        transaction != owner->snapshot_transaction ||
        owner->snapshot_state != U5_COTA_SNAPSHOT_ERROR || owner->snapshot_error < 1U ||
        owner->snapshot_error > 5U) {
        return false;
    }
    *reason = owner->snapshot_error;
    owner->snapshot_state = U5_COTA_SNAPSHOT_IDLE;
    return true;
}
static bool poll_read(u5_cota_session_owner_t *owner, uint32_t now_ms) {
    if (owner->reader.state != U5_COTA_READER_WAIT)
        return true;
    const uint8_t *wire = NULL;
    size_t length = 0U;
    u5_cota_tx_result_t next = u5_cota_reader_next(&owner->reader, now_ms, &wire, &length);
    if (next == U5_COTA_TX_RECONCILE) {
        u5_cota_session_owner_invalidate(owner);
        return false;
    }
    return next != U5_COTA_TX_SEND || transmit(owner, wire, length);
}
static bool poll_snapshot(u5_cota_session_owner_t *owner, uint32_t now_ms) {
    const uint8_t *wire = NULL;
    size_t length = 0U;
    u5_cota_tx_result_t next;
    if (owner->snapshot_state != U5_COTA_SNAPSHOT_WAIT) {
        return true;
    }
    next = u5_cota_tx_next(&owner->outgoing, now_ms, &wire, &length);
    if (next == U5_COTA_TX_RECONCILE || next == U5_COTA_TX_IDLE) {
        u5_cota_session_owner_invalidate(owner);
        return false;
    }
    return next != U5_COTA_TX_SEND || transmit(owner, wire, length);
}
bool u5_cota_session_owner_poll(u5_cota_session_owner_t *owner, uint32_t now_ms) {
    size_t length = 0U;
    if (!intact(owner))
        return false;
    (void)companion_u5_s3_uart_adapter_drain(owner->uart, now_ms, 256U);
    if (!intact(owner))
        return false;
    bool received = companion_u5_s3_uart_adapter_take_cota(owner->uart, owner->wire,
                                                           sizeof(owner->wire), &length);
    if (!intact(owner))
        return false;
    if (received && !receive_frame(owner, length, now_ms)) {
        u5_cota_session_owner_invalidate(owner);
        return false;
    }
    return intact(owner) && poll_read(owner, now_ms) && poll_snapshot(owner, now_ms) &&
           intact(owner);
}
bool u5_cota_session_owner_take(u5_cota_session_owner_t *owner, uint8_t *wire, size_t capacity,
                                size_t *length) {
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE || wire == NULL || length == NULL ||
        owner->delivered || owner->incoming.request_length == 0U ||
        owner->incoming.response_length != 0U || capacity < owner->incoming.request_length)
        return false;
    memcpy(wire, owner->incoming.request, owner->incoming.request_length);
    if (!intact(owner))
        return false;
    *length = owner->incoming.request_length;
    owner->delivered = true;
    return true;
}
bool u5_cota_session_owner_respond(u5_cota_session_owner_t *owner, const uint8_t *request,
                                   size_t request_length, uint8_t flags, const uint8_t *payload,
                                   size_t length) {
    u5_cota_frame_t frame;
    if (!intact(owner) || owner->state != U5_COTA_OWNER_ACTIVE || !owner->delivered ||
        request == NULL || request_length != owner->incoming.request_length ||
        owner->incoming.response_length != 0U || (flags != 1U && flags != 3U) ||
        length > U5_COTA_PAYLOAD_BYTES || (length != 0U && payload == NULL) ||
        memcmp(request, owner->incoming.request, request_length) != 0 ||
        !u5_cota_session_owner_decode(owner, request, request_length, &frame))
        return false;
    frame.flags = flags;
    frame.payload = payload;
    frame.payload_length = length;
    size_t encoded;
    if (owner->pair_authenticated) {
        u5_cota_auth_frame_t auth = {.operation = frame.operation,
                                     .flags = frame.flags,
                                     .transaction = frame.transaction,
                                     .sequence = frame.sequence,
                                     .payload = frame.payload,
                                     .payload_length = frame.payload_length};
        memcpy(auth.session, frame.session, sizeof(auth.session));
        encoded = u5_cota_auth_encode(&auth, owner->key_u5_to_s3, U5_COTA_AUTH_U5_TO_S3,
                                      owner->wire, sizeof(owner->wire));
    } else {
        encoded = u5_cota_encode(&frame, owner->wire, sizeof(owner->wire));
    }
    if (encoded == 0U || !u5_cota_request_finish(&owner->incoming, owner->wire, encoded))
        return false;
    return transmit(owner, owner->incoming.response, owner->incoming.response_length);
}
