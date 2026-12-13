#include "espclaw_extension.h"

#include <stddef.h>
#include <string.h>

#define COMPANION_S3_ESPCLAW_EXTENSION_HALF_RANGE (0x7FFFFFFFUL)

uint32_t companion_s3_espclaw_extension_operation_capability(uint16_t operation) {
    switch (operation) {
    case COMPANION_S3_ESPCLAW_OPERATION_STATUS_READ:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_STATUS;
    case COMPANION_S3_ESPCLAW_OPERATION_ENVIRONMENT_READ:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_ENVIRONMENT;
    case COMPANION_S3_ESPCLAW_OPERATION_PROFILE_AFFECT_READ:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_PROFILE_AFFECT;
    case COMPANION_S3_ESPCLAW_OPERATION_PHOTO_REQUEST:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_PHOTO;
    case COMPANION_S3_ESPCLAW_OPERATION_PERCEPTION_SUMMARY:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_PERCEPTION;
    case COMPANION_S3_ESPCLAW_OPERATION_AUDIO_INPUT_CAPTURE:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_AUDIO_INPUT;
    case COMPANION_S3_ESPCLAW_OPERATION_SPEAK_TEXT:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_SPEAK;
    case COMPANION_S3_ESPCLAW_OPERATION_UI_SET_STATE:
    case COMPANION_S3_ESPCLAW_OPERATION_UI_OPEN_CONSOLE:
    case COMPANION_S3_ESPCLAW_OPERATION_UI_CLOSE_CONSOLE:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_UI;
    case COMPANION_S3_ESPCLAW_OPERATION_STORAGE_READ:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_READ;
    case COMPANION_S3_ESPCLAW_OPERATION_STORAGE_WRITE:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_WRITE;
    case COMPANION_S3_ESPCLAW_OPERATION_NETWORK_STATUS:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_NETWORK;
    case COMPANION_S3_ESPCLAW_OPERATION_LOCAL_AI_QUERY:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_LOCAL_AI;
    case COMPANION_S3_ESPCLAW_OPERATION_ONLINE_AI_QUERY:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_ONLINE_AI;
    case COMPANION_S3_ESPCLAW_OPERATION_EVENT_PUBLISH:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_EVENTS;
    case COMPANION_S3_ESPCLAW_OPERATION_TIMER_SCHEDULE:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_TIMER;
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_INSTALL:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_START:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_PAUSE:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_RESUME:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_STOP:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_GAME;
    case COMPANION_S3_ESPCLAW_OPERATION_OTA_STAGE:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_OTA_STAGE;
    case COMPANION_S3_ESPCLAW_OPERATION_U5_INTENT_HANDOFF:
        return COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT;
    case COMPANION_S3_ESPCLAW_OPERATION_NONE:
    case COMPANION_S3_ESPCLAW_OPERATION_COUNT:
    default:
        return 0U;
    }
}

static bool utf8_payload_valid(const uint8_t *payload, uint16_t length) {
    uint16_t index = 0U;

    if (payload == NULL || length == 0U || length > COMPANION_S3_ESPCLAW_EXTENSION_MAX_TEXT_BYTES) {
        return false;
    }
    while (index < length) {
        const uint8_t first = payload[index++];
        uint8_t continuation_count;

        if (first == 0U) {
            return false;
        }
        if (first <= 0x7FU) {
            continue;
        }
        if (first >= 0xC2U && first <= 0xDFU) {
            continuation_count = 1U;
        } else if (first >= 0xE0U && first <= 0xEFU) {
            continuation_count = 2U;
        } else if (first >= 0xF0U && first <= 0xF4U) {
            continuation_count = 3U;
        } else {
            return false;
        }
        if ((uint16_t)(index + continuation_count) > length) {
            return false;
        }
        while (continuation_count-- > 0U) {
            if ((payload[index] & 0xC0U) != 0x80U) {
                return false;
            }
            ++index;
        }
        /* Reject overlong and surrogate encodings without allocating a
         * decoder. The leading-byte ranges above cover scalar length; these
         * two continuation constraints cover the remaining Unicode holes. */
        if (first == 0xE0U && index >= 2U && payload[index - 2U] < 0xA0U) {
            return false;
        }
        if (first == 0xEDU && index >= 2U && payload[index - 2U] > 0x9FU) {
            return false;
        }
        if (first == 0xF0U && index >= 3U && payload[index - 3U] < 0x90U) {
            return false;
        }
        if (first == 0xF4U && index >= 3U && payload[index - 3U] > 0x8FU) {
            return false;
        }
    }
    return true;
}

