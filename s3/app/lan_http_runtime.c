#include "lan_http_runtime.h"

#include "intent_gateway.h"

#include <stddef.h>
#include <string.h>

typedef struct {
    const uint8_t *bytes;
    size_t length;
    size_t offset;
} json_cursor_t;

typedef struct {
    const uint8_t *bytes;
    size_t length;
} json_string_view_t;

typedef struct {
    size_t member_count;
    bool has_intent;
    companion_intent_t intent;
    bool has_text;
    size_t text_length;
    const uint8_t *text_bytes;
} parsed_payload_t;

static void json_skip_whitespace(json_cursor_t *cursor) {
    while (cursor->offset < cursor->length) {
        uint8_t byte = cursor->bytes[cursor->offset];
        if (byte != (uint8_t)' ' && byte != (uint8_t)'\t' && byte != (uint8_t)'\r' &&
            byte != (uint8_t)'\n') {
            break;
        }
        ++cursor->offset;
    }
}

static bool json_take(json_cursor_t *cursor, uint8_t expected) {
    if (cursor->offset >= cursor->length || cursor->bytes[cursor->offset] != expected) {
        return false;
    }
    ++cursor->offset;
    return true;
}

static bool json_parse_string(json_cursor_t *cursor, json_string_view_t *value) {
    size_t start;

    if (!json_take(cursor, (uint8_t)'"') || value == NULL) {
        return false;
    }
    start = cursor->offset;
    while (cursor->offset < cursor->length) {
        uint8_t byte = cursor->bytes[cursor->offset];
        if (byte == (uint8_t)'"') {
            value->bytes = &cursor->bytes[start];
            value->length = cursor->offset - start;
            ++cursor->offset;
            return true;
        }
        /* The schema's keys and enum tokens are ASCII; no string decoding is needed. */
        if (byte == 0U || byte == (uint8_t)'\\' || byte < 0x20U) {
            return false;
        }
        ++cursor->offset;
    }
    return false;
}

static bool json_string_equals(json_string_view_t value, const char *literal) {
    size_t index = 0U;

    while (literal[index] != '\0') {
        if (index >= value.length || value.bytes[index] != (uint8_t)literal[index]) {
            return false;
        }
        ++index;
    }
    return index == value.length;
}

static bool json_parse_positive_u32(json_cursor_t *cursor, uint32_t *value) {
    uint32_t converted = 0U;
    size_t digits = 0U;

    if (cursor == NULL || value == NULL || cursor->offset >= cursor->length ||
        cursor->bytes[cursor->offset] < (uint8_t)'1' ||
        cursor->bytes[cursor->offset] > (uint8_t)'9') {
        return false;
    }
    while (cursor->offset < cursor->length) {
        uint8_t byte = cursor->bytes[cursor->offset];
        uint32_t digit;
        if (byte < (uint8_t)'0' || byte > (uint8_t)'9') {
            break;
        }
        digit = (uint32_t)(byte - (uint8_t)'0');
        if (converted > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        converted = converted * 10U + digit;
        ++cursor->offset;
        ++digits;
    }
    if (digits == 0U) {
        return false;
    }
    *value = converted;
    return true;
}

bool companion_s3_lan_http_parse_camera_privacy(const uint8_t *body, size_t length, bool *enabled) {
    json_cursor_t cursor = {.bytes = body, .length = length, .offset = 0U};
    json_string_view_t key;
    json_string_view_t value;
    if (body == NULL || enabled == NULL || length == 0U || length > 127U) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (!json_take(&cursor, '{')) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (!json_parse_string(&cursor, &key) || !json_string_equals(key, "camera")) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (!json_take(&cursor, ':')) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (!json_parse_string(&cursor, &value) ||
        (!json_string_equals(value, "enabled") && !json_string_equals(value, "disabled"))) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (!json_take(&cursor, '}')) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (cursor.offset != length) {
        return false;
    }
    *enabled = json_string_equals(value, "enabled");
    return true;
}

bool companion_s3_lan_http_runtime_set_camera_privacy(companion_s3_lan_http_runtime_t *runtime,
                                                      uint32_t session_id, uint32_t now_ms,
                                                      bool enabled) {
    companion_s3_privacy_context_t privacy;
    if (runtime == NULL || session_id == 0U || !runtime->policy.authenticated ||
        runtime->policy.role != COMPANION_ROLE_ADMINISTRATOR ||
        runtime->policy.session_id != session_id ||
        (uint32_t)(now_ms - runtime->policy.session_started_ms) >=
            COMPANION_S3_SESSION_MAX_AGE_MS) {
        return false;
    }
    if (enabled && runtime->privacy.camera != COMPANION_S3_PRIVACY_ENABLED) {
        return false;
    }
    /* LAN authorization cannot supply a physical camera state. */
    privacy = runtime->privacy;
    privacy.camera_scope = enabled;
    return companion_s3_lan_http_runtime_set_privacy(runtime, &privacy);
}

static bool parse_role_name(json_string_view_t value, companion_role_t *role) {
    if (role == NULL) {
        return false;
    }
    if (json_string_equals(value, "temporary_visitor")) {
        *role = COMPANION_ROLE_TEMPORARY;
    } else if (json_string_equals(value, "authorized_member")) {
        *role = COMPANION_ROLE_MEMBER;
    } else if (json_string_equals(value, "administrator")) {
        *role = COMPANION_ROLE_ADMINISTRATOR;
    } else {
        return false;
    }
    return true;
}

static bool parse_intent_name(json_string_view_t value, companion_intent_t *intent) {
    static const char *const names[COMPANION_INTENT_COUNT] = {
        "STOP", "DANCE", "LOOK_AT",       "MOVE_LINEAR",    "TURN",
        "POSE", "SPEAK", "PHOTO_REQUEST", "STATUS_REQUEST", "HOME_REQUEST",
    };

    if (intent == NULL) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_INTENT_COUNT; ++index) {
        if (json_string_equals(value, names[index])) {
            *intent = (companion_intent_t)index;
            return true;
        }
    }
    return false;
}

