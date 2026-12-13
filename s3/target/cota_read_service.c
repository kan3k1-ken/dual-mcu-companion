#include "cota_read_service.h"

#include <string.h>

enum { READ_MALFORMED = 1, READ_BINDING, READ_RANGE, READ_UNAVAILABLE, READ_IO };

static bool nonzero(const uint8_t *data, size_t bytes) {
    uint8_t bits = 0U;
    for (size_t i = 0U; i < bytes; ++i) {
        bits |= data[i];
    }
    return bits != 0U;
}

static uint32_t read_u32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8U) | ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static bool current(const companion_cota_read_service_t *service,
                    const companion_s3_cota_session_owner_t *owner) {
    uint8_t session[16];
    return (!service->authenticated_only || (owner->authenticated && !owner->legacy_session)) &&
           companion_s3_cota_session_owner_get_session(owner, session) &&
           memcmp(session, service->session, sizeof(session)) == 0;
}

void companion_cota_read_service_reset(companion_cota_read_service_t *service) {
    if (service != NULL) {
        const companion_cota_snapshot_producer_fn producer = service->snapshot_producer;
        void *const context = service->snapshot_context;
        const companion_cota_source_snapshot_producer_fn source_producer =
            service->source_snapshot_producer;
        void *const source_context = service->source_snapshot_context;
        const companion_cota_successor_snapshot_producer_fn successor_producer =
            service->successor_snapshot_producer;
        companion_cota_file_reader_close(&service->reader);
        mbedtls_sha256_free(&service->hash);
        memset(service, 0, sizeof(*service));
        service->snapshot_producer = producer;
        service->snapshot_context = context;
        service->source_snapshot_producer = source_producer;
        service->source_snapshot_context = source_context;
        service->successor_snapshot_producer = successor_producer;
    }
}

bool companion_cota_read_service_bind_snapshot(companion_cota_read_service_t *service,
                                               companion_cota_snapshot_producer_fn producer,
                                               void *context) {
    if (service == NULL || producer == NULL || service->state != COMPANION_COTA_READ_EMPTY) {
        return false;
    }
    service->snapshot_producer = producer;
    service->snapshot_context = context;
    return true;
}

bool companion_cota_read_service_bind_source_snapshot(
    companion_cota_read_service_t *service, companion_cota_source_snapshot_producer_fn producer,
    void *context) {
    if (service == NULL || producer == NULL || service->state != COMPANION_COTA_READ_EMPTY ||
        service->reader.file != NULL) {
        return false;
    }
    service->source_snapshot_producer = producer;
    service->source_snapshot_context = context;
    return true;
}

bool companion_cota_read_service_bind_successor_snapshot(
    companion_cota_read_service_t *service,
    companion_cota_successor_snapshot_producer_fn producer) {
    if (service == NULL || producer == NULL || service->state != COMPANION_COTA_READ_EMPTY ||
        service->successor_snapshot_producer != NULL) {
        return false;
    }
    service->successor_snapshot_producer = producer;
    return true;
}

bool companion_cota_read_service_select(companion_cota_read_service_t *service,
                                        companion_cota_file_store_t *store,
                                        companion_s3_cota_session_owner_t *owner,
                                        uint32_t transaction,
                                        const companion_cota_file_id_t *package) {
    uint8_t session[16];
    if (service == NULL || store == NULL || package == NULL || transaction == 0U ||
        service->state != COMPANION_COTA_READ_EMPTY || service->reader.file != NULL ||
        package->bytes <= 8192U || package->bytes > COMPANION_COTA_MAX_PACKAGE_BYTES ||
        !nonzero(package->sha256, sizeof(package->sha256)) ||
        !companion_s3_cota_session_owner_get_session(owner, session)) {
        return false;
    }
    if (!companion_cota_file_reader_open(store, package, &service->reader)) {
        return false;
    }
    mbedtls_sha256_init(&service->hash);
    if (mbedtls_sha256_starts(&service->hash, 0) != 0) {
        companion_cota_read_service_reset(service);
        return false;
    }
    service->package = *package;
    service->transaction = transaction;
    service->checked = 0U;
    service->last_error = COMPANION_COTA_READ_ERROR_NONE;
    service->failed_checked = 0U;
    memcpy(service->session, session, sizeof(session));
    service->state = COMPANION_COTA_READ_CHECKING;
    return true;
}