bool companion_s3_espclaw_extension_operation_payload_valid(uint16_t operation, uint16_t length,
                                                            const uint8_t *payload) {
    if (length > COMPANION_S3_ESPCLAW_EXTENSION_MAX_PAYLOAD_BYTES ||
        (length != 0U && payload == NULL)) {
        return false;
    }
    switch (operation) {
    case COMPANION_S3_ESPCLAW_OPERATION_SPEAK_TEXT:
    case COMPANION_S3_ESPCLAW_OPERATION_LOCAL_AI_QUERY:
    case COMPANION_S3_ESPCLAW_OPERATION_ONLINE_AI_QUERY:
    case COMPANION_S3_ESPCLAW_OPERATION_EVENT_PUBLISH:
        return utf8_payload_valid(payload, length);
    case COMPANION_S3_ESPCLAW_OPERATION_UI_SET_STATE:
        return length == 1U && payload[0] <= 7U;
    case COMPANION_S3_ESPCLAW_OPERATION_STORAGE_READ:
    case COMPANION_S3_ESPCLAW_OPERATION_STORAGE_WRITE:
        return length == 1U && payload[0] >= 1U &&
               payload[0] <= COMPANION_S3_ESPCLAW_EXTENSION_STORAGE_KEY_COUNT;
    case COMPANION_S3_ESPCLAW_OPERATION_TIMER_SCHEDULE:
        return length == 8U;
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_INSTALL:
        return length == 12U;
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_START:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_PAUSE:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_RESUME:
    case COMPANION_S3_ESPCLAW_OPERATION_GAME_STOP:
        return length == 4U;
    case COMPANION_S3_ESPCLAW_OPERATION_OTA_STAGE:
        return length == 32U;
    case COMPANION_S3_ESPCLAW_OPERATION_STATUS_READ:
    case COMPANION_S3_ESPCLAW_OPERATION_ENVIRONMENT_READ:
    case COMPANION_S3_ESPCLAW_OPERATION_PROFILE_AFFECT_READ:
    case COMPANION_S3_ESPCLAW_OPERATION_PHOTO_REQUEST:
    case COMPANION_S3_ESPCLAW_OPERATION_PERCEPTION_SUMMARY:
    case COMPANION_S3_ESPCLAW_OPERATION_AUDIO_INPUT_CAPTURE:
    case COMPANION_S3_ESPCLAW_OPERATION_UI_OPEN_CONSOLE:
    case COMPANION_S3_ESPCLAW_OPERATION_UI_CLOSE_CONSOLE:
    case COMPANION_S3_ESPCLAW_OPERATION_NETWORK_STATUS:
    case COMPANION_S3_ESPCLAW_OPERATION_U5_INTENT_HANDOFF:
        return length == 0U;
    case COMPANION_S3_ESPCLAW_OPERATION_NONE:
    case COMPANION_S3_ESPCLAW_OPERATION_COUNT:
    default:
        return false;
    }
}

static bool timestamp_is_future(uint32_t now_ms, uint32_t expires_at_ms) {
    const uint32_t distance = expires_at_ms - now_ms;

    return distance != 0U && distance < COMPANION_S3_ESPCLAW_EXTENSION_HALF_RANGE;
}

