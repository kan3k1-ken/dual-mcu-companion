#ifndef COMPANION_S3_ALARM_SERVICE_H
#define COMPANION_S3_ALARM_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_ALARM_MAX_ITEMS 16U
#define COMPANION_S3_ALARM_LABEL_BYTES 97U
#define COMPANION_S3_ALARM_MIN_UNIX_SECONDS INT64_C(1704067200)
#define COMPANION_S3_ALARM_MAX_UNIX_SECONDS INT64_C(4102444800)

typedef struct {
    uint32_t id;
    uint32_t claimed_day;
    uint16_t minute_of_day;
    bool enabled;
    char label[COMPANION_S3_ALARM_LABEL_BYTES];
} companion_s3_alarm_item_t;

typedef struct {
    companion_s3_alarm_item_t items[COMPANION_S3_ALARM_MAX_ITEMS];
} companion_s3_alarm_state_t;

typedef bool (*companion_s3_alarm_save_fn)(void *context, const companion_s3_alarm_state_t *state);

typedef struct {
    companion_s3_alarm_state_t state;
    companion_s3_alarm_state_t staged;
    companion_s3_alarm_save_fn save;
    void *save_context;
    int64_t unix_seconds;
    uint64_t synced_at_ms;
    uint64_t attempted_at_ms[COMPANION_S3_ALARM_MAX_ITEMS];
    uint32_t pending_day[COMPANION_S3_ALARM_MAX_ITEMS];
    int16_t utc_offset_minutes;
    bool clock_set;
    bool loaded;
} companion_s3_alarm_service_t;

/* Callers serialize service access. Save must durably replace the whole state
 * before returning true. A failed save leaves the live state unchanged. */
void companion_s3_alarm_init(companion_s3_alarm_service_t *service, companion_s3_alarm_save_fn save,
                             void *context);
bool companion_s3_alarm_restore(companion_s3_alarm_service_t *service,
                                const companion_s3_alarm_state_t *state);
bool companion_s3_alarm_item_valid(const companion_s3_alarm_item_t *item);
/* Bound recursive parsing to the stored schema's three container levels and
 * reject embedded NUL escapes that cJSON strings would silently truncate. */
bool companion_s3_alarm_json_text_valid(const char *text, size_t bytes);
const char *companion_s3_alarm_upsert(companion_s3_alarm_service_t *service,
                                      const companion_s3_alarm_item_t *item);
const char *companion_s3_alarm_remove(companion_s3_alarm_service_t *service, uint32_t id);
bool companion_s3_alarm_set_clock(companion_s3_alarm_service_t *service, int64_t unix_seconds,
                                  int utc_offset_minutes, uint64_t now_ms);
bool companion_s3_alarm_clock_ready(const companion_s3_alarm_service_t *service, uint64_t now_ms);
/* Marks the occurrence durably before returning it, suppressing repeats across
 * reboot/time rollback. Failed playback retries in this boot within its minute.
 * A power cut between the durable claim and playback can miss that occurrence. */
bool companion_s3_alarm_take_due(companion_s3_alarm_service_t *service, uint64_t now_ms,
                                 companion_s3_alarm_item_t *item);
void companion_s3_alarm_complete(companion_s3_alarm_service_t *service, uint32_t id,
                                 uint32_t claimed_day);

#endif
