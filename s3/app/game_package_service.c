#include "game_package_service.h"

#include <stddef.h>

static void put_u32_le(uint8_t *bytes, size_t offset, uint32_t value) {
    bytes[offset] = (uint8_t)value;
    bytes[offset + 1U] = (uint8_t)(value >> 8U);
    bytes[offset + 2U] = (uint8_t)(value >> 16U);
    bytes[offset + 3U] = (uint8_t)(value >> 24U);
}

static bool request_is_newer(uint32_t request_id, uint32_t last_request_id) {
    uint32_t distance = request_id - last_request_id;

    return (distance != 0U) && (distance < 0x7FFFFFFFUL);
}

static bool request_is_future(uint32_t expires_at_ms, uint32_t now_ms) {
    uint32_t distance = expires_at_ms - now_ms;

    return (distance != 0U) && (distance < 0x7FFFFFFFUL);
}

static bool request_sizes_fit_manifest(size_t program_size, size_t asset_size) {
    if ((program_size > (size_t)UINT32_MAX) || (asset_size > (size_t)UINT32_MAX)) {
        return false;
    }
    return asset_size <= ((size_t)UINT32_MAX - program_size);
}

static companion_s3_game_result_t result(companion_s3_game_reason_t reason,
                                         companion_game_status_t package_status,
                                         uint32_t frames_emitted, bool accepted) {
    companion_s3_game_result_t value = {
        .accepted = accepted,
        .reason = reason,
        .package_status = package_status,
        .frames_emitted = frames_emitted,
    };
    return value;
}

static bool emit_frame(companion_s3_game_package_service_t *service, companion_game_frame_t *frame,
                       uint32_t *frames_emitted) {
    uint8_t bytes[COMPANION_GAME_FRAME_SIZE];

    if ((service == NULL) || (frame == NULL) || (frames_emitted == NULL) ||
        (service->sink == NULL) ||
        (companion_game_frame_encode(frame, bytes, sizeof(bytes)) == 0U)) {
        return false;
    }
    if (!service->sink(service->sink_context, bytes, sizeof(bytes), frame->request_id)) {
        return false;
    }
    ++(*frames_emitted);
    ++service->next_sequence;
    return true;
}

static void fill_frame_header(const companion_s3_game_request_t *request,
                              companion_game_frame_t *frame, companion_game_frame_type_t type,
                              uint32_t sequence) {
    *frame = (companion_game_frame_t){0};
    frame->type = type;
    frame->sequence = sequence;
    frame->request_id = request->request_id;
    frame->package_id = request->package_id;
    frame->package_version = request->package_version;
}

static void build_begin_payload(const companion_s3_game_request_t *request,
                                companion_game_frame_t *frame) {
    put_u32_le(frame->payload, 0U, (uint32_t)request->program_size);
    put_u32_le(frame->payload, 4U, (uint32_t)request->asset_size);
    put_u32_le(frame->payload, 8U, request->capability_mask);
    put_u32_le(frame->payload, 12U, request->max_entities);
    put_u32_le(frame->payload, 16U, request->max_fps);
    put_u32_le(frame->payload, 20U, request->memory_budget_bytes);
    put_u32_le(frame->payload, 24U, request->expires_at_ms);
    put_u32_le(frame->payload, 28U, COMPANION_GAME_PACKAGE_VERSION);
    frame->payload_length = 32U;
}

static void build_commit_payload(const companion_s3_game_request_t *request,
                                 companion_game_frame_t *frame) {
    size_t index;

    frame->payload_length = COMPANION_GAME_DIGEST_SIZE;
    for (index = 0U; index < COMPANION_GAME_DIGEST_SIZE; ++index) {
        frame->payload[index] = request->content_digest[index];
    }
}