static bool request_is_newer(uint32_t request_id, uint32_t last_request_id) {
    const uint32_t distance = request_id - last_request_id;

    return distance != 0U && distance < COMPANION_S3_ESPCLAW_EXTENSION_HALF_RANGE;
}

static bool role_is_authenticated(companion_role_t role) {
    return role > COMPANION_ROLE_UNKNOWN && role <= COMPANION_ROLE_ADMINISTRATOR;
}

static bool is_administrator(const companion_s3_espclaw_extension_session_t *session) {
    return session != NULL && session->authenticated && session->session_id != 0U &&
           session->role == COMPANION_ROLE_ADMINISTRATOR;
}

static bool digest_is_present(const uint8_t *digest, size_t length) {
    size_t index;

    if (digest == NULL) {
        return false;
    }
    for (index = 0U; index < length; ++index) {
        if (digest[index] != 0U) {
            return true;
        }
    }
    return false;
}

static bool quota_is_valid(const companion_s3_espclaw_extension_quota_t *quota) {
    if (quota == NULL || quota->cpu_ms == 0U ||
        quota->cpu_ms > COMPANION_S3_ESPCLAW_EXTENSION_MAX_CPU_MS ||
        quota->storage_read_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_STORAGE_BYTES ||
        quota->storage_write_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_STORAGE_BYTES ||
        quota->network_requests > COMPANION_S3_ESPCLAW_EXTENSION_MAX_NETWORK_REQUESTS ||
        quota->network_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_NETWORK_BYTES ||
        quota->audio_ms > COMPANION_S3_ESPCLAW_EXTENSION_MAX_AUDIO_MS ||
        quota->ui_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_UI_BYTES ||
        quota->max_concurrent_calls == 0U ||
        quota->max_concurrent_calls > COMPANION_S3_ESPCLAW_EXTENSION_MAX_CONCURRENT_CALLS) {
        return false;
    }
    return true;
}

static companion_s3_espclaw_extension_result_t
result(companion_s3_espclaw_extension_reason_t reason, bool accepted) {
    return (companion_s3_espclaw_extension_result_t){
        .accepted = accepted,
        .reason = reason,
    };
}

bool companion_s3_espclaw_extension_manifest_valid(
    const companion_s3_espclaw_extension_manifest_t *manifest, uint32_t now_ms) {
    if (manifest == NULL ||
        manifest->protocol_version != COMPANION_S3_ESPCLAW_EXTENSION_PROTOCOL_VERSION ||
        manifest->reserved != 0U ||
        manifest->execution_kind != COMPANION_S3_ESPCLAW_EXTENSION_DECLARED_SERVICE ||
        manifest->extension_id == 0U || manifest->version == 0U ||
        manifest->requested_capabilities == 0U ||
        (manifest->requested_capabilities & ~COMPANION_S3_ESPCLAW_EXTENSION_CAP_KNOWN_MASK) != 0U ||
        (manifest->member_capabilities & ~manifest->requested_capabilities) != 0U ||
        !timestamp_is_future(now_ms, manifest->expires_at_ms) || !manifest->signature_verified ||
        !digest_is_present(manifest->content_digest, COMPANION_S3_ESPCLAW_EXTENSION_DIGEST_SIZE) ||
        !quota_is_valid(&manifest->quota)) {
        return false;
    }
    return true;
}

bool companion_s3_espclaw_extension_manager_init(
    companion_s3_espclaw_extension_manager_t *manager) {
    if (manager == NULL) {
        return false;
    }
    (void)memset(manager, 0, sizeof(*manager));
    manager->initialized = true;
    return true;
}

