#include "offline_dialogue.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static bool valid_act(companion_s3_dialogue_act_t act) {
    return act >= COMPANION_S3_DIALOGUE_UNKNOWN && act < COMPANION_S3_DIALOGUE_COUNT;
}

static bool valid_affect(companion_s3_dialogue_affect_t affect) {
    return affect >= COMPANION_S3_DIALOGUE_AFFECT_CALM &&
           affect < COMPANION_S3_DIALOGUE_AFFECT_COUNT;
}

static bool valid_style(companion_s3_dialogue_style_t style) {
    return style >= COMPANION_S3_DIALOGUE_STYLE_NEUTRAL &&
           style < COMPANION_S3_DIALOGUE_STYLE_COUNT;
}

static bool privacy_authorized(companion_local_voice_privacy_state_t state) {
    return state == COMPANION_LOCAL_VOICE_PRIVACY_AUTHORIZED;
}

static bool utf8_valid(const char *text, uint16_t bytes) {
    uint16_t index = 0U;

    if (text == NULL || bytes == 0U) {
        return false;
    }
    while (index < bytes) {
        const uint8_t lead = (uint8_t)text[index++];
        uint8_t continuation_count = 0U;
        uint8_t first_continuation_minimum = 0x80U;
        uint8_t first_continuation_maximum = 0xbfU;

        if (lead <= 0x7fU) {
            if (lead == 0U) {
                return false;
            }
            continue;
        }
        if (lead >= 0xc2U && lead <= 0xdfU) {
            continuation_count = 1U;
        } else if (lead >= 0xe0U && lead <= 0xefU) {
            continuation_count = 2U;
            if (lead == 0xe0U) {
                first_continuation_minimum = 0xa0U;
            } else if (lead == 0xedU) {
                first_continuation_maximum = 0x9fU;
            }
        } else if (lead >= 0xf0U && lead <= 0xf4U) {
            continuation_count = 3U;
            if (lead == 0xf0U) {
                first_continuation_minimum = 0x90U;
            } else if (lead == 0xf4U) {
                first_continuation_maximum = 0x8fU;
            }
        } else {
            return false;
        }
        if ((uint32_t)index + continuation_count > bytes) {
            return false;
        }
        for (uint8_t count = 0U; count < continuation_count; ++count) {
            const uint8_t continuation = (uint8_t)text[index++];
            if ((continuation & 0xc0U) != 0x80U ||
                (count == 0U && (continuation < first_continuation_minimum ||
                                 continuation > first_continuation_maximum))) {
                return false;
            }
        }
    }
    return true;
}

static bool timestamp_current(uint32_t now_ms, uint32_t timestamp_ms, uint32_t ttl_ms) {
    const uint32_t elapsed = now_ms - timestamp_ms;

    return ttl_ms != 0U && elapsed < COMPANION_MAX_MONOTONIC_INTERVAL_MS && elapsed <= ttl_ms;
}

static bool session_expired(const companion_s3_offline_dialogue_t *dialogue, uint32_t now_ms) {
    const uint32_t elapsed = now_ms - dialogue->last_activity_ms;

    return dialogue->active && (elapsed >= COMPANION_MAX_MONOTONIC_INTERVAL_MS ||
                                elapsed >= COMPANION_S3_DIALOGUE_SESSION_TTL_MS);
}

static bool valid_intent(companion_intent_t intent) {
    return intent >= COMPANION_INTENT_STOP && intent < COMPANION_INTENT_COUNT;
}

static void reject(companion_s3_offline_dialogue_reply_t *reply,
                   companion_s3_dialogue_reason_t reason) {
    *reply = (companion_s3_offline_dialogue_reply_t){
        .accepted = false,
        .reason = reason,
        .act = COMPANION_S3_DIALOGUE_UNKNOWN,
        .intent = COMPANION_INTENT_STOP,
        .requires_tts = false,
    };
}

