#include "s3_cota_image_sender.h"

#include <string.h>

static uint16_t read16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8U);
}

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static void write16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
}

static void write32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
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

static bool identity_valid(const companion_s3_cota_image_identity_t *identity) {
    return identity != NULL && identity->image_bytes != 0U &&
           identity->image_bytes <= COMPANION_S3_COTA_IMAGE_MAX_BYTES &&
           identity->security_counter != 0U &&
           nonzero(identity->manifest_sha256, COMPANION_S3_COTA_IMAGE_HASH_BYTES) &&
           nonzero(identity->admission_sha256, COMPANION_S3_COTA_IMAGE_HASH_BYTES) &&
           nonzero(identity->image_sha256, COMPANION_S3_COTA_IMAGE_HASH_BYTES);
}

static bool config_valid(const companion_s3_cota_image_sender_config_t *config) {
    return config != NULL && config->session != NULL && config->read != NULL &&
           config->timeout_ms != 0U;
}

static bool session_ready(const companion_s3_cota_image_sender_t *sender) {
    return sender != NULL && sender->config.session != NULL &&
           companion_s3_cota_session_owner_state(sender->config.session) ==
               COMPANION_S3_COTA_SESSION_ESTABLISHED;
}

static void enter_fault(companion_s3_cota_image_sender_t *sender) {
    if (sender != NULL) {
        sender->state = COMPANION_S3_COTA_IMAGE_SENDER_FAULT;
    }
}

static void enter_recovery(companion_s3_cota_image_sender_t *sender) {
    if (sender != NULL) {
        sender->state = COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY;
    }
}

static bool submit_identity(companion_s3_cota_image_sender_t *sender, uint8_t operation,
                            uint8_t action, const char marker[4],
                            companion_s3_cota_image_sender_state_t next_state) {
    if (sender == NULL || marker == NULL || !session_ready(sender) || sender->transaction == 0U ||
        !sender->bound) {
        enter_recovery(sender);
        return false;
    }
    memset(sender->payload, 0, COMPANION_S3_COTA_IMAGE_IDENTITY_BYTES);
    memcpy(sender->payload, marker, 4U);
    sender->payload[4] = action;
    sender->payload[5] = 1U;
    write32(sender->payload + 8U, sender->identity.image_bytes);
    write32(sender->payload + 12U, sender->identity.security_counter);
    memcpy(sender->payload + 16U, sender->identity.manifest_sha256,
           COMPANION_S3_COTA_IMAGE_HASH_BYTES);
    memcpy(sender->payload + 48U, sender->identity.admission_sha256,
           COMPANION_S3_COTA_IMAGE_HASH_BYTES);
    memcpy(sender->payload + 80U, sender->identity.image_sha256,
           COMPANION_S3_COTA_IMAGE_HASH_BYTES);
    if (!companion_s3_cota_session_owner_request(
            sender->config.session, operation, sender->transaction, sender->payload,
            COMPANION_S3_COTA_IMAGE_IDENTITY_BYTES, sender->config.timeout_ms)) {
        if (companion_s3_cota_session_owner_needs_recovery(sender->config.session)) {
            enter_recovery(sender);
        } else {
            enter_fault(sender);
        }
        return false;
    }
    sender->pending_action = action;
    sender->pending_operation = operation;
    sender->state = next_state;
    return true;
}