static bool parse_action_name(json_string_view_t value, companion_s3_remote_action_t *action) {
    static const char *const names[COMPANION_S3_REMOTE_ACTION_COUNT] = {
        "status", "environment", "text_request", "current_photo", "speak", "intent",
    };

    if (action == NULL) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_REMOTE_ACTION_COUNT; ++index) {
        if (json_string_equals(value, names[index])) {
            *action = (companion_s3_remote_action_t)index;
            return true;
        }
    }
    return false;
}

static bool parse_payload(json_cursor_t *cursor, size_t depth, parsed_payload_t *payload) {
    uint32_t seen = 0U;

    if (cursor == NULL || payload == NULL || depth > COMPANION_S3_LAN_HTTP_MAX_JSON_DEPTH ||
        !json_take(cursor, (uint8_t)'{')) {
        return false;
    }
    payload->member_count = 0U;
    payload->has_intent = false;
    payload->has_text = false;
    json_skip_whitespace(cursor);
    if (json_take(cursor, (uint8_t)'}')) {
        return true;
    }
    for (;;) {
        json_string_view_t key;
        uint32_t key_bit;

        json_skip_whitespace(cursor);
        if (!json_parse_string(cursor, &key)) {
            return false;
        }
        json_skip_whitespace(cursor);
        if (!json_take(cursor, (uint8_t)':')) {
            return false;
        }
        if (json_string_equals(key, "intent")) {
            key_bit = 1U;
        } else if (json_string_equals(key, "text")) {
            key_bit = 2U;
        } else {
            return false;
        }
        if ((seen & key_bit) != 0U) {
            return false;
        }
        seen |= key_bit;
        json_skip_whitespace(cursor);
        if (key_bit == 1U) {
            json_string_view_t intent_name;
            if (!json_parse_string(cursor, &intent_name) ||
                !parse_intent_name(intent_name, &payload->intent)) {
                return false;
            }
            payload->has_intent = true;
        } else {
            json_string_view_t text_value;
            if (!json_parse_string(cursor, &text_value) || text_value.length == 0U ||
                text_value.length > COMPANION_S3_LAN_HTTP_TEXT_CAPACITY) {
                return false;
            }
            payload->has_text = true;
            payload->text_length = text_value.length;
            payload->text_bytes = text_value.bytes;
        }
        ++payload->member_count;
        json_skip_whitespace(cursor);
        if (json_take(cursor, (uint8_t)'}')) {
            return true;
        }
        if (!json_take(cursor, (uint8_t)',')) {
            return false;
        }
    }
}