static bool emit_data_chunks(companion_s3_game_package_service_t *service,
                             const companion_s3_game_request_t *request, const uint8_t *program,
                             size_t program_size, const uint8_t *assets, size_t asset_size,
                             uint32_t *frames_emitted) {
    size_t offset = 0U;
    size_t total_size = program_size + asset_size;

    while (offset < total_size) {
        companion_game_frame_t frame;
        size_t chunk_size = total_size - offset;
        size_t index;

        if (chunk_size > COMPANION_GAME_FRAME_PAYLOAD_CAPACITY) {
            chunk_size = COMPANION_GAME_FRAME_PAYLOAD_CAPACITY;
        }
        fill_frame_header(request, &frame, COMPANION_GAME_FRAME_INSTALL_CHUNK,
                          service->next_sequence);
        frame.offset = (uint32_t)offset;
        frame.payload_length = (uint8_t)chunk_size;
        for (index = 0U; index < chunk_size; ++index) {
            size_t source_offset = offset + index;
            frame.payload[index] = (source_offset < program_size)
                                       ? program[source_offset]
                                       : assets[source_offset - program_size];
        }
        if (!emit_frame(service, &frame, frames_emitted)) {
            return false;
        }
        offset += chunk_size;
    }
    return true;
}

bool companion_s3_game_package_service_init(companion_s3_game_package_service_t *service,
                                            companion_s3_game_frame_sink_fn sink,
                                            void *sink_context,
                                            const companion_game_limits_t *limits) {
    if ((service == NULL) || (sink == NULL) || (limits == NULL) ||
        (limits->max_program_bytes == 0U) || (limits->max_asset_bytes == 0U) ||
        (limits->max_entities == 0U) || (limits->max_fps == 0U) ||
        (limits->max_memory_bytes == 0U) || (limits->max_opcode_count == 0U)) {
        return false;
    }
    *service = (companion_s3_game_package_service_t){0};
    service->sink = sink;
    service->sink_context = sink_context;
    service->limits = *limits;
    service->validation.authenticated = true;
    service->next_sequence = 1U;
    service->initialized = true;
    return true;
}

