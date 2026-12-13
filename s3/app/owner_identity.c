#include "owner_identity.h"

#include <string.h>

static void clear_bytes(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;
    while (length != 0U) {
        *bytes++ = 0U;
        --length;
    }
}

static bool pin_valid(const char *pin, size_t length) {
    if (pin == NULL || length != COMPANION_S3_OWNER_PIN_DIGITS) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        if (pin[i] < '0' || pin[i] > '9') {
            return false;
        }
    }
    return true;
}

static companion_uart_owner_provision_frame_t
owner_request(const companion_s3_owner_record_t *record) {
    companion_uart_owner_provision_frame_t request = {
        .sequence = record->sequence,
        .display_name_length = record->name_length,
    };
    memcpy(request.identity_key, record->identity_key, sizeof(request.identity_key));
    memcpy(request.display_name, record->name, sizeof(request.display_name));
    return request;
}

static bool record_valid(const companion_s3_owner_record_t *record) {
    uint8_t wire[COMPANION_UART_OWNER_PROVISION_FRAME_SIZE];
    const companion_uart_owner_provision_frame_t request = owner_request(record);
    return record->version == COMPANION_S3_OWNER_RECORD_VERSION &&
           (record->state == COMPANION_S3_OWNER_PENDING ||
            record->state == COMPANION_S3_OWNER_ACTIVE) &&
           companion_uart_encode_owner_provision(&request, wire, sizeof(wire)) != 0U;
}

static const char *check_pin(companion_s3_owner_identity_t *owner, const char *pin, size_t length,
                             uint32_t now_ms) {
    uint8_t verifier[COMPANION_S3_OWNER_VERIFIER_BYTES] = {0};
    uint8_t difference = 0U;
    if (!pin_valid(pin, length)) {
        return "INVALID_REQUEST";
    }
    if (owner->failed_logins >= 5U &&
        (uint32_t)(now_ms - owner->last_failed_login_ms) < COMPANION_S3_OWNER_LOGIN_BACKOFF_MS) {
        return "LOGIN_LOCKED";
    }
    if (owner->failed_logins >= 5U) {
        owner->failed_logins = 0U;
    }
    if (!owner->config.derive_pin(owner->config.context, pin, owner->record.salt, verifier)) {
        clear_bytes(verifier, sizeof(verifier));
        return "CREDENTIAL_UNAVAILABLE";
    }
    for (size_t i = 0U; i < sizeof(verifier); ++i) {
        difference |= verifier[i] ^ owner->record.verifier[i];
    }
    clear_bytes(verifier, sizeof(verifier));
    if (difference != 0U) {
        ++owner->failed_logins;
        owner->last_failed_login_ms = now_ms;
        return "AUTH_REQUIRED";
    }
    owner->failed_logins = 0U;
    return "OK";
}

bool companion_s3_owner_identity_init(companion_s3_owner_identity_t *owner,
                                      const companion_s3_owner_config_t *config) {
    if (owner == NULL || config == NULL || config->load == NULL || config->save == NULL ||
        config->random_bytes == NULL || config->derive_pin == NULL || config->send_owner == NULL ||
        config->next_session_id == NULL) {
        return false;
    }
    *owner = (companion_s3_owner_identity_t){.config = *config, .reason = "OWNER_REQUIRED"};
    const companion_s3_owner_load_result_t loaded = config->load(config->context, &owner->record);
    if (loaded == COMPANION_S3_OWNER_LOAD_EMPTY) {
        owner->state = COMPANION_S3_OWNER_EMPTY;
    } else if (loaded == COMPANION_S3_OWNER_LOAD_OK && record_valid(&owner->record)) {
        owner->state = (companion_s3_owner_state_t)owner->record.state;
        owner->reason = owner->state == COMPANION_S3_OWNER_ACTIVE ? "OK" : "U5_PENDING";
    } else {
        owner->state = COMPANION_S3_OWNER_STORAGE_FAULT;
        owner->reason = "PERSISTENCE_FAILED";
    }
    owner->initialized = true;
    return true;
}

