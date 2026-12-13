#include "cota_read_service.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t sent[COMPANION_S3_COTA_FRAME_BYTES];
    size_t sent_length;
    unsigned producer_calls;
    unsigned source_producer_calls;
    bool unavailable;
    bool source_unavailable;
    companion_s3_cota_snapshot_t snapshot;
    companion_s3_cota_snapshot_t source_snapshot;
} fixture_t;

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

bool companion_cota_file_reader_open(companion_cota_file_store_t *store,
                                     const companion_cota_file_id_t *id,
                                     companion_cota_file_reader_t *reader) {
    (void)store;
    (void)id;
    (void)reader;
    return false;
}
bool companion_cota_file_read(void *context, uint32_t offset, uint8_t *out, size_t bytes) {
    companion_cota_file_reader_t *reader = context;
    return reader->file != NULL && offset <= reader->bytes && bytes <= reader->bytes - offset &&
           fseek(reader->file, (long)offset, SEEK_SET) == 0 &&
           fread(out, 1U, bytes, reader->file) == bytes;
}
void companion_cota_file_reader_close(companion_cota_file_reader_t *reader) {
    if (reader->file != NULL)
        fclose(reader->file);
    *reader = (companion_cota_file_reader_t){0};
}

static bool entropy(void *context, uint8_t *bytes, size_t length) {
    (void)context;
    memset(bytes, 0x21, length);
    return true;
}
static bool clock_now(void *context, uint32_t *now_ms) {
    (void)context;
    *now_ms = 100U;
    return true;
}
static bool derive(void *context, const uint8_t s3_nonce[16], const uint8_t u5_nonce[16],
                   uint8_t session[16]) {
    (void)context;
    (void)s3_nonce;
    (void)u5_nonce;
    memset(session, 0xa4, 16U);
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
static bool produce(void *context, companion_s3_cota_snapshot_t *snapshot) {
    fixture_t *fixture = context;
    fixture->producer_calls++;
    if (fixture->unavailable) {
        return false;
    }
    *snapshot = fixture->snapshot;
    return true;
}

static bool produce_source(void *context, companion_s3_cota_snapshot_t *snapshot) {
    fixture_t *fixture = context;
    fixture->source_producer_calls++;
    if (fixture->source_unavailable) {
        return false;
    }
    *snapshot = fixture->source_snapshot;
    return true;
}

static bool setup(fixture_t *fixture, companion_s3_cota_session_owner_t *owner,
                  companion_cota_read_service_t *service) {
    const companion_s3_cota_session_config_t config = {
        .entropy = entropy,
        .clock = clock_now,
        .derive_session = derive,
        .send = send_frame,
        .context = fixture,
        .timeout_ms = 100U,
    };
    companion_s3_cota_frame_t hello;
    companion_s3_cota_frame_t response = {0};
    uint8_t payload[33] = {1U};
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    if (!companion_s3_cota_session_owner_init(owner, &config) ||
        !companion_s3_cota_session_owner_begin(owner) ||
        !companion_s3_cota_decode(fixture->sent, fixture->sent_length, &hello)) {
        return false;
    }
    memcpy(payload + 1U, hello.payload + 1U, 16U);
    memset(payload + 17U, 0x34, 16U);
    response.operation = COMPANION_S3_COTA_OP_HELLO;
    response.flags = 1U;
    response.sequence = hello.sequence;
    response.payload = payload;
    response.payload_length = sizeof(payload);
    length = companion_s3_cota_encode(&response, wire, sizeof(wire));
    if (length == 0U || !companion_s3_cota_session_owner_receive(owner, wire, length) ||
        !companion_cota_read_service_bind_snapshot(service, produce, fixture) ||
        !companion_cota_read_service_bind_source_snapshot(service, produce_source, fixture) ||
        !companion_s3_cota_session_owner_get_session(owner, service->session)) {
        return false;
    }
    service->state = COMPANION_COTA_READ_READY;
    service->transaction = 0x11223344U;
    memset(service->package.sha256, 0x41, 32U);
    fixture->snapshot = (companion_s3_cota_snapshot_t){
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE,
        .boot_slot = 1U,
        .security_counter = 9U,
        .rollback_floor = 4U,
        .trust_epoch = 3U,
        .active_transaction = service->transaction,
        .observed_timestamp_ms = 1234U,
        .hardware = "ESP32-S3-N16R8",
        .version = "1.0.1",
    };
    memset(fixture->snapshot.image_sha256, 0x11, 32U);
    memset(fixture->snapshot.trust_sha256, 0x22, 32U);
    memset(fixture->snapshot.active_package_sha256, 0x41, 32U);
    memset(fixture->snapshot.durable_decision_sha256, 0x33, 32U);
    fixture->source_snapshot = (companion_s3_cota_snapshot_t){
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
        .boot_slot = 0U,
        .security_counter = 9U,
        .rollback_floor = 9U,
        .trust_epoch = 3U,
        .observed_timestamp_ms = 1234U,
        .hardware = "ESP32-S3-N16R8",
        .version = "e463495",
    };
    memset(fixture->source_snapshot.image_sha256, 0x12, 32U);
    memset(fixture->source_snapshot.trust_sha256, 0x23, 32U);
    return true;
}

static bool request(fixture_t *fixture, companion_s3_cota_session_owner_t *owner,
                    companion_cota_read_service_t *service, uint32_t sequence, uint32_t transaction,
                    const uint8_t *payload, size_t payload_length, uint8_t expected_flags,
                    uint8_t expected_error) {
    companion_s3_cota_frame_t frame = {
        .operation = COMPANION_S3_COTA_OP_SNAPSHOT,
        .transaction = transaction,
        .sequence = sequence,
        .payload = payload,
        .payload_length = payload_length,
    };
    companion_s3_cota_frame_t response;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    memcpy(frame.session, service->session, sizeof(frame.session));
    length = companion_s3_cota_encode(&frame, wire, sizeof(wire));
    if (length == 0U || !companion_s3_cota_session_owner_receive(owner, wire, length) ||
        !companion_cota_read_service_poll(service, owner) ||
        !companion_s3_cota_decode(fixture->sent, fixture->sent_length, &response)) {
        return false;
    }
    return response.operation == COMPANION_S3_COTA_OP_SNAPSHOT &&
           response.transaction == transaction && response.sequence == sequence &&
           response.flags == expected_flags &&
           (expected_flags == 1U
                ? response.payload_length == COMPANION_S3_COTA_SNAPSHOT_BYTES
                : response.payload_length == 2U && response.payload[0] == expected_error &&
                      response.payload[1] == 0U);
}

static bool source_request(fixture_t *fixture, companion_s3_cota_session_owner_t *owner,
                           companion_cota_read_service_t *service, uint32_t sequence,
                           const uint8_t *payload, size_t payload_length, uint8_t expected_flags,
                           uint8_t expected_error) {
    companion_s3_cota_frame_t frame = {
        .operation = COMPANION_S3_COTA_OP_SNAPSHOT,
        .transaction = 0U,
        .sequence = sequence,
        .payload = payload,
        .payload_length = payload_length,
    };
    companion_s3_cota_frame_t response;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    size_t length;
    memcpy(frame.session, service->session, sizeof(frame.session));
    length = companion_s3_cota_encode(&frame, wire, sizeof(wire));
    if (length == 0U || !companion_s3_cota_session_owner_receive(owner, wire, length) ||
        !companion_cota_read_service_poll(service, owner) ||
        !companion_s3_cota_decode(fixture->sent, fixture->sent_length, &response)) {
        return false;
    }
    if (response.operation != COMPANION_S3_COTA_OP_SNAPSHOT || response.transaction != 0U ||
        response.sequence != sequence || response.flags != expected_flags) {
        return false;
    }
    if (expected_flags == 1U) {
        companion_s3_cota_snapshot_t snapshot;
        return companion_s3_cota_snapshot_decode(response.payload, response.payload_length,
                                                 &snapshot) &&
               snapshot.flags == (COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                                  COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                  COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT) &&
               snapshot.active_transaction == 0U && snapshot.trial_attempts == 0U &&
               !snapshot.candidate_running;
    }
    return response.payload_length == 2U && response.payload[0] == expected_error &&
           response.payload[1] == 0U;
}

static bool produce_successor(uint32_t transaction, companion_s3_cota_snapshot_t *snapshot) {
    if (transaction != 19U) {
        return false;
    }
    *snapshot = (companion_s3_cota_snapshot_t){
        .flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID | COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING |
                 COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT,
        .boot_slot = 1U,
        .trial_attempts = 1U,
        .candidate_running = true,
        .security_counter = 4U,
        .rollback_floor = 3U,
        .trust_epoch = 1U,
        .active_transaction = transaction,
        .observed_timestamp_ms = 42U,
        .hardware = "ESP32-S3-N16R8",
        .version = "s3-candidate",
    };
    memset(snapshot->active_package_sha256, 0x42, 32U);
    memset(snapshot->image_sha256, 0x43, 32U);
    memset(snapshot->trust_sha256, 0x44, 32U);
    return true;
}

static void test_successor_snapshot(void) {
    fixture_t fixture = {0};
    companion_s3_cota_session_owner_t owner;
    companion_cota_read_service_t service = {0};
    CHECK(setup(&fixture, &owner, &service));
    const uint32_t predecessor = service.transaction;
    service.state = COMPANION_COTA_READ_EMPTY;
    CHECK(companion_cota_read_service_bind_successor_snapshot(&service, produce_successor));
    service.state = COMPANION_COTA_READ_READY;
    CHECK(request(&fixture, &owner, &service, 1U, 19U, NULL, 0U, 3U, 2U));
    owner.legacy_session = false;
    owner.authenticated = true;
    memset(owner.auth_rx_key, 0x44, sizeof(owner.auth_rx_key));
    memset(owner.auth_tx_key, 0x55, sizeof(owner.auth_tx_key));
    s3_cota_auth_frame_t query = {.operation = COMPANION_S3_COTA_OP_SNAPSHOT};
    memcpy(query.session, owner.session, sizeof(query.session));
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    for (uint32_t tx = 19U; tx <= 20U; ++tx) {
        query.transaction = tx;
        query.sequence = owner.incoming_next_sequence;
        const size_t length = s3_cota_auth_encode(&query, owner.auth_rx_key, S3_COTA_AUTH_U5_TO_S3,
                                                   wire, sizeof(wire));
        CHECK(length != 0U && companion_s3_cota_session_owner_receive(&owner, wire, length));
        CHECK(companion_cota_read_service_poll(&service, &owner));
        s3_cota_auth_frame_t reply = {0};
        CHECK(s3_cota_auth_decode(fixture.sent, fixture.sent_length, owner.auth_tx_key,
                                  S3_COTA_AUTH_S3_TO_U5, owner.session, &reply));
        CHECK(reply.transaction == tx);
        if (tx == 19U) {
            companion_s3_cota_snapshot_t snapshot = {0};
            CHECK(reply.flags == 1U &&
                  companion_s3_cota_snapshot_decode(reply.payload, reply.payload_length, &snapshot));
            CHECK(snapshot.active_transaction == tx && snapshot.candidate_running &&
                  snapshot.active_package_sha256[0] == 0x42U);
        } else {
            CHECK(reply.flags == 3U && reply.payload_length == 2U && reply.payload[0] == 2U);
        }
    }
    CHECK(service.state == COMPANION_COTA_READ_READY && service.transaction == predecessor);
}

static void test_adopt_verified(void) {
    fixture_t fixture = {0};
    companion_s3_cota_session_owner_t owner;
    companion_cota_read_service_t ordinary = {0}, successor = {0};
    companion_cota_file_id_t id = {.bytes = 9000U};
    companion_cota_file_reader_t reader = {.file = tmpfile(), .bytes = id.bytes};
    if (reader.file == NULL) {
        CHECK(reader.file != NULL);
        return;
    }
    static const uint8_t first_chunk[] = {0x12U, 0x34U};
    CHECK(fwrite(first_chunk, 1U, sizeof(first_chunk), reader.file) == sizeof(first_chunk));
    CHECK(setup(&fixture, &owner, &ordinary));
    ordinary.state = COMPANION_COTA_READ_EMPTY;
    memset(id.sha256, 0x42, sizeof(id.sha256));
    uint32_t transaction = 19U;
    FILE *const verified_file = reader.file;
    CHECK(
        !companion_cota_read_service_adopt_verified(&successor, &reader, &owner, transaction, &id));
    CHECK(reader.file == verified_file && successor.reader.file == NULL);
    owner.legacy_session = false;
    owner.authenticated = true;
    memset(owner.auth_rx_key, 0x44, sizeof(owner.auth_rx_key));
    memset(owner.auth_tx_key, 0x55, sizeof(owner.auth_tx_key));
    CHECK(
        !companion_cota_read_service_adopt_verified(&ordinary, &reader, &owner, transaction, &id));
    CHECK(
        companion_cota_read_service_adopt_verified(&successor, &reader, &owner, transaction, &id));
    CHECK(reader.file == NULL && successor.reader.file == verified_file &&
          successor.state == COMPANION_COTA_READ_READY && successor.authenticated_only &&
          ordinary.state == COMPANION_COTA_READ_EMPTY);

    uint8_t data[44U] = {0}, wire[COMPANION_S3_COTA_FRAME_BYTES];
    memcpy(data, id.sha256, 32U);
    data[32U] = (uint8_t)id.bytes;
    data[33U] = (uint8_t)(id.bytes >> 8U);
    data[40U] = sizeof(first_chunk);
    s3_cota_auth_frame_t request = {
        .operation = COMPANION_S3_COTA_OP_PACKAGE_READ,
        .transaction = transaction,
        .payload = data,
        .payload_length = sizeof(data),
    };
    memcpy(request.session, owner.session, sizeof(request.session));
    size_t length = 0U;
    for (unsigned variant = 0U; variant < 3U; ++variant) {
        request.sequence = variant + 1U;
        request.transaction = variant == 1U ? transaction + 1U : transaction;
        data[0] = variant == 0U ? 0x43U : id.sha256[0];
        length = s3_cota_auth_encode(&request, owner.auth_rx_key, S3_COTA_AUTH_U5_TO_S3, wire,
                                     sizeof(wire));
        CHECK(length != 0U && companion_s3_cota_session_owner_receive(&owner, wire, length));
        CHECK(companion_cota_read_service_poll(&successor, &owner));
        s3_cota_auth_frame_t reply = {0};
        CHECK(s3_cota_auth_decode(fixture.sent, fixture.sent_length, owner.auth_tx_key,
                                  S3_COTA_AUTH_S3_TO_U5, owner.session, &reply));
        if (reply.payload == NULL)
            break;
        if (variant == 2U) {
            CHECK(reply.flags == 1U && reply.payload_length == sizeof(first_chunk) &&
                  memcmp(reply.payload, first_chunk, sizeof(first_chunk)) == 0);
        } else {
            CHECK(reply.flags == 3U && reply.payload_length == 2U && reply.payload[0] == 2U);
        }
    }
    companion_s3_cota_session_owner_invalidate(&owner);
    CHECK(!companion_cota_read_service_poll(&successor, &owner));
    fixture.sent_length = 0U;
    CHECK(!companion_s3_cota_session_owner_receive(&owner, wire, length) &&
          fixture.sent_length == 0U && successor.reader.file == NULL &&
          successor.state == COMPANION_COTA_READ_EMPTY);
    companion_cota_file_reader_close(&reader);
}

int main(void) {
    test_successor_snapshot();
    fixture_t fixture = {0};
    companion_s3_cota_session_owner_t owner;
    companion_cota_read_service_t service = {0};
    const uint8_t extra = 0x55U;
    CHECK(setup(&fixture, &owner, &service));
    service.state = COMPANION_COTA_READ_EMPTY;
    CHECK(source_request(&fixture, &owner, &service, 1U, NULL, 0U, 1U, 0U));
    CHECK(fixture.source_producer_calls == 1U);
    service.state = COMPANION_COTA_READ_READY;
    CHECK(source_request(&fixture, &owner, &service, 2U, NULL, 0U, 3U, 4U));
    CHECK(fixture.source_producer_calls == 1U);
    service.state = COMPANION_COTA_READ_EMPTY;
    fixture.source_snapshot.flags |= COMPANION_S3_COTA_SNAPSHOT_FLAG_ACTIVE;
    fixture.source_snapshot.active_transaction = 7U;
    memset(fixture.source_snapshot.active_package_sha256, 0x77, 32U);
    CHECK(source_request(&fixture, &owner, &service, 3U, NULL, 0U, 3U, 2U));
    CHECK(fixture.source_producer_calls == 2U);
    fixture.source_snapshot.flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                                    COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                    COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
    fixture.source_snapshot.active_transaction = 0U;
    memset(fixture.source_snapshot.active_package_sha256, 0, 32U);
    fixture.source_unavailable = true;
    CHECK(source_request(&fixture, &owner, &service, 4U, NULL, 0U, 3U, 4U));
    CHECK(fixture.source_producer_calls == 3U);
    fixture.source_unavailable = false;
    CHECK(source_request(&fixture, &owner, &service, 5U, &extra, 1U, 3U, 1U));
    CHECK(fixture.source_producer_calls == 3U);
    service.state = COMPANION_COTA_READ_READY;
    CHECK(request(&fixture, &owner, &service, 6U, service.transaction, NULL, 0U, 1U, 0U));
    CHECK(fixture.producer_calls == 1U);
    service.state = COMPANION_COTA_READ_CHECKING;
    CHECK(request(&fixture, &owner, &service, 7U, service.transaction, NULL, 0U, 3U, 4U));
    CHECK(fixture.producer_calls == 1U);
    service.state = COMPANION_COTA_READ_READY;
    CHECK(request(&fixture, &owner, &service, 8U, service.transaction, &extra, 1U, 3U, 1U));
    CHECK(fixture.producer_calls == 1U);
    CHECK(request(&fixture, &owner, &service, 9U, service.transaction + 1U, NULL, 0U, 3U, 2U));
    CHECK(fixture.producer_calls == 1U);
    fixture.snapshot.active_transaction++;
    CHECK(request(&fixture, &owner, &service, 10U, service.transaction, NULL, 0U, 3U, 2U));
    CHECK(fixture.producer_calls == 2U);
    fixture.snapshot.active_transaction = service.transaction;
    fixture.unavailable = true;
    CHECK(request(&fixture, &owner, &service, 11U, service.transaction, NULL, 0U, 3U, 4U));
    CHECK(fixture.producer_calls == 3U);
    test_adopt_verified();
    CHECK(request(&fixture, &owner, &service, 11U, service.transaction, NULL, 0U, 3U, 4U));
    CHECK(fixture.producer_calls == 3U);
    if (failures != 0) {
        fprintf(stderr, "S3 COTA read service: %d failures\n", failures);
        return 1;
    }
    puts("S3 COTA read service: PASS");
    return 0;
}