static companion_s3_espclaw_extension_slot_t *
find_slot(companion_s3_espclaw_extension_manager_t *manager, uint32_t extension_id) {
    size_t index;

    if (manager == NULL || extension_id == 0U) {
        return NULL;
    }
    for (index = 0U; index < COMPANION_S3_ESPCLAW_EXTENSION_MAX; ++index) {
        if (manager->slots[index].state != COMPANION_S3_ESPCLAW_EXTENSION_EMPTY &&
            manager->slots[index].manifest.extension_id == extension_id) {
            return &manager->slots[index];
        }
    }
    return NULL;
}

static companion_s3_espclaw_extension_slot_t *
find_install_slot(companion_s3_espclaw_extension_manager_t *manager, uint32_t extension_id) {
    companion_s3_espclaw_extension_slot_t *reusable = NULL;
    size_t index;

    if (manager == NULL) {
        return NULL;
    }
    for (index = 0U; index < COMPANION_S3_ESPCLAW_EXTENSION_MAX; ++index) {
        if (manager->slots[index].state == COMPANION_S3_ESPCLAW_EXTENSION_EMPTY) {
            if (reusable == NULL) {
                reusable = &manager->slots[index];
            }
        } else if (manager->slots[index].manifest.extension_id == extension_id) {
            if (manager->slots[index].state == COMPANION_S3_ESPCLAW_EXTENSION_REVOKED) {
                reusable = &manager->slots[index];
            } else {
                return NULL;
            }
        }
    }
    return reusable;
}

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_extension_install(companion_s3_espclaw_extension_manager_t *manager,
                                       const companion_s3_espclaw_extension_manifest_t *manifest,
                                       const companion_s3_espclaw_extension_session_t *session) {
    companion_s3_espclaw_extension_slot_t *slot;

    if (manager == NULL || manifest == NULL || session == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!manager->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    if (!is_administrator(session)) {
        return session->authenticated ? COMPANION_S3_ESPCLAW_EXTENSION_ADMIN_REQUIRED
                                      : COMPANION_S3_ESPCLAW_EXTENSION_AUTH_REQUIRED;
    }
    if (!companion_s3_espclaw_extension_manifest_valid(manifest, session->now_ms)) {
        return COMPANION_S3_ESPCLAW_EXTENSION_MANIFEST_REJECTED;
    }
    slot = find_install_slot(manager, manifest->extension_id);
    if (slot == NULL) {
        return find_slot(manager, manifest->extension_id) == NULL
                   ? COMPANION_S3_ESPCLAW_EXTENSION_SLOT_FULL
                   : COMPANION_S3_ESPCLAW_EXTENSION_ALREADY_EXISTS;
    }
    *slot = (companion_s3_espclaw_extension_slot_t){
        .manifest = *manifest,
        .remaining = manifest->quota,
        .state = COMPANION_S3_ESPCLAW_EXTENSION_INSTALLED,
    };
    return COMPANION_S3_ESPCLAW_EXTENSION_OK;
}

companion_s3_espclaw_extension_reason_t companion_s3_espclaw_extension_set_enabled(
    companion_s3_espclaw_extension_manager_t *manager, uint32_t extension_id, bool enabled,
    const companion_s3_espclaw_extension_session_t *session) {
    companion_s3_espclaw_extension_slot_t *slot;

    if (manager == NULL || session == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!manager->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    if (!is_administrator(session)) {
        return session->authenticated ? COMPANION_S3_ESPCLAW_EXTENSION_ADMIN_REQUIRED
                                      : COMPANION_S3_ESPCLAW_EXTENSION_AUTH_REQUIRED;
    }
    slot = find_slot(manager, extension_id);
    if (slot == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_FOUND;
    }
    if (slot->state == COMPANION_S3_ESPCLAW_EXTENSION_REVOKED ||
        slot->state == COMPANION_S3_ESPCLAW_EXTENSION_FAULTED) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_STATE;
    }
    slot->state =
        enabled ? COMPANION_S3_ESPCLAW_EXTENSION_ENABLED : COMPANION_S3_ESPCLAW_EXTENSION_DISABLED;
    return COMPANION_S3_ESPCLAW_EXTENSION_OK;
}

companion_s3_espclaw_extension_reason_t
companion_s3_espclaw_extension_revoke(companion_s3_espclaw_extension_manager_t *manager,
                                      uint32_t extension_id,
                                      const companion_s3_espclaw_extension_session_t *session) {
    companion_s3_espclaw_extension_slot_t *slot;

    if (manager == NULL || session == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT;
    }
    if (!manager->initialized) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED;
    }
    if (!is_administrator(session)) {
        return session->authenticated ? COMPANION_S3_ESPCLAW_EXTENSION_ADMIN_REQUIRED
                                      : COMPANION_S3_ESPCLAW_EXTENSION_AUTH_REQUIRED;
    }
    slot = find_slot(manager, extension_id);
    if (slot == NULL) {
        return COMPANION_S3_ESPCLAW_EXTENSION_NOT_FOUND;
    }
    slot->state = COMPANION_S3_ESPCLAW_EXTENSION_REVOKED;
    slot->remaining = (companion_s3_espclaw_extension_quota_t){0};
    slot->active_calls = 0U;
    slot->has_last_request = false;
    return COMPANION_S3_ESPCLAW_EXTENSION_OK;
}