static bool submit_write(companion_s3_cota_image_sender_t *sender) {
    const uint32_t offset = sender->committed_bytes;
    const uint32_t remaining = sender->identity.image_bytes - offset;
    const size_t bytes = remaining > COMPANION_S3_COTA_IMAGE_WRITE_MAX_BYTES
                             ? COMPANION_S3_COTA_IMAGE_WRITE_MAX_BYTES
                             : (size_t)remaining;
    if (!session_ready(sender) || bytes == 0U || bytes > COMPANION_S3_COTA_IMAGE_WRITE_MAX_BYTES ||
        (remaining > bytes && (bytes % 16U) != 0U) || sender->image_offset > UINT32_MAX - offset ||
        !sender->config.read(sender->config.context, sender->image_offset + offset,
                             sender->payload + COMPANION_S3_COTA_IMAGE_WRITE_HEADER_BYTES, bytes)) {
        if (sender->config.session != NULL &&
            companion_s3_cota_session_owner_needs_recovery(sender->config.session)) {
            enter_recovery(sender);
        } else {
            enter_fault(sender);
        }
        return false;
    }
    memset(sender->payload, 0, COMPANION_S3_COTA_IMAGE_WRITE_HEADER_BYTES);
    memcpy(sender->payload, "CIW1", 4U);
    write32(sender->payload + 4U, offset);
    write16(sender->payload + 8U, (uint16_t)bytes);
    write32(sender->payload + 12U, sender->identity.image_bytes);
    if (!companion_s3_cota_session_owner_request(
            sender->config.session, COMPANION_S3_COTA_OP_IMAGE_WRITE, sender->transaction,
            sender->payload, COMPANION_S3_COTA_IMAGE_WRITE_HEADER_BYTES + bytes,
            sender->config.timeout_ms)) {
        if (companion_s3_cota_session_owner_needs_recovery(sender->config.session)) {
            enter_recovery(sender);
        } else {
            enter_fault(sender);
        }
        return false;
    }
    sender->pending_offset = offset;
    sender->pending_bytes = (uint16_t)bytes;
    sender->pending_operation = COMPANION_S3_COTA_OP_IMAGE_WRITE;
    sender->state = COMPANION_S3_COTA_IMAGE_SENDER_WRITE_PENDING;
    return true;
}

static bool submit_finish(companion_s3_cota_image_sender_t *sender, uint8_t action) {
    return submit_identity(sender, COMPANION_S3_COTA_OP_IMAGE_FINISH, action, "CIF1",
                           COMPANION_S3_COTA_IMAGE_SENDER_FINISH_PENDING);
}

static bool response_identity_valid(const companion_s3_cota_image_sender_t *sender,
                                    const companion_s3_cota_frame_t *frame, uint8_t operation,
                                    const char marker[4], uint8_t state_min, uint8_t state_max,
                                    uint8_t action) {
    const uint8_t *payload;
    if (sender == NULL || frame == NULL || marker == NULL || frame->operation != operation ||
        frame->flags != 1U || frame->transaction != sender->transaction || frame->payload == NULL ||
        frame->payload_length != COMPANION_S3_COTA_IMAGE_RESPONSE_BYTES) {
        return false;
    }
    payload = frame->payload;
    return memcmp(payload, marker, 4U) == 0 && payload[4] == action && payload[5] >= state_min &&
           payload[5] <= state_max && payload[6] == 0U && payload[7] == 0U &&
           read32(payload + 8U) == sender->identity.image_bytes &&
           read32(payload + 12U) <= sender->identity.image_bytes &&
           (read32(payload + 12U) == sender->identity.image_bytes ||
            (read32(payload + 12U) % 16U) == 0U) &&
           memcmp(payload + 16U, sender->identity.image_sha256,
                  COMPANION_S3_COTA_IMAGE_HASH_BYTES) == 0;
}

static bool response_error_valid(const companion_s3_cota_frame_t *frame) {
    const uint16_t error = frame == NULL || frame->payload == NULL || frame->payload_length != 2U
                               ? 0U
                               : read16(frame->payload);
    return frame != NULL && frame->flags == 3U && frame->payload_length == 2U && error >= 1U &&
           error <= COMPANION_S3_COTA_IMAGE_ERROR_BOOT_IMAGE && frame->payload[1] == 0U;
}

bool companion_s3_cota_image_sender_init(companion_s3_cota_image_sender_t *sender,
                                         const companion_s3_cota_image_sender_config_t *config) {
    if (sender == NULL || !config_valid(config)) {
        return false;
    }
    *sender = (companion_s3_cota_image_sender_t){
        .config = *config,
        .state = COMPANION_S3_COTA_IMAGE_SENDER_IDLE,
        .initialized = true,
    };
    return true;
}

