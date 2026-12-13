#ifndef COMPANION_S3_MOOD_HISTORY_H
#define COMPANION_S3_MOOD_HISTORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_S3_MOOD_HISTORY_DAYS (7U)
#define COMPANION_S3_MOOD_HISTORY_MAX_SAMPLES_PER_DAY (24U)
#define COMPANION_S3_MOOD_HISTORY_BLOB_BYTES (107U)

typedef struct {
    uint32_t epoch_day;
    int32_t valence_sum;
    uint32_t arousal_sum;
    uint8_t sample_count;
} companion_s3_mood_day_bucket_t;

typedef struct {
    uint32_t last_sample_hour;
    bool has_last_sample;
    companion_s3_mood_day_bucket_t days[COMPANION_S3_MOOD_HISTORY_DAYS];
} companion_s3_mood_history_t;

void companion_s3_mood_history_init(companion_s3_mood_history_t *history);

/* Records no more than one accepted U5 projection per UTC hour. */
bool companion_s3_mood_history_record(companion_s3_mood_history_t *history, uint64_t unix_seconds,
                                      int16_t valence, uint16_t arousal);

/* Drops buckets older than the rolling seven-day window. */
bool companion_s3_mood_history_expire(companion_s3_mood_history_t *history,
                                      uint32_t current_epoch_day);

bool companion_s3_mood_history_encode(const companion_s3_mood_history_t *history, uint8_t *output,
                                      size_t output_capacity);
bool companion_s3_mood_history_decode(companion_s3_mood_history_t *history, const uint8_t *input,
                                      size_t input_length);

#endif