static bool action_intent_matches(companion_s3_remote_action_t action, companion_intent_t intent) {
    switch (action) {
    case COMPANION_S3_REMOTE_ACTION_STATUS:
    case COMPANION_S3_REMOTE_ACTION_ENVIRONMENT:
        return intent == COMPANION_INTENT_STATUS_REQUEST;
    case COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO:
        return intent == COMPANION_INTENT_PHOTO_REQUEST;
    case COMPANION_S3_REMOTE_ACTION_SPEAK:
        return intent == COMPANION_INTENT_SPEAK;
    case COMPANION_S3_REMOTE_ACTION_INTENT:
        return intent != COMPANION_INTENT_PHOTO_REQUEST && intent != COMPANION_INTENT_SPEAK;
    case COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST:
        /* Text is parsed for the dedicated online-AI admission path. It is
         * still rejected by the ordinary intent processor below. */
        return intent == COMPANION_INTENT_STOP;
    case COMPANION_S3_REMOTE_ACTION_COUNT:
    default:
        return false;
    }
}

bool companion_s3_lan_http_parse_body(const uint8_t *body, size_t body_length,
                                      companion_s3_lan_http_request_t *request) {
    enum {
        FIELD_SCHEMA_VERSION = 1U,
        FIELD_CHANNEL = 2U,
        FIELD_ACTION = 4U,
        FIELD_REQUEST_ID = 8U,
        FIELD_ROLE = 16U,
        FIELD_PAYLOAD = 32U,
        FIELD_ALL = 63U,
    };
    json_cursor_t cursor = {.bytes = body, .length = body_length, .offset = 0U};
    json_string_view_t string_value;
    parsed_payload_t payload = {0};
    companion_s3_lan_http_request_t parsed = {0};
    uint32_t seen = 0U;

    if (body == NULL || request == NULL || body_length == 0U ||
        body_length > COMPANION_S3_LAN_HTTP_BODY_CAPACITY) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (!json_take(&cursor, (uint8_t)'{')) {
        return false;
    }
    json_skip_whitespace(&cursor);
    if (json_take(&cursor, (uint8_t)'}')) {
        return false;
    }
    for (;;) {
        uint32_t field_bit;

        json_skip_whitespace(&cursor);
        if (!json_parse_string(&cursor, &string_value)) {
            return false;
        }
        json_skip_whitespace(&cursor);
        if (!json_take(&cursor, (uint8_t)':')) {
            return false;
        }
        if (json_string_equals(string_value, "schemaVersion")) {
            field_bit = FIELD_SCHEMA_VERSION;
        } else if (json_string_equals(string_value, "channel")) {
            field_bit = FIELD_CHANNEL;
        } else if (json_string_equals(string_value, "action")) {
            field_bit = FIELD_ACTION;
        } else if (json_string_equals(string_value, "requestId")) {
            field_bit = FIELD_REQUEST_ID;
        } else if (json_string_equals(string_value, "role")) {
            field_bit = FIELD_ROLE;
        } else if (json_string_equals(string_value, "payload")) {
            field_bit = FIELD_PAYLOAD;
        } else {
            return false;
        }
        if ((seen & field_bit) != 0U) {
            return false;
        }
        seen |= field_bit;
        json_skip_whitespace(&cursor);
        switch (field_bit) {
        case FIELD_SCHEMA_VERSION:
            if (!json_parse_positive_u32(&cursor, &parsed.schema_version)) {
                return false;
            }
            break;
        case FIELD_CHANNEL:
            if (!json_parse_string(&cursor, &string_value) ||
                !json_string_equals(string_value, "lan-pwa")) {
                return false;
            }
            break;
        case FIELD_ACTION:
            if (!json_parse_string(&cursor, &string_value) ||
                !parse_action_name(string_value, &parsed.action)) {
                return false;
            }
            break;
        case FIELD_REQUEST_ID:
            if (!json_parse_positive_u32(&cursor, &parsed.request_id)) {
                return false;
            }
            break;
        case FIELD_ROLE:
            if (!json_parse_string(&cursor, &string_value) ||
                !parse_role_name(string_value, &parsed.role)) {
                return false;
            }
            break;
        case FIELD_PAYLOAD:
            if (!parse_payload(&cursor, 2U, &payload)) {
                return false;
            }
            break;
        default:
            return false;
        }
        json_skip_whitespace(&cursor);
        if (json_take(&cursor, (uint8_t)'}')) {
            break;
        }
        if (!json_take(&cursor, (uint8_t)',')) {
            return false;
        }
    }
    json_skip_whitespace(&cursor);
    if (cursor.offset != cursor.length || seen != FIELD_ALL ||
        parsed.schema_version != COMPANION_S3_LAN_HTTP_SCHEMA_VERSION) {
        return false;
    }
    switch (parsed.action) {
    case COMPANION_S3_REMOTE_ACTION_STATUS:
    case COMPANION_S3_REMOTE_ACTION_ENVIRONMENT:
        if (payload.member_count != 0U) {
            return false;
        }
        parsed.intent = COMPANION_INTENT_STATUS_REQUEST;
        break;
    case COMPANION_S3_REMOTE_ACTION_CURRENT_PHOTO:
        if (payload.member_count != 0U) {
            return false;
        }
        parsed.intent = COMPANION_INTENT_PHOTO_REQUEST;
        break;
    case COMPANION_S3_REMOTE_ACTION_SPEAK:
        if (payload.member_count != 0U) {
            return false;
        }
        parsed.intent = COMPANION_INTENT_SPEAK;
        break;
    case COMPANION_S3_REMOTE_ACTION_INTENT:
        if (payload.member_count != 1U || !payload.has_intent) {
            return false;
        }
        parsed.intent = payload.intent;
        break;
    case COMPANION_S3_REMOTE_ACTION_TEXT_REQUEST:
        if (payload.member_count != 1U || !payload.has_text) {
            return false;
        }
        if (payload.text_length > UINT16_MAX || payload.text_bytes == NULL) {
            return false;
        }
        parsed.text_bytes = (uint16_t)payload.text_length;
        (void)memcpy(parsed.text, payload.text_bytes, payload.text_length);
        parsed.text[parsed.text_bytes] = '\0';
        parsed.intent = COMPANION_INTENT_STOP;
        break;
    case COMPANION_S3_REMOTE_ACTION_COUNT:
    default:
        return false;
    }
    if (!action_intent_matches(parsed.action, parsed.intent)) {
        return false;
    }
    *request = parsed;
    return true;
}