const char *companion_s3_owner_identity_begin(companion_s3_owner_identity_t *owner,
                                              companion_s3_administrator_pairing_t *pairing,
                                              const char *proof, size_t proof_length,
                                              const char *pin, size_t pin_length,
                                              const uint8_t *name, size_t name_length,
                                              uint32_t now_ms) {
    companion_s3_session_grant_t setup_grant = {0};
    companion_s3_owner_record_t pending = {0};
    if (owner == NULL || !owner->initialized || !pin_valid(pin, pin_length) || name == NULL ||
        name_length == 0U || name_length > sizeof(pending.name)) {
        return "INVALID_REQUEST";
    }
    if (owner->state == COMPANION_S3_OWNER_ACTIVE) {
        return "ADMINISTRATOR_EXISTS";
    }
    if (owner->state == COMPANION_S3_OWNER_STORAGE_FAULT) {
        return "PERSISTENCE_FAILED";
    }
    if (owner->state == COMPANION_S3_OWNER_PENDING) {
        const char *checked = check_pin(owner, pin, pin_length, now_ms);
        if (strcmp(checked, "OK") != 0) {
            return checked;
        }
        return owner->record.name_length == name_length &&
                       memcmp(owner->record.name, name, name_length) == 0
                   ? "U5_PENDING"
                   : "OWNER_CONFLICT";
    }
    pending.version = COMPANION_S3_OWNER_RECORD_VERSION;
    pending.state = COMPANION_S3_OWNER_PENDING;
    pending.name_length = (uint8_t)name_length;
    memcpy(pending.name, name, name_length);
    /* Validate the transport fields before consuming the physical proof. */
    pending.sequence = 1U;
    pending.identity_key[0] = 1U;
    if (!record_valid(&pending)) {
        return "INVALID_REQUEST";
    }
    if (pairing == NULL || !companion_s3_administrator_pairing_issue(pairing, proof, proof_length,
                                                                     now_ms, &setup_grant)) {
        return "AUTH_REQUIRED";
    }
    if (!owner->config.random_bytes(owner->config.context, pending.identity_key,
                                    sizeof(pending.identity_key)) ||
        !owner->config.random_bytes(owner->config.context, pending.salt, sizeof(pending.salt)) ||
        !owner->config.random_bytes(owner->config.context, (uint8_t *)&pending.sequence,
                                    sizeof(pending.sequence)) ||
        !owner->config.derive_pin(owner->config.context, pin, pending.salt, pending.verifier)) {
        clear_bytes(&pending, sizeof(pending));
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (pending.sequence == 0U) {
        pending.sequence = 1U;
    }
    if (!record_valid(&pending)) {
        clear_bytes(&pending, sizeof(pending));
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (!owner->config.save(owner->config.context, &pending)) {
        /* A backend may fail its readback after a durable write. Re-read
         * before permitting any different first-owner transaction. */
        const companion_s3_owner_config_t config = owner->config;
        (void)companion_s3_owner_identity_init(owner, &config);
        clear_bytes(&pending, sizeof(pending));
        return "PERSISTENCE_FAILED";
    }
    owner->record = pending;
    clear_bytes(&pending, sizeof(pending));
    owner->state = COMPANION_S3_OWNER_PENDING;
    owner->reason = "U5_PENDING";
    owner->sent = false;
    return "U5_PENDING";
}

const char *companion_s3_owner_identity_login(companion_s3_owner_identity_t *owner, const char *pin,
                                              size_t pin_length, uint32_t now_ms,
                                              companion_s3_session_grant_t *grant) {
    if (grant == NULL) {
        return "INVALID_REQUEST";
    }
    *grant = (companion_s3_session_grant_t){0};
    if (owner == NULL || !owner->initialized) {
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (owner->state != COMPANION_S3_OWNER_ACTIVE) {
        return owner->reason;
    }
    const char *checked = check_pin(owner, pin, pin_length, now_ms);
    if (strcmp(checked, "OK") != 0) {
        return checked;
    }
    uint32_t session_id = 0U;
    if (!owner->config.next_session_id(owner->config.context, &session_id) || session_id == 0U) {
        return "SESSION_UNAVAILABLE";
    }
    *grant = (companion_s3_session_grant_t){
        .role = COMPANION_ROLE_ADMINISTRATOR,
        .session_id = session_id,
        .started_ms = now_ms,
    };
    return "OK";
}

bool companion_s3_owner_identity_matches_pin(const companion_s3_owner_identity_t *owner,
                                             const char *pin, size_t pin_length, bool *matched) {
    uint8_t verifier[COMPANION_S3_OWNER_VERIFIER_BYTES] = {0};
    uint8_t difference = 0U;
    if (matched == NULL) {
        return false;
    }
    *matched = false;
    if (owner == NULL || !owner->initialized || !pin_valid(pin, pin_length)) {
        return false;
    }
    if (owner->state != COMPANION_S3_OWNER_ACTIVE && owner->state != COMPANION_S3_OWNER_PENDING) {
        return true;
    }
    if (!owner->config.derive_pin(owner->config.context, pin, owner->record.salt, verifier)) {
        clear_bytes(verifier, sizeof(verifier));
        return false;
    }
    for (size_t i = 0U; i < sizeof(verifier); ++i) {
        difference |= verifier[i] ^ owner->record.verifier[i];
    }
    clear_bytes(verifier, sizeof(verifier));
    *matched = difference == 0U;
    return true;
}

void companion_s3_owner_identity_clear_login_failure(companion_s3_owner_identity_t *owner) {
    if (owner != NULL && owner->initialized) {
        owner->failed_logins = 0U;
    }
}

void companion_s3_owner_identity_verify_local_pin(companion_s3_owner_identity_t *owner,
                                                  const companion_uart_pin_verify_frame_t *request,
                                                  uint32_t now_ms,
                                                  companion_uart_pin_result_frame_t *result) {
    if (request == NULL || result == NULL) {
        return;
    }
    *result = (companion_uart_pin_result_frame_t){.sequence = request->sequence,
                                                  .status = COMPANION_UART_PIN_UNAVAILABLE};
    memcpy(result->challenge, request->challenge, sizeof(result->challenge));
    if (owner == NULL || !owner->initialized || owner->state == COMPANION_S3_OWNER_STORAGE_FAULT) {
        return;
    }
    if (owner->state != COMPANION_S3_OWNER_ACTIVE) {
        result->status = COMPANION_UART_PIN_OWNER_REQUIRED;
        return;
    }
    const char *reason = check_pin(owner, request->pin, sizeof(request->pin), now_ms);
    if (strcmp(reason, "OK") == 0) {
        result->status = COMPANION_UART_PIN_ACCEPTED;
        memcpy(result->identity_key, owner->record.identity_key, sizeof(result->identity_key));
    } else if (strcmp(reason, "LOGIN_LOCKED") == 0) {
        result->status = COMPANION_UART_PIN_LOCKED;
    } else if (strcmp(reason, "AUTH_REQUIRED") == 0 || strcmp(reason, "INVALID_REQUEST") == 0) {
        result->status = COMPANION_UART_PIN_DENIED;
    }
}

void companion_s3_owner_identity_poll(companion_s3_owner_identity_t *owner, uint32_t now_ms) {
    if (owner == NULL || !owner->initialized || owner->state != COMPANION_S3_OWNER_PENDING ||
        (owner->sent &&
         (uint32_t)(now_ms - owner->last_attempt_ms) < COMPANION_S3_OWNER_RETRY_MS)) {
        return;
    }
    const companion_uart_owner_provision_frame_t request = owner_request(&owner->record);
    owner->last_attempt_ms = now_ms;
    owner->sent = true;
    if (!owner->config.send_owner(owner->config.context, &request)) {
        owner->reason = "U5_UNAVAILABLE";
    }
}

void companion_s3_owner_identity_receive(companion_s3_owner_identity_t *owner,
                                         const companion_uart_owner_result_frame_t *result) {
    if (owner == NULL || !owner->initialized || owner->state != COMPANION_S3_OWNER_PENDING ||
        result == NULL || result->sequence != owner->record.sequence) {
        return;
    }
    if (result->state != COMPANION_UART_OWNER_RESULT_ACCEPTED ||
        result->reason != COMPANION_UART_OWNER_REASON_OK) {
        owner->reason = result->reason == COMPANION_UART_OWNER_REASON_PERSISTENCE
                            ? "U5_PERSISTENCE_FAILED"
                            : "U5_OWNER_CONFLICT";
        return;
    }
    companion_s3_owner_record_t active = owner->record;
    active.state = COMPANION_S3_OWNER_ACTIVE;
    if (!owner->config.save(owner->config.context, &active)) {
        owner->reason = "PERSISTENCE_FAILED";
        return;
    }
    owner->record = active;
    owner->state = COMPANION_S3_OWNER_ACTIVE;
    owner->reason = "OK";
}