static bool write_temperature_text(companion_s3_offline_dialogue_reply_t *reply, const char *format,
                                   int16_t temperature_deci_c, int value, bool has_value) {
    const int32_t temperature = temperature_deci_c;
    const uint32_t magnitude_deci_c = (uint32_t)(temperature < 0 ? -temperature : temperature);
    const char *const sign = temperature < 0 ? "零下" : "";
    int written;

    if (has_value) {
        written = snprintf(reply->text, sizeof(reply->text), format, sign,
                           (int)(magnitude_deci_c / 10U), (int)(magnitude_deci_c % 10U), value);
    } else {
        written = snprintf(reply->text, sizeof(reply->text), format, sign,
                           (int)(magnitude_deci_c / 10U), (int)(magnitude_deci_c % 10U));
    }
    if (written < 0 || (size_t)written >= sizeof(reply->text)) {
        reject(reply, COMPANION_S3_DIALOGUE_TEXT_OVERFLOW);
        return false;
    }
    reply->text_bytes = (uint16_t)written;
    return true;
}

static bool write_literal(companion_s3_offline_dialogue_reply_t *reply, const char *text) {
    const size_t bytes = strlen(text);

    if (bytes == 0U || bytes > COMPANION_S3_DIALOGUE_MAX_TEXT_BYTES) {
        reject(reply, COMPANION_S3_DIALOGUE_TEXT_OVERFLOW);
        return false;
    }
    (void)memcpy(reply->text, text, bytes + 1U);
    reply->text_bytes = (uint16_t)bytes;
    return true;
}

static bool reply_status(companion_s3_offline_dialogue_reply_t *reply,
                         const companion_s3_offline_dialogue_projection_t *projection) {
    if (!projection->environment_valid) {
        return write_literal(reply, "我的状态正常，但环境数据暂时不可用。");
    }
    if (projection->affect == COMPANION_S3_DIALOGUE_AFFECT_POSITIVE) {
        return write_temperature_text(reply, "我现在很开心，室温%s%d.%d度。",
                                      projection->temperature_deci_c, 0, false);
    }
    if (projection->affect == COMPANION_S3_DIALOGUE_AFFECT_CONCERNED) {
        return write_temperature_text(reply, "我正在关注环境，室温%s%d.%d度。",
                                      projection->temperature_deci_c, 0, false);
    }
    return write_temperature_text(reply, "我在这里陪着你，室温%s%d.%d度。",
                                  projection->temperature_deci_c, 0, false);
}

static bool set_status_intent(companion_s3_offline_dialogue_reply_t *reply) {
    if (reply == NULL) {
        return false;
    }
    reply->intent = COMPANION_INTENT_STATUS_REQUEST;
    return true;
}

static bool reply_for(companion_s3_offline_dialogue_reply_t *reply,
                      const companion_s3_offline_dialogue_semantic_t *semantic,
                      const companion_s3_offline_dialogue_projection_t *projection) {
    switch (semantic->act) {
    case COMPANION_S3_DIALOGUE_GREETING:
        if (!write_literal(reply, "你好，我在呢。")) {
            return false;
        }
        reply->intent = COMPANION_INTENT_STATUS_REQUEST;
        return true;
    case COMPANION_S3_DIALOGUE_STATUS:
        return reply_status(reply, projection) && set_status_intent(reply);
    case COMPANION_S3_DIALOGUE_ENVIRONMENT:
        if (!projection->environment_valid) {
            return write_literal(reply, "我还没有可用的环境数据。") && set_status_intent(reply);
        }
        return write_temperature_text(reply, "现在是%s%d.%d度，湿度%d%%。",
                                      projection->temperature_deci_c,
                                      (int)projection->humidity_percent, true) &&
               set_status_intent(reply);
    case COMPANION_S3_DIALOGUE_COMFORT:
        if (projection->style == COMPANION_S3_DIALOGUE_STYLE_GENTLE ||
            projection->style == COMPANION_S3_DIALOGUE_STYLE_WARM) {
            return write_literal(reply, "我在这里，想和我说说吗？") && set_status_intent(reply);
        }
        return write_literal(reply, "我在听。") && set_status_intent(reply);
    case COMPANION_S3_DIALOGUE_EXPRESSION:
        return write_literal(reply, "好的，我会换一个表情。") && set_status_intent(reply);
    case COMPANION_S3_DIALOGUE_SAFE_ACTION:
        if (!projection->action_allowed || !valid_intent(semantic->requested_intent) ||
            !valid_intent(projection->action_intent) ||
            semantic->requested_intent != projection->action_intent) {
            reject(reply, COMPANION_S3_DIALOGUE_ACTION_REJECTED);
            return false;
        }
        if (!write_literal(reply, "我会把这个请求交给安全系统确认。")) {
            return false;
        }
        reply->intent = semantic->requested_intent;
        return true;
    case COMPANION_S3_DIALOGUE_UNKNOWN:
        return write_literal(reply, "我没有完全听懂，可以换一种说法吗？") &&
               set_status_intent(reply);
    case COMPANION_S3_DIALOGUE_REPEAT:
    case COMPANION_S3_DIALOGUE_COUNT:
    default:
        return false;
    }
}

