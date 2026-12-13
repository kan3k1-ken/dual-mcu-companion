#include "alarm_service.h"
#include "local_model_utf8.h"

#include <string.h>

void companion_s3_alarm_init(companion_s3_alarm_service_t *service, companion_s3_alarm_save_fn save,
                             void *context) {
    if (service != NULL) {
        *service = (companion_s3_alarm_service_t){.save = save, .save_context = context};
    }
}

bool companion_s3_alarm_json_text_valid(const char *text, size_t bytes) {
    if (text == NULL || bytes == 0U || memchr(text, '\0', bytes) != NULL) {
        return false;
    }
    unsigned depth = 0U;
    bool in_string = false;
    for (size_t i = 0U; i < bytes; ++i) {
        if (in_string && text[i] == '\\') {
            if (bytes - i >= 6U && memcmp(&text[i + 1U], "u0000", 5U) == 0) {
                return false;
            }
            ++i;
        } else if (text[i] == '"') {
            in_string = !in_string;
        } else if (!in_string) {
            if (text[i] == '{' || text[i] == '[') {
                /* Stored schedules use object -> array -> item object. */
                if (++depth > 3U) {
                    return false;
                }
            } else if (text[i] == '}' || text[i] == ']') {
                if (depth == 0U) {
                    return false;
                }
                --depth;
            }
        }
    }
    return depth == 0U && !in_string;
}

bool companion_s3_alarm_item_valid(const companion_s3_alarm_item_t *item) {
    if (item == NULL || item->id == 0U || item->minute_of_day >= 1440U || item->label[0] == '\0' ||
        memchr(item->label, '\0', sizeof(item->label)) == NULL) {
        return false;
    }
    if (!companion_s3_local_model_utf8_validate(item->label, strlen(item->label))) {
        return false;
    }
    for (size_t i = 0U; item->label[i] != '\0'; ++i) {
        if ((unsigned char)item->label[i] < 0x20U) {
            return false;
        }
    }
    return true;
}

bool companion_s3_alarm_restore(companion_s3_alarm_service_t *service,
                                const companion_s3_alarm_state_t *state) {
    if (service == NULL || state == NULL) {
        return false;
    }
    for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
        const companion_s3_alarm_item_t *item = &state->items[i];
        if (item->id == 0U) {
            continue;
        }
        if (!companion_s3_alarm_item_valid(item) || item->claimed_day > 50000U) {
            return false;
        }
        for (size_t j = 0U; j < i; ++j) {
            if (state->items[j].id == item->id) {
                return false;
            }
        }
    }
    service->state = *state;
    (void)memset(service->pending_day, 0, sizeof(service->pending_day));
    service->loaded = true;
    return true;
}

static bool save_state(companion_s3_alarm_service_t *service,
                       const companion_s3_alarm_state_t *state) {
    if (service->save == NULL || !service->save(service->save_context, state)) {
        return false;
    }
    service->state = *state;
    return true;
}

const char *companion_s3_alarm_upsert(companion_s3_alarm_service_t *service,
                                      const companion_s3_alarm_item_t *item) {
    size_t slot = COMPANION_S3_ALARM_MAX_ITEMS;
    if (service == NULL || !companion_s3_alarm_item_valid(item)) {
        return "INVALID_REQUEST";
    }
    if (!service->loaded) {
        return "NOT_AVAILABLE";
    }
    for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
        if (service->state.items[i].id == item->id) {
            slot = i;
            break;
        }
        if (service->state.items[i].id == 0U && slot == COMPANION_S3_ALARM_MAX_ITEMS) {
            slot = i;
        }
    }
    if (slot == COMPANION_S3_ALARM_MAX_ITEMS) {
        return "CAPACITY_REACHED";
    }
    const companion_s3_alarm_item_t *current = &service->state.items[slot];
    if (current->id == item->id && current->minute_of_day == item->minute_of_day &&
        current->enabled == item->enabled && strcmp(current->label, item->label) == 0) {
        return "OK";
    }
    service->staged = service->state;
    const uint32_t claimed_day = current->id == item->id ? current->claimed_day : 0U;
    service->staged.items[slot] = *item;
    service->staged.items[slot].claimed_day = claimed_day;
    if (!save_state(service, &service->staged)) {
        return "PERSISTENCE_FAILED";
    }
    service->pending_day[slot] = 0U;
    return "OK";
}