static bool valid_role(companion_role_t role) {
    return role > COMPANION_ROLE_UNKNOWN && role <= COMPANION_ROLE_ADMINISTRATOR;
}

static bool valid_connectivity(companion_s3_connectivity_t connectivity) {
    return connectivity >= COMPANION_S3_CONNECTIVITY_UNKNOWN &&
           connectivity <= COMPANION_S3_CONNECTIVITY_ONLINE;
}

static bool valid_privacy(companion_s3_privacy_state_t privacy) {
    return privacy >= COMPANION_S3_PRIVACY_UNKNOWN && privacy <= COMPANION_S3_PRIVACY_ENABLED;
}

static bool deadline_is_future(uint32_t now_ms, uint32_t deadline_ms) {
    uint32_t delta = deadline_ms - now_ms;
    return delta != 0U && delta < COMPANION_S3_MAX_MONOTONIC_INTERVAL_MS;
}

static bool request_is_valid(const companion_s3_lan_http_request_t *request,
                             const uint8_t *intent_frame, size_t intent_frame_capacity) {
    return request != NULL && intent_frame != NULL &&
           intent_frame_capacity >= COMPANION_UART_INTENT_FRAME_SIZE &&
           request->schema_version == COMPANION_S3_LAN_HTTP_SCHEMA_VERSION &&
           request->session_id != 0U && request->request_id != 0U && valid_role(request->role) &&
           request->action >= COMPANION_S3_REMOTE_ACTION_STATUS &&
           request->action < COMPANION_S3_REMOTE_ACTION_COUNT &&
           request->intent >= COMPANION_INTENT_STOP && request->intent < COMPANION_INTENT_COUNT &&
           deadline_is_future(request->now_ms, request->deadline_ms) &&
           action_intent_matches(request->action, request->intent);
}

static companion_s3_lan_http_result_t result_for(const companion_s3_lan_http_request_t *request,
                                                 companion_role_t actor_role, bool accepted,
                                                 companion_s3_lan_http_reason_t reason) {
    uint32_t request_id = 0U;
    uint32_t now_ms = 0U;

    if (request != NULL) {
        request_id = request->request_id;
        now_ms = request->now_ms;
    }
    if (!valid_role(actor_role)) {
        actor_role = COMPANION_ROLE_UNKNOWN;
    }
    return (companion_s3_lan_http_result_t){
        .accepted = accepted,
        .reason = reason,
        .audit =
            {
                .request_id = request_id,
                .actor_role = actor_role,
                .decision = accepted ? COMPANION_DECISION_ACCEPTED : COMPANION_DECISION_REJECTED,
                .event_timestamp_ms = now_ms,
            },
        .sequence = 0U,
        .intent_frame_length = 0U,
    };
}