void companion_s3_offline_dialogue_init(companion_s3_offline_dialogue_t *dialogue) {
    if (dialogue != NULL) {
        *dialogue = (companion_s3_offline_dialogue_t){0};
    }
}

bool companion_s3_offline_dialogue_handle(
    companion_s3_offline_dialogue_t *dialogue,
    const companion_s3_offline_dialogue_semantic_t *semantic,
    const companion_s3_offline_dialogue_projection_t *projection, uint32_t now_ms,
    companion_s3_offline_dialogue_reply_t *reply) {
    if (reply == NULL) {
        return false;
    }
    reject(reply, COMPANION_S3_DIALOGUE_INVALID_INPUT);
    if (dialogue == NULL || semantic == NULL || projection == NULL || !valid_act(semantic->act) ||
        semantic->asr_confidence > 1000U ||
        semantic->transcript_bytes > COMPANION_S3_DIALOGUE_MAX_TRANSCRIPT_BYTES ||
        !valid_affect(projection->affect) || !valid_style(projection->style) ||
        projection->display_name_bytes > COMPANION_S3_DIALOGUE_MAX_DISPLAY_NAME_BYTES) {
        return false;
    }
    if (!privacy_authorized(semantic->physical_privacy) ||
        !privacy_authorized(semantic->logical_privacy)) {
        reject(reply, COMPANION_S3_DIALOGUE_PRIVACY_REJECTED);
        return false;
    }
    if (!utf8_valid(semantic->transcript, semantic->transcript_bytes)) {
        reject(reply, COMPANION_S3_DIALOGUE_UTF8_REJECTED);
        return false;
    }
    if (semantic->act == COMPANION_S3_DIALOGUE_REPEAT && session_expired(dialogue, now_ms)) {
        dialogue->active = false;
        dialogue->history_count = 0U;
        dialogue->last_reply_bytes = 0U;
        reject(reply, COMPANION_S3_DIALOGUE_SESSION_EXPIRED);
        return false;
    }
    if (!projection->valid ||
        !timestamp_current(now_ms, projection->timestamp_ms, projection->ttl_ms) ||
        !timestamp_current(now_ms, semantic->timestamp_ms, projection->ttl_ms)) {
        reject(reply, COMPANION_S3_DIALOGUE_STATE_UNAVAILABLE);
        return false;
    }
    if (semantic->act == COMPANION_S3_DIALOGUE_REPEAT) {
        if (!dialogue->active || dialogue->last_reply_bytes == 0U) {
            reject(reply, COMPANION_S3_DIALOGUE_SESSION_EXPIRED);
            return false;
        }
        (void)memcpy(reply->text, dialogue->last_reply, dialogue->last_reply_bytes + 1U);
        reply->text_bytes = dialogue->last_reply_bytes;
        reply->intent = COMPANION_INTENT_STATUS_REQUEST;
    } else if (!reply_for(reply, semantic, projection)) {
        return false;
    }
    reply->accepted = true;
    reply->reason = COMPANION_S3_DIALOGUE_OK;
    reply->act = semantic->act;
    reply->requires_tts = true;
    dialogue->active = true;
    dialogue->last_activity_ms = now_ms;
    if (semantic->act != COMPANION_S3_DIALOGUE_REPEAT) {
        (void)memcpy(dialogue->last_reply, reply->text, reply->text_bytes + 1U);
        dialogue->last_reply_bytes = reply->text_bytes;
    }
    if (dialogue->history_count < COMPANION_S3_DIALOGUE_MAX_HISTORY) {
        ++dialogue->history_count;
    }
    return true;
}