bool companion_s3_cota_image_sender_bind(companion_s3_cota_image_sender_t *sender,
                                         uint32_t transaction, uint32_t image_offset,
                                         const companion_s3_cota_image_identity_t *identity) {
    if (sender == NULL || !sender->initialized ||
        (sender->state != COMPANION_S3_COTA_IMAGE_SENDER_IDLE &&
         sender->state != COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY) ||
        transaction == 0U || !identity_valid(identity) ||
        image_offset > UINT32_MAX - identity->image_bytes) {
        return false;
    }
    sender->transaction = transaction;
    sender->image_offset = image_offset;
    sender->identity = *identity;
    sender->committed_bytes = 0U;
    sender->pending_offset = 0U;
    sender->pending_bytes = 0U;
    sender->pending_action = 0U;
    sender->pending_operation = 0U;
    sender->error = 0U;
    sender->response_length = 0U;
    sender->bound = true;
    sender->state = COMPANION_S3_COTA_IMAGE_SENDER_IDLE;
    return true;
}

bool companion_s3_cota_image_sender_start(companion_s3_cota_image_sender_t *sender) {
    return sender != NULL && sender->initialized &&
           sender->state == COMPANION_S3_COTA_IMAGE_SENDER_IDLE && sender->bound &&
           submit_identity(sender, COMPANION_S3_COTA_OP_IMAGE_BEGIN,
                           COMPANION_S3_COTA_IMAGE_ACTION_START, "CIB1",
                           COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING);
}

bool companion_s3_cota_image_sender_poll(companion_s3_cota_image_sender_t *sender) {
    size_t length = 0U;
    companion_s3_cota_frame_t frame;
    const uint8_t *payload;
    if (sender == NULL || !sender->initialized) {
        return false;
    }
    if (sender->state == COMPANION_S3_COTA_IMAGE_SENDER_IDLE ||
        sender->state == COMPANION_S3_COTA_IMAGE_SENDER_READY) {
        return true;
    }
    if (sender->state == COMPANION_S3_COTA_IMAGE_SENDER_FAULT ||
        sender->state == COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY) {
        return false;
    }
    if (companion_s3_cota_session_owner_needs_recovery(sender->config.session)) {
        enter_recovery(sender);
        return false;
    }
    if (!companion_s3_cota_session_owner_take_response(sender->config.session, sender->response,
                                                       sizeof(sender->response), &length)) {
        return companion_s3_cota_session_owner_state(sender->config.session) !=
               COMPANION_S3_COTA_SESSION_RECOVERY;
    }
    sender->response_length = length;
    sender->error = 0U;
    if (!companion_s3_cota_decode(sender->response, length, &frame) ||
        frame.transaction != sender->transaction || (frame.flags != 1U && frame.flags != 3U)) {
        enter_fault(sender);
        return false;
    }
    if (frame.flags == 3U) {
        if (!response_error_valid(&frame)) {
            enter_fault(sender);
            return false;
        }
        sender->error = frame.payload[0];
        if (sender->error >= COMPANION_S3_COTA_IMAGE_ERROR_UNAVAILABLE &&
            sender->error <= COMPANION_S3_COTA_IMAGE_ERROR_SAFETY) {
            enter_recovery(sender);
            companion_s3_cota_session_owner_invalidate(sender->config.session);
            return false;
        }
        enter_fault(sender);
        return false;
    }
    payload = frame.payload;
    if (sender->state == COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING) {
        if (frame.operation != COMPANION_S3_COTA_OP_IMAGE_BEGIN ||
            !response_identity_valid(sender, &frame, COMPANION_S3_COTA_OP_IMAGE_BEGIN, "CBR1", 1U,
                                     3U, sender->pending_action)) {
            enter_fault(sender);
            return false;
        }
        sender->committed_bytes = read32(payload + 12U);
        if (payload[5] == 1U) {
            return submit_identity(sender, COMPANION_S3_COTA_OP_IMAGE_BEGIN,
                                   COMPANION_S3_COTA_IMAGE_ACTION_STATUS, "CIB1",
                                   COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING);
        }
        if (sender->committed_bytes == sender->identity.image_bytes) {
            sender->pending_action = COMPANION_S3_COTA_IMAGE_ACTION_START;
            return submit_finish(sender, COMPANION_S3_COTA_IMAGE_ACTION_START);
        }
        if (payload[5] == 3U) {
            enter_fault(sender);
            return false;
        }
        return submit_write(sender);
    }
    if (sender->state == COMPANION_S3_COTA_IMAGE_SENDER_WRITE_PENDING) {
        if (frame.operation != COMPANION_S3_COTA_OP_IMAGE_WRITE ||
            frame.payload_length != COMPANION_S3_COTA_IMAGE_RESPONSE_BYTES || payload[0] != 'C' ||
            payload[1] != 'W' || payload[2] != 'R' || payload[3] != '1' ||
            (payload[4] != 2U && payload[4] != 3U) || (payload[5] & ~1U) != 0U ||
            payload[6] != 0U || payload[7] != 0U ||
            read32(payload + 8U) != sender->identity.image_bytes ||
            read32(payload + 12U) > sender->identity.image_bytes ||
            (read32(payload + 12U) != sender->identity.image_bytes &&
             (read32(payload + 12U) % 16U) != 0U) ||
            memcmp(payload + 16U, sender->identity.image_sha256,
                   COMPANION_S3_COTA_IMAGE_HASH_BYTES) != 0 ||
            read32(payload + 12U) < sender->pending_offset ||
            (payload[5] == 0U &&
             read32(payload + 12U) < sender->pending_offset + sender->pending_bytes)) {
            enter_fault(sender);
            return false;
        }
        sender->committed_bytes = read32(payload + 12U);
        if (sender->committed_bytes == sender->identity.image_bytes || payload[4] == 3U) {
            sender->pending_action = COMPANION_S3_COTA_IMAGE_ACTION_START;
            return submit_finish(sender, COMPANION_S3_COTA_IMAGE_ACTION_START);
        }
        return submit_write(sender);
    }
    if (sender->state == COMPANION_S3_COTA_IMAGE_SENDER_FINISH_PENDING) {
        if (frame.operation != COMPANION_S3_COTA_OP_IMAGE_FINISH ||
            !response_identity_valid(sender, &frame, COMPANION_S3_COTA_OP_IMAGE_FINISH, "CFR1", 1U,
                                     2U, sender->pending_action) ||
            (payload[5] == 2U && read32(payload + 12U) != sender->identity.image_bytes)) {
            enter_fault(sender);
            return false;
        }
        sender->committed_bytes = read32(payload + 12U);
        if (payload[5] == 1U) {
            return submit_identity(sender, COMPANION_S3_COTA_OP_IMAGE_FINISH,
                                   COMPANION_S3_COTA_IMAGE_ACTION_STATUS, "CIF1",
                                   COMPANION_S3_COTA_IMAGE_SENDER_FINISH_PENDING);
        }
        sender->state = COMPANION_S3_COTA_IMAGE_SENDER_READY;
        return true;
    }
    enter_fault(sender);
    return false;
}