bool companion_cota_read_service_adopt_verified(companion_cota_read_service_t *service,
                                                companion_cota_file_reader_t *reader,
                                                companion_s3_cota_session_owner_t *owner,
                                                uint32_t transaction,
                                                const companion_cota_file_id_t *package) {
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
    if (service == NULL || reader == NULL || reader == &service->reader || reader->file == NULL ||
        package == NULL || package->bytes <= 8192U ||
        package->bytes > COMPANION_COTA_MAX_PACKAGE_BYTES || reader->bytes != package->bytes ||
        !nonzero(package->sha256, 32U) || transaction == 0U ||
        service->state != COMPANION_COTA_READ_EMPTY || service->reader.file != NULL ||
        service->snapshot_producer != NULL || service->source_snapshot_producer != NULL ||
        service->successor_snapshot_producer != NULL || owner == NULL || !owner->authenticated ||
        owner->legacy_session || !companion_s3_cota_session_owner_get_session(owner, session)) {
        return false;
    }
    service->reader = *reader;
    *reader = (companion_cota_file_reader_t){0};
    service->package = *package;
    service->transaction = transaction;
    service->checked = package->bytes;
    service->authenticated_only = true;
    memcpy(service->session, session, sizeof(session));
    service->state = COMPANION_COTA_READ_READY;
    return true;
}

static bool read_failed(companion_cota_read_service_t *service, companion_cota_read_error_t error) {
    const uint32_t checked = service->checked;
    companion_cota_read_service_reset(service);
    service->last_error = error;
    service->failed_checked = checked;
    return false;
}

bool companion_cota_read_service_step(companion_cota_read_service_t *service,
                                      const companion_s3_cota_session_owner_t *owner) {
    if (service == NULL || service->state == COMPANION_COTA_READ_EMPTY) {
        return false;
    }
    if (!current(service, owner)) {
        return read_failed(service, COMPANION_COTA_READ_ERROR_SESSION);
    }
    if (service->state == COMPANION_COTA_READ_READY) {
        return true;
    }
    const uint32_t remaining = service->package.bytes - service->checked;
    const size_t bytes = remaining > sizeof(service->data) ? sizeof(service->data) : remaining;
    if (!companion_cota_file_read(&service->reader, service->checked, service->data, bytes)) {
        return read_failed(service, COMPANION_COTA_READ_ERROR_IO);
    }
    if (mbedtls_sha256_update(&service->hash, service->data, bytes) != 0) {
        return read_failed(service, COMPANION_COTA_READ_ERROR_HASH_UPDATE);
    }
    service->checked += (uint32_t)bytes;
    if (service->checked == service->package.bytes) {
        uint8_t digest[32];
        if (mbedtls_sha256_finish(&service->hash, digest) != 0) {
            return read_failed(service, COMPANION_COTA_READ_ERROR_HASH_FINISH);
        }
        if (memcmp(digest, service->package.sha256, sizeof(digest)) != 0) {
            return read_failed(service, COMPANION_COTA_READ_ERROR_HASH_MISMATCH);
        }
        mbedtls_sha256_free(&service->hash);
        service->state = COMPANION_COTA_READ_READY;
    }
    return true;
}

static bool error_response(companion_cota_read_service_t *service, uint8_t code, uint8_t *flags,
                           size_t *length) {
    memset(service->data, 0, sizeof(service->data));
    service->data[0] = code;
    *flags = 3U;
    *length = 2U;
    return true;
}