const char *companion_s3_alarm_remove(companion_s3_alarm_service_t *service, uint32_t id) {
    if (service == NULL || id == 0U) {
        return "INVALID_REQUEST";
    }
    if (!service->loaded) {
        return "NOT_AVAILABLE";
    }
    for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
        if (service->state.items[i].id == id) {
            service->staged = service->state;
            service->staged.items[i] = (companion_s3_alarm_item_t){0};
            if (!save_state(service, &service->staged)) {
                return "PERSISTENCE_FAILED";
            }
            service->pending_day[i] = 0U;
            return "OK";
        }
    }
    return "OK";
}

bool companion_s3_alarm_set_clock(companion_s3_alarm_service_t *service, int64_t unix_seconds,
                                  int utc_offset_minutes, uint64_t now_ms) {
    if (service == NULL || unix_seconds < COMPANION_S3_ALARM_MIN_UNIX_SECONDS ||
        unix_seconds >= COMPANION_S3_ALARM_MAX_UNIX_SECONDS || utc_offset_minutes < -720 ||
        utc_offset_minutes > 840) {
        return false;
    }
    service->unix_seconds = unix_seconds;
    service->utc_offset_minutes = (int16_t)utc_offset_minutes;
    service->synced_at_ms = now_ms;
    service->clock_set = true;
    return true;
}

bool companion_s3_alarm_clock_ready(const companion_s3_alarm_service_t *service, uint64_t now_ms) {
    return service != NULL && service->clock_set && now_ms >= service->synced_at_ms &&
           (now_ms - service->synced_at_ms) / 1000U <
               (uint64_t)(COMPANION_S3_ALARM_MAX_UNIX_SECONDS - service->unix_seconds);
}

bool companion_s3_alarm_take_due(companion_s3_alarm_service_t *service, uint64_t now_ms,
                                 companion_s3_alarm_item_t *due) {
    if (service == NULL || !service->loaded || due == NULL ||
        !companion_s3_alarm_clock_ready(service, now_ms)) {
        return false;
    }
    const int64_t local_seconds = service->unix_seconds +
                                  (int64_t)((now_ms - service->synced_at_ms) / 1000U) +
                                  (int64_t)service->utc_offset_minutes * 60;
    const uint32_t day = (uint32_t)(local_seconds / 86400);
    const uint16_t minute = (uint16_t)((local_seconds % 86400) / 60);
    for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
        companion_s3_alarm_item_t *item = &service->state.items[i];
        if (item->id == 0U || !item->enabled || item->minute_of_day != minute) {
            continue;
        }
        if (service->pending_day[i] != day) {
            if (item->claimed_day >= day) {
                continue;
            }
            service->staged = service->state;
            service->staged.items[i].claimed_day = day;
            if (!save_state(service, &service->staged)) {
                return false;
            }
            service->pending_day[i] = day;
        } else if (now_ms < service->attempted_at_ms[i] ||
                   now_ms - service->attempted_at_ms[i] < 5000U) {
            continue;
        }
        service->attempted_at_ms[i] = now_ms;
        *due = *item;
        return true;
    }
    return false;
}

void companion_s3_alarm_complete(companion_s3_alarm_service_t *service, uint32_t id,
                                 uint32_t claimed_day) {
    if (service == NULL) {
        return;
    }
    for (size_t i = 0U; i < COMPANION_S3_ALARM_MAX_ITEMS; ++i) {
        if (service->state.items[i].id == id && service->pending_day[i] == claimed_day) {
            service->pending_day[i] = 0U;
        }
    }
}