static companion_s3_lan_http_reason_t reason_from_policy(companion_s3_remote_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_REMOTE_AUTH_REQUIRED:
        return COMPANION_S3_LAN_HTTP_AUTH_REQUIRED;
    case COMPANION_S3_REMOTE_PRIVACY_REQUIRED:
        return COMPANION_S3_LAN_HTTP_PRIVACY_DISABLED;
    case COMPANION_S3_REMOTE_ROLE_REJECTED:
        return COMPANION_S3_LAN_HTTP_RATE_LIMITED;
    case COMPANION_S3_REMOTE_OK:
    case COMPANION_S3_REMOTE_INVALID_INPUT:
    case COMPANION_S3_REMOTE_NEEDS_AGENT_NORMALIZATION:
    default:
        return COMPANION_S3_LAN_HTTP_INVALID_REQUEST;
    }
}

static companion_s3_lan_http_reason_t reason_from_agent(companion_s3_agent_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_AGENT_OFFLINE_FALLBACK:
        return COMPANION_S3_LAN_HTTP_OFFLINE;
    case COMPANION_S3_AGENT_AUTH_REQUIRED:
        return COMPANION_S3_LAN_HTTP_AUTH_REQUIRED;
    case COMPANION_S3_AGENT_PRIVACY_REQUIRED:
        return COMPANION_S3_LAN_HTTP_PRIVACY_DISABLED;
    case COMPANION_S3_AGENT_OK:
    case COMPANION_S3_AGENT_INVALID_INPUT:
    default:
        return COMPANION_S3_LAN_HTTP_INVALID_REQUEST;
    }
}

static bool requires_high_load(companion_intent_t intent) {
    return intent == COMPANION_INTENT_PHOTO_REQUEST || intent == COMPANION_INTENT_SPEAK;
}

static companion_s3_mode_t mode_for(companion_intent_t intent) {
    return intent == COMPANION_INTENT_PHOTO_REQUEST ? COMPANION_S3_MODE_REMOTE_OBSERVATION
                                                    : COMPANION_S3_MODE_CONVERSATION;
}

static companion_s3_service_t service_for(companion_intent_t intent) {
    return intent == COMPANION_INTENT_PHOTO_REQUEST ? COMPANION_S3_SERVICE_IMAGE_CAPTURE_OR_UPLOAD
                                                    : COMPANION_S3_SERVICE_VOICE_SESSION;
}

static uint32_t next_sequence(uint32_t last_sequence) {
    return last_sequence == UINT32_MAX ? 1U : last_sequence + 1U;
}

static uint32_t next_admission_generation(uint32_t generation) {
    return generation == UINT32_MAX ? 1U : generation + 1U;
}

static bool privacy_context_matches(const companion_s3_privacy_context_t *left,
                                    const companion_s3_privacy_context_t *right) {
    return left != NULL && right != NULL && left->camera == right->camera &&
           left->microphone == right->microphone && left->camera_scope == right->camera_scope &&
           left->microphone_scope == right->microphone_scope;
}

static bool session_identity_matches(const companion_s3_remote_policy_state_t *current,
                                     const companion_s3_remote_policy_state_t *candidate) {
    return current != NULL && candidate != NULL &&
           current->authenticated == candidate->authenticated && current->role == candidate->role &&
           current->session_id == candidate->session_id &&
           current->session_started_ms == candidate->session_started_ms;
}

void companion_s3_lan_http_runtime_init(companion_s3_lan_http_runtime_t *runtime) {
    if (runtime != NULL) {
        *runtime = (companion_s3_lan_http_runtime_t){
            .agent = {.connectivity = COMPANION_S3_CONNECTIVITY_UNKNOWN},
            .privacy =
                {
                    .camera = COMPANION_S3_PRIVACY_UNKNOWN,
                    .microphone = COMPANION_S3_PRIVACY_UNKNOWN,
                    .camera_scope = false,
                    .microphone_scope = false,
                },
            .scheduler =
                {
                    .mode = COMPANION_S3_MODE_STANDBY,
                    .active_service = COMPANION_S3_SERVICE_NONE,
                },
            .admission_generation = 1U,
        };
    }
}