bool companion_cota_read_service_handle(companion_cota_read_service_t *service,
                                        const companion_s3_cota_frame_t *request, uint8_t *flags,
                                        size_t *length) {
    if (service == NULL || request == NULL || flags == NULL || length == NULL ||
        request->operation != COMPANION_S3_COTA_OP_PACKAGE_READ || request->flags != 0U ||
        request->transaction == 0U || request->sequence == 0U ||
        !nonzero(request->session, sizeof(request->session))) {
        return false;
    }
    if (request->payload == NULL || request->payload_length != 44U || request->payload[42] != 0U ||
        request->payload[43] != 0U || !nonzero(request->payload, 32U)) {
        return error_response(service, READ_MALFORMED, flags, length);
    }
    const uint32_t bytes = read_u32(request->payload + 32U);
    const uint32_t offset = read_u32(request->payload + 36U);
    const size_t count = (size_t)request->payload[40] | ((size_t)request->payload[41] << 8U);
    if (bytes <= 8192U || bytes > COMPANION_COTA_MAX_PACKAGE_BYTES || offset >= bytes ||
        count == 0U || count > sizeof(service->data) || count > bytes - offset) {
        return error_response(service, READ_RANGE, flags, length);
    }
    if (service->state != COMPANION_COTA_READ_READY || service->reader.file == NULL) {
        return error_response(service, READ_UNAVAILABLE, flags, length);
    }
    if (request->transaction != service->transaction || bytes != service->package.bytes ||
        memcmp(request->session, service->session, sizeof(service->session)) != 0 ||
        memcmp(request->payload, service->package.sha256, sizeof(service->package.sha256)) != 0) {
        return error_response(service, READ_BINDING, flags, length);
    }
    if (!companion_cota_file_read(&service->reader, offset, service->data, count)) {
        // Keep the copied request intact for the session-owner exact response.
        companion_cota_file_reader_close(&service->reader);
        service->state = COMPANION_COTA_READ_EMPTY;
        return error_response(service, READ_IO, flags, length);
    }
    *flags = 1U;
    *length = count;
    return true;
}