void companion_s3_cota_image_sender_invalidate(companion_s3_cota_image_sender_t *sender) {
    if (sender != NULL && sender->initialized) {
        sender->state = COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY;
        sender->response_length = 0U;
    }
}

void companion_s3_cota_image_sender_reset(companion_s3_cota_image_sender_t *sender) {
    if (sender == NULL || !sender->initialized) {
        return;
    }
    sender->transaction = 0U;
    sender->image_offset = 0U;
    sender->committed_bytes = 0U;
    sender->pending_offset = 0U;
    sender->pending_bytes = 0U;
    sender->pending_action = 0U;
    sender->pending_operation = 0U;
    sender->error = 0U;
    memset(&sender->identity, 0, sizeof(sender->identity));
    sender->response_length = 0U;
    sender->bound = false;
    sender->state = COMPANION_S3_COTA_IMAGE_SENDER_IDLE;
}

companion_s3_cota_image_sender_state_t
companion_s3_cota_image_sender_state(const companion_s3_cota_image_sender_t *sender) {
    return sender == NULL || !sender->initialized ? COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY
                                                  : sender->state;
}

uint32_t
companion_s3_cota_image_sender_committed_bytes(const companion_s3_cota_image_sender_t *sender) {
    return sender == NULL || !sender->initialized ? 0U : sender->committed_bytes;
}