companion_s3_espclaw_extension_state_t
companion_s3_espclaw_extension_state(const companion_s3_espclaw_extension_manager_t *manager,
                                     uint32_t extension_id) {
    size_t index;

    if (manager == NULL || extension_id == 0U) {
        return COMPANION_S3_ESPCLAW_EXTENSION_EMPTY;
    }
    for (index = 0U; index < COMPANION_S3_ESPCLAW_EXTENSION_MAX; ++index) {
        if (manager->slots[index].state != COMPANION_S3_ESPCLAW_EXTENSION_EMPTY &&
            manager->slots[index].manifest.extension_id == extension_id) {
            return manager->slots[index].state;
        }
    }
    return COMPANION_S3_ESPCLAW_EXTENSION_EMPTY;
}

static bool usage_fits(const companion_s3_espclaw_extension_quota_t *remaining,
                       const companion_s3_espclaw_extension_quota_t *usage) {
    return remaining != NULL && usage != NULL && usage->cpu_ms != 0U &&
           usage->cpu_ms <= remaining->cpu_ms &&
           usage->storage_read_bytes <= remaining->storage_read_bytes &&
           usage->storage_write_bytes <= remaining->storage_write_bytes &&
           usage->network_requests <= remaining->network_requests &&
           usage->network_bytes <= remaining->network_bytes &&
           usage->audio_ms <= remaining->audio_ms && usage->ui_bytes <= remaining->ui_bytes;
}

static void subtract_usage(companion_s3_espclaw_extension_quota_t *remaining,
                           const companion_s3_espclaw_extension_quota_t *usage) {
    remaining->cpu_ms -= usage->cpu_ms;
    remaining->storage_read_bytes -= usage->storage_read_bytes;
    remaining->storage_write_bytes -= usage->storage_write_bytes;
    remaining->network_requests -= usage->network_requests;
    remaining->network_bytes -= usage->network_bytes;
    remaining->audio_ms -= usage->audio_ms;
    remaining->ui_bytes -= usage->ui_bytes;
}

static bool capability_is_known_and_single(uint32_t capability) {
    return capability != 0U &&
           (capability & ~COMPANION_S3_ESPCLAW_EXTENSION_CAP_KNOWN_MASK) == 0U &&
           (capability & (capability - 1U)) == 0U;
}

static bool capability_requires_privacy_admission(uint32_t capability) {
    return capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_PHOTO ||
           capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_AUDIO_INPUT ||
           capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_PERCEPTION;
}