bool companion_s3_lan_http_runtime_set_session(companion_s3_lan_http_runtime_t *runtime,
                                               companion_role_t role, uint32_t session_id,
                                               uint32_t started_ms, bool temporary_photo_granted) {
    companion_s3_remote_policy_state_t candidate;

    if (runtime == NULL || !valid_role(role) || session_id == 0U) {
        return false;
    }
    candidate = (companion_s3_remote_policy_state_t){
        .authenticated = true,
        .role = role,
        .session_id = session_id,
        .session_started_ms = started_ms,
        .temporary_photo_granted = temporary_photo_granted,
    };
    const bool same_identity = session_identity_matches(&runtime->policy, &candidate);
    const bool same_admission_facts = same_identity && runtime->policy.temporary_photo_granted ==
                                                           candidate.temporary_photo_granted;

    if (!same_admission_facts) {
        runtime->admission_generation = next_admission_generation(runtime->admission_generation);
    }
    if (same_identity) {
        /* Authentication metadata may be refreshed without resetting one-shot
         * photo consumption or administrator/channel rate-limit history. */
        candidate.wechat_photo_has_been_taken = runtime->policy.wechat_photo_has_been_taken;
        candidate.last_wechat_photo_ms = runtime->policy.last_wechat_photo_ms;
        candidate.administrator_photo_has_been_taken =
            runtime->policy.administrator_photo_has_been_taken;
        candidate.last_administrator_photo_ms = runtime->policy.last_administrator_photo_ms;
        if (same_admission_facts) {
            candidate.temporary_photo_has_been_taken =
                runtime->policy.temporary_photo_has_been_taken;
        }
    }
    runtime->policy = candidate;
    return true;
}

bool companion_s3_lan_http_runtime_set_connectivity(companion_s3_lan_http_runtime_t *runtime,
                                                    companion_s3_connectivity_t connectivity) {
    if (runtime == NULL || !valid_connectivity(connectivity)) {
        return false;
    }
    if (runtime->agent.connectivity != connectivity) {
        runtime->admission_generation = next_admission_generation(runtime->admission_generation);
    }
    runtime->agent.connectivity = connectivity;
    return true;
}

bool companion_s3_lan_http_runtime_set_privacy(companion_s3_lan_http_runtime_t *runtime,
                                               const companion_s3_privacy_context_t *privacy) {
    if (runtime == NULL || privacy == NULL || !valid_privacy(privacy->camera) ||
        !valid_privacy(privacy->microphone)) {
        return false;
    }
    if (!privacy_context_matches(&runtime->privacy, privacy)) {
        runtime->admission_generation = next_admission_generation(runtime->admission_generation);
    }
    runtime->privacy = *privacy;
    return true;
}