companion_s3_game_result_t
companion_s3_game_package_service_submit(companion_s3_game_package_service_t *service,
                                         const companion_s3_game_request_t *request) {
    companion_game_manifest_t manifest;
    companion_game_validation_context_t candidate_validation;
    companion_game_status_t package_status = COMPANION_GAME_OK;
    companion_game_frame_t frame;
    uint32_t frames_emitted = 0U;
    bool is_install;

    if ((service == NULL) || (request == NULL) || !service->initialized) {
        return result(COMPANION_S3_GAME_INVALID_ARGUMENT, COMPANION_GAME_INVALID_ARGUMENT, 0U,
                      false);
    }
    if (!request->authenticated || (request->session_id == 0U) || (request->request_id == 0U)) {
        return result(COMPANION_S3_GAME_NOT_AUTHENTICATED, COMPANION_GAME_UNAUTHENTICATED, 0U,
                      false);
    }
    if (!request_is_future(request->expires_at_ms, request->now_ms)) {
        return result(COMPANION_S3_GAME_PACKAGE_REJECTED, COMPANION_GAME_EXPIRED, 0U, false);
    }
    if (service->validation.has_last_request &&
        !request_is_newer(request->request_id, service->validation.last_request_id)) {
        return result(COMPANION_S3_GAME_REPLAY, COMPANION_GAME_REPLAY, 0U, false);
    }
    is_install = request->action == COMPANION_S3_GAME_ACTION_INSTALL;
    if (is_install && (request->role != COMPANION_ROLE_ADMINISTRATOR)) {
        return result(COMPANION_S3_GAME_ADMIN_REQUIRED, COMPANION_GAME_UNAUTHENTICATED, 0U, false);
    }
    if ((request->action < COMPANION_S3_GAME_ACTION_INSTALL) ||
        (request->action > COMPANION_S3_GAME_ACTION_STOP)) {
        return result(COMPANION_S3_GAME_INVALID_ARGUMENT, COMPANION_GAME_INVALID_ARGUMENT, 0U,
                      false);
    }
    if ((request->package_id == 0U) || (request->package_version == 0U)) {
        return result(COMPANION_S3_GAME_INVALID_ARGUMENT, COMPANION_GAME_INVALID_ARGUMENT, 0U,
                      false);
    }
    if (!request_sizes_fit_manifest(request->program_size, request->asset_size)) {
        return result(COMPANION_S3_GAME_PACKAGE_REJECTED, COMPANION_GAME_INVALID_SIZE, 0U, false);
    }
    candidate_validation = service->validation;
    candidate_validation.now_ms = request->now_ms;
    candidate_validation.authenticated = request->authenticated;
    manifest = (companion_game_manifest_t){
        .magic = COMPANION_GAME_PACKAGE_MAGIC,
        .protocol_version = COMPANION_GAME_PACKAGE_VERSION,
        .package_id = request->package_id,
        .package_version = request->package_version,
        .request_id = request->request_id,
        .session_id = request->session_id,
        .expires_at_ms = request->expires_at_ms,
        .capability_mask = request->capability_mask,
        .program_size = (uint32_t)request->program_size,
        .asset_size = (uint32_t)request->asset_size,
        .max_entities = request->max_entities,
        .max_fps = request->max_fps,
        .memory_budget_bytes = request->memory_budget_bytes,
        .program_crc32 = companion_game_crc32(request->program, request->program_size),
        .asset_crc32 = companion_game_crc32(request->assets, request->asset_size),
    };
    for (size_t index = 0U; index < COMPANION_GAME_DIGEST_SIZE; ++index) {
        manifest.content_digest[index] = request->content_digest[index];
    }
    if (is_install) {
        package_status = companion_game_validate(&manifest, request->program, request->program_size,
                                                 request->assets, request->asset_size,
                                                 &service->limits, &candidate_validation);
        if (package_status != COMPANION_GAME_OK) {
            return result(COMPANION_S3_GAME_PACKAGE_REJECTED, package_status, 0U, false);
        }
        fill_frame_header(request, &frame, COMPANION_GAME_FRAME_INSTALL_BEGIN,
                          service->next_sequence);
        build_begin_payload(request, &frame);
        if (!emit_frame(service, &frame, &frames_emitted) ||
            !emit_data_chunks(service, request, request->program, request->program_size,
                              request->assets, request->asset_size, &frames_emitted)) {
            return result(COMPANION_S3_GAME_FRAME_REJECTED, COMPANION_GAME_INVALID_ARGUMENT,
                          frames_emitted, false);
        }
        fill_frame_header(request, &frame, COMPANION_GAME_FRAME_INSTALL_COMMIT,
                          service->next_sequence);
        build_commit_payload(request, &frame);
        if (!emit_frame(service, &frame, &frames_emitted)) {
            return result(COMPANION_S3_GAME_FRAME_REJECTED, COMPANION_GAME_INVALID_ARGUMENT,
                          frames_emitted, false);
        }
    } else {
        companion_game_frame_type_t frame_type;

        switch (request->action) {
        case COMPANION_S3_GAME_ACTION_START:
            frame_type = COMPANION_GAME_FRAME_START;
            break;
        case COMPANION_S3_GAME_ACTION_PAUSE:
            frame_type = COMPANION_GAME_FRAME_PAUSE;
            break;
        case COMPANION_S3_GAME_ACTION_RESUME:
            frame_type = COMPANION_GAME_FRAME_RESUME;
            break;
        case COMPANION_S3_GAME_ACTION_STOP:
            frame_type = COMPANION_GAME_FRAME_STOP;
            break;
        default:
            return result(COMPANION_S3_GAME_INVALID_ARGUMENT, COMPANION_GAME_INVALID_ARGUMENT, 0U,
                          false);
        }
        fill_frame_header(request, &frame, frame_type, service->next_sequence);
        if (!emit_frame(service, &frame, &frames_emitted)) {
            return result(COMPANION_S3_GAME_FRAME_REJECTED, COMPANION_GAME_INVALID_ARGUMENT,
                          frames_emitted, false);
        }
    }
    service->validation = candidate_validation;
    service->validation.last_request_id = request->request_id;
    service->validation.has_last_request = true;
    return result(COMPANION_S3_GAME_OK, package_status, frames_emitted, true);
}