static bool capability_usage_is_well_formed(uint32_t capability,
                                            const companion_s3_espclaw_extension_quota_t *usage) {
    if (usage == NULL ||
        usage->storage_read_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_STORAGE_BYTES ||
        usage->storage_write_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_STORAGE_BYTES ||
        usage->network_requests > COMPANION_S3_ESPCLAW_EXTENSION_MAX_NETWORK_REQUESTS ||
        usage->network_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_NETWORK_BYTES ||
        usage->audio_ms > COMPANION_S3_ESPCLAW_EXTENSION_MAX_AUDIO_MS ||
        usage->ui_bytes > COMPANION_S3_ESPCLAW_EXTENSION_MAX_UI_BYTES) {
        return false;
    }
    if (capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_READ &&
        usage->storage_read_bytes == 0U) {
        return false;
    }
    if (capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_STORAGE_WRITE &&
        usage->storage_write_bytes == 0U) {
        return false;
    }
    if (capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_NETWORK &&
        (usage->network_requests == 0U || usage->network_bytes == 0U)) {
        return false;
    }
    if ((capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_AUDIO_INPUT ||
         capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_SPEAK) &&
        usage->audio_ms == 0U) {
        return false;
    }
    if (capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_UI && usage->ui_bytes == 0U) {
        return false;
    }
    return true;
}

static bool capability_allowed(const companion_s3_espclaw_extension_slot_t *slot,
                               const companion_s3_espclaw_extension_session_t *session,
                               uint32_t capability) {
    const uint32_t allowed = session->role == COMPANION_ROLE_ADMINISTRATOR
                                 ? slot->manifest.requested_capabilities
                                 : slot->manifest.member_capabilities;

    return (allowed & capability) == capability;
}

