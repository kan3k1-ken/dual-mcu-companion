#include "espclaw_wechat_protocol.h"

#include <stdio.h>
#include <string.h>

static const char *find_bytes(const char *json, size_t length, const char *needle,
                              size_t needle_length) {
    size_t i;
    if (json == NULL || needle == NULL || needle_length == 0U || needle_length > length) {
        return NULL;
    }
    for (i = 0U; i + needle_length <= length; ++i) {
        if (memcmp(json + i, needle, needle_length) == 0) {
            return json + i;
        }
    }
    return NULL;
}

static bool locate_value(const char *json, size_t length, const char *key, const char **value,
                         size_t *remaining) {
    char quoted_key[96];
    int key_length;
    const char *cursor;
    const char *end;

    if (json == NULL || key == NULL || value == NULL || remaining == NULL ||
        strlen(key) + 3U >= sizeof(quoted_key)) {
        return false;
    }
    key_length = snprintf(quoted_key, sizeof(quoted_key), "\"%s\":", key);
    if (key_length <= 0) {
        return false;
    }
    cursor = find_bytes(json, length, quoted_key, (size_t)key_length);
    if (cursor == NULL) {
        return false;
    }
    cursor += key_length;
    end = json + length;
    while (cursor < end &&
           (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n')) {
        ++cursor;
    }
    if (cursor >= end) {
        return false;
    }
    *value = cursor;
    *remaining = (size_t)(end - cursor);
    return true;
}

static bool copy_string_value(const char *json, size_t length, const char *key, char *out,
                              size_t capacity, bool required) {
    const char *value;
    size_t remaining;
    size_t written = 0U;
    bool escaped = false;

    if (out == NULL || capacity == 0U || !locate_value(json, length, key, &value, &remaining)) {
        return !required;
    }
    if (*value != '"') {
        return false;
    }
    ++value;
    --remaining;
    while (remaining > 0U) {
        const unsigned char ch = (unsigned char)*value++;
        --remaining;
        if (!escaped && ch == '"') {
            out[written] = '\0';
            return true;
        }
        if (!escaped && ch == '\\') {
            escaped = true;
            continue;
        }
        if (written + 1U >= capacity) {
            return false;
        }
        if (escaped) {
            switch (ch) {
            case '"':
            case '\\':
            case '/':
                out[written++] = (char)ch;
                break;
            case 'n':
                out[written++] = '\n';
                break;
            case 'r':
                out[written++] = '\r';
                break;
            case 't':
                out[written++] = '\t';
                break;
            default:
                return false;
            }
            escaped = false;
        } else {
            out[written++] = (char)ch;
        }
    }
    return false;
}

static bool copy_scalar_value(const char *json, size_t length, const char *key, char *out,
                              size_t capacity, bool required) {
    const char *value;
    size_t remaining;
    size_t written = 0U;

    if (out == NULL || capacity == 0U || !locate_value(json, length, key, &value, &remaining)) {
        return !required;
    }
    if (*value == '"') {
        return copy_string_value(json, length, key, out, capacity, required);
    }
    while (remaining > 0U &&
           ((*value >= '0' && *value <= '9') || (written == 0U && *value == '-'))) {
        if (written + 1U >= capacity) {
            return false;
        }
        out[written++] = *value++;
        --remaining;
    }
    if (written == 0U) {
        return false;
    }
    out[written] = '\0';
    return true;
}

static bool copy_optional_string(const char *json, size_t length, const char *key, char *out,
                                 size_t capacity) {
    return copy_string_value(json, length, key, out, capacity, false);
}

bool companion_s3_espclaw_wechat_parse_qr_start(const char *json, size_t length,
                                                companion_s3_espclaw_wechat_qr_t *out) {
    if (out == NULL) {
        return false;
    }
    (void)memset(out, 0, sizeof(*out));
    if (!copy_string_value(json, length, "qrcode", out->qrcode, sizeof(out->qrcode), true) ||
        !copy_string_value(json, length, "qrcode_img_content", out->qr_data_url,
                           sizeof(out->qr_data_url), true)) {
        out->status = COMPANION_S3_ESPCLAW_WECHAT_QR_INVALID;
        return false;
    }
    out->status = COMPANION_S3_ESPCLAW_WECHAT_QR_WAITING_SCAN;
    return true;
}

bool companion_s3_espclaw_wechat_parse_qr_status(const char *json, size_t length,
                                                 companion_s3_espclaw_wechat_qr_t *io) {
    char status[32] = {0};
    if (io == NULL || !copy_string_value(json, length, "status", status, sizeof(status), true)) {
        return false;
    }
    (void)copy_optional_string(json, length, "redirect_host", io->redirect_host,
                               sizeof(io->redirect_host));
    (void)copy_optional_string(json, length, "bot_token", io->bot_token, sizeof(io->bot_token));
    (void)copy_optional_string(json, length, "ilink_bot_id", io->ilink_bot_id,
                               sizeof(io->ilink_bot_id));
    (void)copy_optional_string(json, length, "ilink_user_id", io->ilink_user_id,
                               sizeof(io->ilink_user_id));
    (void)copy_optional_string(json, length, "baseurl", io->base_url, sizeof(io->base_url));
    if (strcmp(status, "wait") == 0) {
        io->status = COMPANION_S3_ESPCLAW_WECHAT_QR_WAITING_SCAN;
    } else if (strcmp(status, "scaned_but_redirect") == 0) {
        io->status = COMPANION_S3_ESPCLAW_WECHAT_QR_REDIRECTED;
    } else if (strcmp(status, "confirmed") == 0 || strcmp(status, "scanned") == 0) {
        io->status = COMPANION_S3_ESPCLAW_WECHAT_QR_CONFIRMED;
    } else if (strcmp(status, "expired") == 0) {
        io->status = COMPANION_S3_ESPCLAW_WECHAT_QR_EXPIRED;
    } else {
        io->status = COMPANION_S3_ESPCLAW_WECHAT_QR_ERROR;
    }
    return true;
}

bool companion_s3_espclaw_wechat_parse_poll(const char *json, size_t length,
                                            companion_s3_espclaw_wechat_poll_t *out) {
    const char *message_start;
    const char *items;
    const char *text_value;
    size_t message_length;
    size_t remaining;
    size_t text_remaining;
    const char *msgs;
    char group[COMPANION_S3_ESPCLAW_WECHAT_ID_CAPACITY] = {0};

    if (out == NULL || json == NULL) {
        return false;
    }
    (void)memset(out, 0, sizeof(*out));
    if (!copy_string_value(json, length, "get_updates_buf", out->next_cursor,
                           sizeof(out->next_cursor), true)) {
        return false;
    }
    msgs = find_bytes(json, length, "\"msgs\"", 6U);
    if (msgs == NULL) {
        return true;
    }
    message_start = find_bytes(msgs, (size_t)((json + length) - msgs), "{", 1U);
    if (message_start == NULL) {
        return true;
    }
    message_length = (size_t)((json + length) - message_start);
    if (!copy_string_value(message_start, message_length, "from_user_id", out->message.sender_id,
                           sizeof(out->message.sender_id), true) ||
        !copy_optional_string(message_start, message_length, "group_id", group, sizeof(group)) ||
        !copy_scalar_value(message_start, message_length, "message_id", out->message.message_id,
                           sizeof(out->message.message_id), true) ||
        !copy_optional_string(message_start, message_length, "context_token",
                              out->message.context_token, sizeof(out->message.context_token)) ||
        !locate_value(message_start, message_length, "item_list", &items, &remaining)) {
        return false;
    }
    if (group[0] != '\0') {
        (void)memcpy(out->message.chat_id, group, sizeof(group));
    } else {
        (void)memcpy(out->message.chat_id, out->message.sender_id, sizeof(out->message.chat_id));
    }
    /* Official ESP-Claw messages carry text under item_list[].text_item.text.
     * Media-only messages advance the cursor but are not exposed as text. */
    if (!locate_value(items, remaining, "text", &text_value, &text_remaining)) {
        out->message.text[0] = '\0';
        out->has_message = false;
        return true;
    }
    (void)text_value;
    (void)text_remaining;
    if (!copy_string_value(items, remaining, "text", out->message.text, sizeof(out->message.text),
                           true)) {
        return false;
    }
    out->has_message = true;
    return true;
}

static uint64_t hash_message_id(const char *value) {
    uint64_t hash = 1469598103934665603ULL;
    while (value != NULL && *value != '\0') {
        hash ^= (unsigned char)*value++;
        hash *= 1099511628211ULL;
    }
    return hash;
}

bool companion_s3_espclaw_wechat_poll_accept_message(
    companion_s3_espclaw_wechat_dedup_t *dedup, const companion_s3_espclaw_wechat_poll_t *poll) {
    uint64_t hash;
    size_t i;
    if (dedup == NULL || poll == NULL || !poll->has_message ||
        poll->message.message_id[0] == '\0') {
        return false;
    }
    hash = hash_message_id(poll->message.message_id);
    for (i = 0U; i < COMPANION_S3_ESPCLAW_WECHAT_DEDUP_CAPACITY; ++i) {
        if (dedup->hashes[i] == hash) {
            return false;
        }
    }
    dedup->hashes[dedup->next % COMPANION_S3_ESPCLAW_WECHAT_DEDUP_CAPACITY] = hash;
    dedup->next = (dedup->next + 1U) % COMPANION_S3_ESPCLAW_WECHAT_DEDUP_CAPACITY;
    return true;
}

static bool append_text(char *out, size_t capacity, size_t *offset, const char *text) {
    const size_t length = strlen(text);
    if (*offset > capacity || length >= capacity - *offset) {
        return false;
    }
    (void)memcpy(out + *offset, text, length);
    *offset += length;
    out[*offset] = '\0';
    return true;
}

static bool append_json_string(char *out, size_t capacity, size_t *offset, const char *text) {
    const unsigned char *cursor = (const unsigned char *)text;
    if (!append_text(out, capacity, offset, "\"")) {
        return false;
    }
    while (*cursor != 0U) {
        char escaped[3] = {0};
        if (*cursor == '"' || *cursor == '\\') {
            escaped[0] = '\\';
            escaped[1] = (char)*cursor;
            if (!append_text(out, capacity, offset, escaped))
                return false;
        } else if (*cursor == '\n') {
            if (!append_text(out, capacity, offset, "\\n"))
                return false;
        } else if (*cursor == '\r') {
            if (!append_text(out, capacity, offset, "\\r"))
                return false;
        } else {
            const char one[2] = {(char)*cursor, '\0'};
            if (!append_text(out, capacity, offset, one))
                return false;
        }
        ++cursor;
    }
    return append_text(out, capacity, offset, "\"");
}

bool companion_s3_espclaw_wechat_build_updates_request(const char *cursor, char *out,
                                                       size_t capacity, size_t *length) {
    size_t offset = 0U;
    if (cursor == NULL || out == NULL || length == NULL)
        return false;
    out[0] = '\0';
    if (!append_text(out, capacity, &offset, "{\"get_updates_buf\":") ||
        !append_json_string(out, capacity, &offset, cursor) ||
        !append_text(out, capacity, &offset,
                     ",\"base_info\":{\"channel_version\":\"esp-claw-wechat\"}}")) {
        return false;
    }
    *length = offset;
    return true;
}

bool companion_s3_espclaw_wechat_build_text_message_request(const char *chat_id,
                                                            const char *context_token,
                                                            const char *text, char *out,
                                                            size_t capacity, size_t *length) {
    size_t offset = 0U;
    if (chat_id == NULL || context_token == NULL || text == NULL || out == NULL || length == NULL) {
        return false;
    }
    out[0] = '\0';
    if (!append_text(out, capacity, &offset, "{\"msg\":{\"from_user_id\":\"\",\"to_user_id\":") ||
        !append_json_string(out, capacity, &offset, chat_id) ||
        !append_text(out, capacity, &offset,
                     ",\"client_id\":\"companion-core\",\"message_type\":2,\"message_state\":2,"
                     "\"context_token\":") ||
        !append_json_string(out, capacity, &offset, context_token) ||
        !append_text(out, capacity, &offset,
                     ",\"item_list\":[{\"type\":1,\"text_item\":{\"text\":") ||
        !append_json_string(out, capacity, &offset, text) ||
        !append_text(out, capacity, &offset,
                     "}}]},\"base_info\":{\"channel_version\":\"esp-claw-wechat\"}}")) {
        return false;
    }
    *length = offset;
    return true;
}

const char *companion_s3_espclaw_wechat_updates_endpoint(void) { return "/ilink/bot/getupdates"; }
const char *companion_s3_espclaw_wechat_send_endpoint(void) { return "/ilink/bot/sendmessage"; }