companion_s3_lan_http_result_t
companion_s3_lan_http_runtime_process(companion_s3_lan_http_runtime_t *runtime,
                                      const companion_s3_lan_http_request_t *request,
                                      uint8_t *intent_frame, size_t intent_frame_capacity) {
    companion_s3_lan_http_runtime_t candidate;
    companion_s3_remote_policy_request_t policy_request;
    companion_s3_remote_policy_result_t policy_result;
    companion_s3_agent_result_t agent_result;
    companion_intent_t normalized_intent;
    uint32_t sequence;
    size_t frame_length;

    if (runtime == NULL || !request_is_valid(request, intent_frame, intent_frame_capacity)) {
        return result_for(request, COMPANION_ROLE_UNKNOWN, false,
                          COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
    }

    candidate = *runtime;
    policy_request = (companion_s3_remote_policy_request_t){
        .entry =
            {
                .channel = COMPANION_S3_REMOTE_CHANNEL_LAN_PWA,
                .action = request->action,
                .role = request->role,
                .authenticated = candidate.policy.authenticated,
                .request_id = request->request_id,
                .intent = request->intent,
                .capture_allowed =
                    companion_s3_capture_allowed(&candidate.privacy, COMPANION_S3_CAPTURE_CAMERA) ==
                    COMPANION_S3_CAPTURE_ALLOWED,
            },
        .now_ms = request->now_ms,
        .session_id = request->session_id,
    };
    policy_result = companion_s3_remote_policy_admit(&candidate.policy, &policy_request);
    if (!policy_result.accepted) {
        return result_for(request, COMPANION_ROLE_UNKNOWN, false,
                          reason_from_policy(policy_result.reason));
    }

    agent_result =
        companion_s3_agent_admit(&candidate.agent, &policy_result.normalized.agent_request);
    if (!agent_result.accepted) {
        return result_for(request, candidate.policy.role, false,
                          reason_from_agent(agent_result.reason));
    }
    normalized_intent = policy_result.normalized.agent_request.intent;

    if (requires_high_load(normalized_intent)) {
        if (candidate.active_request_id != 0U) {
            return result_for(request, candidate.policy.role, false,
                              COMPANION_S3_LAN_HTTP_RESOURCE_BUSY);
        }
        const companion_s3_scheduler_result_t scheduler_result = companion_s3_scheduler_select(
            &candidate.scheduler, mode_for(normalized_intent), service_for(normalized_intent));
        if (!scheduler_result.accepted) {
            return result_for(request, candidate.policy.role, false,
                              scheduler_result.reason == COMPANION_S3_SCHEDULER_HIGH_LOAD_BUSY
                                  ? COMPANION_S3_LAN_HTTP_RESOURCE_BUSY
                                  : COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
        }
        candidate.active_request_id = request->request_id;
    }

    sequence = next_sequence(candidate.last_sequence);
    frame_length = companion_s3_intent_gateway_encode(normalized_intent, sequence,
                                                      request->deadline_ms, request->request_id,
                                                      intent_frame, intent_frame_capacity);
    if (frame_length != COMPANION_UART_INTENT_FRAME_SIZE) {
        return result_for(request, candidate.policy.role, false,
                          COMPANION_S3_LAN_HTTP_INVALID_REQUEST);
    }

    candidate.last_sequence = sequence;
    *runtime = candidate;
    companion_s3_lan_http_result_t result =
        result_for(request, candidate.policy.role, true, COMPANION_S3_LAN_HTTP_OK);
    result.sequence = sequence;
    result.intent_frame_length = frame_length;
    result.reservation_required = requires_high_load(normalized_intent);
    return result;
}

bool companion_s3_lan_http_runtime_release(companion_s3_lan_http_runtime_t *runtime,
                                           uint32_t request_id) {
    if (runtime == NULL || request_id == 0U || runtime->active_request_id != request_id) {
        return false;
    }
    if (!companion_s3_scheduler_release(&runtime->scheduler)) {
        return false;
    }
    runtime->active_request_id = 0U;
    return true;
}

const char *companion_s3_lan_http_reason_name(companion_s3_lan_http_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_LAN_HTTP_OK:
        return "OK";
    case COMPANION_S3_LAN_HTTP_AUTH_REQUIRED:
        return "AUTH_REQUIRED";
    case COMPANION_S3_LAN_HTTP_PRIVACY_DISABLED:
        return "PRIVACY_DISABLED";
    case COMPANION_S3_LAN_HTTP_RATE_LIMITED:
        return "RATE_LIMITED";
    case COMPANION_S3_LAN_HTTP_OFFLINE:
        return "OFFLINE";
    case COMPANION_S3_LAN_HTTP_RESOURCE_BUSY:
        return "RESOURCE_BUSY";
    case COMPANION_S3_LAN_HTTP_INVALID_REQUEST:
    default:
        return "INVALID_REQUEST";
    }
}

const char *companion_s3_lan_http_status_name(companion_s3_lan_http_reason_t reason) {
    switch (reason) {
    case COMPANION_S3_LAN_HTTP_OK:
        return "202 Accepted";
    case COMPANION_S3_LAN_HTTP_AUTH_REQUIRED:
        return "401 Unauthorized";
    case COMPANION_S3_LAN_HTTP_PRIVACY_DISABLED:
        return "403 Forbidden";
    case COMPANION_S3_LAN_HTTP_RATE_LIMITED:
        return "429 Too Many Requests";
    case COMPANION_S3_LAN_HTTP_OFFLINE:
    case COMPANION_S3_LAN_HTTP_RESOURCE_BUSY:
        return "503 Service Unavailable";
    case COMPANION_S3_LAN_HTTP_INVALID_REQUEST:
    default:
        return "400 Bad Request";
    }
}