companion_s3_espclaw_extension_result_t
companion_s3_espclaw_extension_submit(companion_s3_espclaw_extension_manager_t *manager,
                                      const companion_s3_espclaw_extension_session_t *session,
                                      const companion_s3_espclaw_extension_request_t *request,
                                      companion_s3_espclaw_extension_owner_fn owner,
                                      void *owner_context) {
    companion_s3_espclaw_extension_slot_t *slot;
    companion_s3_espclaw_extension_quota_t candidate;
    companion_s3_espclaw_extension_token_t token;
    companion_s3_espclaw_extension_service_request_t service_request;
    companion_s3_espclaw_extension_owner_result_t owner_result;
    uint32_t operation_capability;

    if (manager == NULL || session == NULL || request == NULL) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT, false);
    }
    if (!manager->initialized) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_NOT_INITIALIZED, false);
    }
    if (!session->authenticated || !role_is_authenticated(session->role) ||
        session->session_id == 0U) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_AUTH_REQUIRED, false);
    }
    if (request->request_id == 0U || request->extension_id == 0U ||
        request->now_ms != session->now_ms) {
        /* The session owner supplies one authoritative monotonic timestamp for
         * the admission decision; a service cannot substitute its own clock. */
        return result(COMPANION_S3_ESPCLAW_EXTENSION_INVALID_ARGUMENT, false);
    }
    slot = find_slot(manager, request->extension_id);
    if (slot == NULL) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_NOT_FOUND, false);
    }
    if (slot->state != COMPANION_S3_ESPCLAW_EXTENSION_ENABLED) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_NOT_ENABLED, false);
    }
    if (!timestamp_is_future(request->now_ms, slot->manifest.expires_at_ms)) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_EXPIRED, false);
    }
    operation_capability = companion_s3_espclaw_extension_operation_capability(request->operation);
    if (!capability_is_known_and_single(request->capability) || operation_capability == 0U ||
        operation_capability != request->capability ||
        !capability_allowed(slot, session, request->capability)) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_CAPABILITY_REJECTED, false);
    }
    if (!companion_s3_espclaw_extension_operation_payload_valid(
            request->operation, request->payload_length, request->payload)) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_PAYLOAD_REJECTED, false);
    }
    if (capability_requires_privacy_admission(request->capability) && !request->privacy_admitted) {
        /* The generic gateway consumes an already-admitted fact; it never
         * reimplements the remote privacy policy or grants access itself. */
        return result(COMPANION_S3_ESPCLAW_EXTENSION_CAPABILITY_REJECTED, false);
    }
    if (request->capability == COMPANION_S3_ESPCLAW_EXTENSION_CAP_HIGH_LEVEL_INTENT) {
        if (!request->requires_u5 || request->intent < COMPANION_INTENT_STOP ||
            request->intent >= COMPANION_INTENT_COUNT ||
            request->intent == COMPANION_INTENT_PHOTO_REQUEST ||
            request->intent == COMPANION_INTENT_SPEAK) {
            return result(COMPANION_S3_ESPCLAW_EXTENSION_INTENT_REJECTED, false);
        }
    } else if (request->requires_u5 || request->intent != COMPANION_INTENT_COUNT) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_INTENT_REJECTED, false);
    }
    if (!capability_usage_is_well_formed(request->capability, &request->usage) ||
        !usage_fits(&slot->remaining, &request->usage)) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_QUOTA_EXCEEDED, false);
    }
    if (slot->active_calls >= slot->manifest.quota.max_concurrent_calls) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_QUOTA_EXCEEDED, false);
    }
    if (slot->has_last_request && slot->last_session_id == session->session_id &&
        !request_is_newer(request->request_id, slot->last_request_id)) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_REPLAY, false);
    }
    if (owner == NULL) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_OWNER_REQUIRED, false);
    }
    candidate = slot->remaining;
    subtract_usage(&candidate, &request->usage);
    token = (companion_s3_espclaw_extension_token_t){
        .extension_id = slot->manifest.extension_id,
        .extension_version = slot->manifest.version,
        .session_id = session->session_id,
        .request_id = request->request_id,
        .capability = request->capability,
        .operation = request->operation,
        .expires_at_ms = slot->manifest.expires_at_ms,
    };
    service_request = (companion_s3_espclaw_extension_service_request_t){
        .extension_id = request->extension_id,
        .request_id = request->request_id,
        .capability = request->capability,
        .operation = request->operation,
        .payload_length = request->payload_length,
        .intent = request->intent,
        .requires_u5 = request->requires_u5,
    };
    if (request->payload_length != 0U) {
        (void)memcpy(service_request.payload, request->payload, request->payload_length);
    }
    ++slot->active_calls;
    owner_result = owner(owner_context, &token, &service_request);
    --slot->active_calls;
    if (owner_result == COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_REJECTED) {
        return (companion_s3_espclaw_extension_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_EXTENSION_OWNER_REJECTED,
            .token = token,
            .service_request = service_request,
        };
    }
    if (owner_result == COMPANION_S3_ESPCLAW_EXTENSION_OWNER_CALL_FAULT) {
        slot->state = COMPANION_S3_ESPCLAW_EXTENSION_FAULTED;
        slot->remaining = (companion_s3_espclaw_extension_quota_t){0};
        if (slot->fault_count < UINT8_MAX) {
            ++slot->fault_count;
        }
        return (companion_s3_espclaw_extension_result_t){
            .accepted = false,
            .reason = COMPANION_S3_ESPCLAW_EXTENSION_OWNER_FAULT,
            .token = token,
            .service_request = service_request,
        };
    }
    if (owner_result != COMPANION_S3_ESPCLAW_EXTENSION_OWNER_OK) {
        return result(COMPANION_S3_ESPCLAW_EXTENSION_OWNER_REJECTED, false);
    }
    slot->remaining = candidate;
    slot->last_session_id = session->session_id;
    slot->last_request_id = request->request_id;
    slot->has_last_request = true;
    return (companion_s3_espclaw_extension_result_t){
        .accepted = true,
        .reason = COMPANION_S3_ESPCLAW_EXTENSION_OK,
        .token = token,
        .service_request = service_request,
    };
}