bool companion_cota_read_service_poll(companion_cota_read_service_t *service,
                                      companion_s3_cota_session_owner_t *owner) {
    size_t request_length = 0U, response_length = 0U;
    uint8_t flags = 0U;
    companion_s3_cota_frame_t request;
    if (service == NULL || owner == NULL) {
        return false;
    }
    if (service->state != COMPANION_COTA_READ_EMPTY && !current(service, owner)) {
        companion_cota_read_service_reset(service);
    }
    if (!companion_s3_cota_session_owner_take_request(owner, service->wire, sizeof(service->wire),
                                                      &request_length)) {
        return !companion_s3_cota_session_owner_needs_recovery(owner);
    }
    if (!companion_s3_cota_decode(service->wire, request_length, &request)) {
        companion_s3_cota_session_owner_invalidate(owner);
        companion_cota_read_service_reset(service);
        return false;
    }
    if (request.operation == COMPANION_S3_COTA_OP_PACKAGE_READ) {
        if (!companion_cota_read_service_handle(service, &request, &flags, &response_length)) {
            companion_s3_cota_session_owner_invalidate(owner);
            companion_cota_read_service_reset(service);
            return false;
        }
    } else if (request.operation == COMPANION_S3_COTA_OP_SNAPSHOT && request.flags == 0U &&
               request.sequence != 0U && request.transaction == 0U) {
        const uint16_t source_flags = COMPANION_S3_COTA_SNAPSHOT_FLAG_VALID |
                                      COMPANION_S3_COTA_SNAPSHOT_FLAG_CONFIRMED |
                                      COMPANION_S3_COTA_SNAPSHOT_FLAG_TRUST_PRESENT;
        uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
        companion_s3_cota_snapshot_t snapshot;
        if (!companion_s3_cota_session_owner_get_session(owner, session) ||
            memcmp(request.session, session, sizeof(session)) != 0) {
            companion_s3_cota_session_owner_invalidate(owner);
            companion_cota_read_service_reset(service);
            return false;
        }
        if (request.payload_length != 0U) {
            error_response(service, READ_MALFORMED, &flags, &response_length);
        } else if (service->state != COMPANION_COTA_READ_EMPTY || service->reader.file != NULL ||
                   service->source_snapshot_producer == NULL) {
            error_response(service, READ_UNAVAILABLE, &flags, &response_length);
        } else if (!service->source_snapshot_producer(service->source_snapshot_context,
                                                      &snapshot)) {
            error_response(service, READ_UNAVAILABLE, &flags, &response_length);
        } else if (snapshot.flags != source_flags || snapshot.candidate_running ||
                   snapshot.trial_attempts != 0U || snapshot.active_transaction != 0U ||
                   nonzero(snapshot.active_package_sha256,
                           sizeof(snapshot.active_package_sha256)) ||
                   (snapshot.flags & COMPANION_S3_COTA_SNAPSHOT_FLAG_DECISION_PRESENT) != 0U ||
                   nonzero(snapshot.durable_decision_sha256,
                           sizeof(snapshot.durable_decision_sha256))) {
            error_response(service, READ_BINDING, &flags, &response_length);
        } else if (!companion_s3_cota_snapshot_encode(&snapshot, service->data,
                                                      sizeof(service->data), &response_length)) {
            error_response(service, READ_UNAVAILABLE, &flags, &response_length);
        } else {
            flags = 1U;
        }
    } else if (request.operation == COMPANION_S3_COTA_OP_SNAPSHOT && request.flags == 0U &&
               request.transaction != 0U && request.sequence != 0U) {
        uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
        companion_s3_cota_snapshot_t snapshot;
        if (!companion_s3_cota_session_owner_get_session(owner, session) ||
            memcmp(request.session, session, sizeof(session)) != 0) {
            companion_s3_cota_session_owner_invalidate(owner);
            companion_cota_read_service_reset(service);
            return false;
        }
        if (request.payload_length != 0U) {
            error_response(service, READ_MALFORMED, &flags, &response_length);
        } else if (request.transaction != service->transaction &&
                   service->successor_snapshot_producer != NULL && owner->authenticated &&
                   !owner->legacy_session &&
                   service->successor_snapshot_producer(request.transaction, &snapshot)) {
            if (snapshot.active_transaction != request.transaction ||
                !companion_s3_cota_snapshot_encode(&snapshot, service->data, sizeof(service->data),
                                                   &response_length)) {
                error_response(service, READ_BINDING, &flags, &response_length);
            } else {
                flags = 1U;
            }
        } else if (service->state != COMPANION_COTA_READ_READY ||
                   service->snapshot_producer == NULL) {
            error_response(service, READ_UNAVAILABLE, &flags, &response_length);
        } else if (request.transaction != service->transaction) {
            error_response(service, READ_BINDING, &flags, &response_length);
        } else if (!service->snapshot_producer(service->snapshot_context, &snapshot)) {
            error_response(service, READ_UNAVAILABLE, &flags, &response_length);
        } else if (snapshot.active_transaction != request.transaction ||
                   memcmp(snapshot.active_package_sha256, service->package.sha256,
                          sizeof(service->package.sha256)) != 0) {
            error_response(service, READ_BINDING, &flags, &response_length);
        } else if (!companion_s3_cota_snapshot_encode(&snapshot, service->data,
                                                      sizeof(service->data), &response_length)) {
            error_response(service, READ_UNAVAILABLE, &flags, &response_length);
        } else {
            flags = 1U;
        }
    } else {
        companion_s3_cota_session_owner_invalidate(owner);
        companion_cota_read_service_reset(service);
        return false;
    }
    if (!companion_s3_cota_session_owner_respond(owner, service->wire, request_length, flags,
                                                 service->data, response_length)) {
        companion_s3_cota_session_owner_invalidate(owner);
        companion_cota_read_service_reset(service);
        return false;
    }
    return true;
}
