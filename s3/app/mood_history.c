#include "mood_history.h"

#include <string.h>

enum {
    MOOD_HISTORY_MAGIC = 0x314b574dU,
    MOOD_HISTORY_VERSION = 1U,
    MOOD_HISTORY_HEADER_BYTES = 12U,
    MOOD_HISTORY_BUCKET_BYTES = 13U,
    MOOD_HISTORY_CRC_OFFSET =
        MOOD_HISTORY_HEADER_BYTES + COMPANION_S3_MOOD_HISTORY_DAYS * MOOD_HISTORY_BUCKET_BYTES,
    MOOD_HISTORY_MIN_VALID_UNIX_SECONDS = 1577836800U
};

static void write_u32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static uint32_t read_u32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static uint32_t crc32_bytes(const uint8_t *bytes, size_t length) {
    uint32_t crc = UINT32_C(0xffffffff);

    for (size_t index = 0U; index < length; ++index) {
        crc ^= bytes[index];
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? UINT32_C(0xedb88320) : 0U);
        }
    }
    return ~crc;
}

static void clear_bucket(companion_s3_mood_day_bucket_t *bucket) {
    if (bucket != NULL) {
        (void)memset(bucket, 0, sizeof(*bucket));
    }
}

void companion_s3_mood_history_init(companion_s3_mood_history_t *history) {
    if (history != NULL) {
        (void)memset(history, 0, sizeof(*history));
    }
}

bool companion_s3_mood_history_record(companion_s3_mood_history_t *history, uint64_t unix_seconds,
                                      int16_t valence, uint16_t arousal) {
    const uint32_t day = (uint32_t)(unix_seconds / UINT64_C(86400));
    const uint32_t hour = (uint32_t)(unix_seconds / UINT64_C(3600));
    companion_s3_mood_day_bucket_t *bucket;

    if (history == NULL || unix_seconds < MOOD_HISTORY_MIN_VALID_UNIX_SECONDS || valence < -1000 ||
        valence > 1000 || arousal > 1000U ||
        (history->has_last_sample && hour <= history->last_sample_hour)) {
        return false;
    }

    bucket = &history->days[day % COMPANION_S3_MOOD_HISTORY_DAYS];
    if (bucket->sample_count != 0U && bucket->epoch_day > day) {
        return false;
    }
    if (bucket->sample_count == 0U || bucket->epoch_day != day) {
        clear_bucket(bucket);
        bucket->epoch_day = day;
    }
    if (bucket->sample_count >= COMPANION_S3_MOOD_HISTORY_MAX_SAMPLES_PER_DAY) {
        return false;
    }

    bucket->valence_sum += valence;
    bucket->arousal_sum += arousal;
    ++bucket->sample_count;
    history->last_sample_hour = hour;
    history->has_last_sample = true;
    (void)companion_s3_mood_history_expire(history, day);
    return true;
}

bool companion_s3_mood_history_expire(companion_s3_mood_history_t *history,
                                      uint32_t current_epoch_day) {
    const uint32_t first_retained_day =
        current_epoch_day >= COMPANION_S3_MOOD_HISTORY_DAYS - 1U
            ? current_epoch_day - (COMPANION_S3_MOOD_HISTORY_DAYS - 1U)
            : 0U;
    bool changed = false;

    if (history == NULL) {
        return false;
    }
    for (size_t index = 0U; index < COMPANION_S3_MOOD_HISTORY_DAYS; ++index) {
        companion_s3_mood_day_bucket_t *const bucket = &history->days[index];
        if (bucket->sample_count != 0U && bucket->epoch_day < first_retained_day) {
            clear_bucket(bucket);
            changed = true;
        }
    }
    return changed;
}

bool companion_s3_mood_history_encode(const companion_s3_mood_history_t *history, uint8_t *output,
                                      size_t output_capacity) {
    size_t offset = MOOD_HISTORY_HEADER_BYTES;

    if (history == NULL || output == NULL ||
        output_capacity < COMPANION_S3_MOOD_HISTORY_BLOB_BYTES) {
        return false;
    }
    (void)memset(output, 0, COMPANION_S3_MOOD_HISTORY_BLOB_BYTES);
    write_u32(output, MOOD_HISTORY_MAGIC);
    output[4] = (uint8_t)MOOD_HISTORY_VERSION;
    output[5] = 0U;
    output[6] = history->has_last_sample ? 1U : 0U;
    write_u32(output + 8U, history->last_sample_hour);

    for (size_t index = 0U; index < COMPANION_S3_MOOD_HISTORY_DAYS; ++index) {
        const companion_s3_mood_day_bucket_t *const bucket = &history->days[index];
        if (bucket->sample_count > COMPANION_S3_MOOD_HISTORY_MAX_SAMPLES_PER_DAY ||
            (bucket->sample_count == 0U &&
             (bucket->epoch_day != 0U || bucket->valence_sum != 0 || bucket->arousal_sum != 0U)) ||
            (bucket->sample_count != 0U &&
             (bucket->epoch_day % COMPANION_S3_MOOD_HISTORY_DAYS != index ||
              bucket->valence_sum < -(int32_t)bucket->sample_count * 1000 ||
              bucket->valence_sum > (int32_t)bucket->sample_count * 1000 ||
              bucket->arousal_sum > (uint32_t)bucket->sample_count * 1000U))) {
            return false;
        }
        write_u32(output + offset, bucket->epoch_day);
        write_u32(output + offset + 4U, (uint32_t)bucket->valence_sum);
        write_u32(output + offset + 8U, bucket->arousal_sum);
        output[offset + 12U] = bucket->sample_count;
        offset += MOOD_HISTORY_BUCKET_BYTES;
    }
    if ((!history->has_last_sample && history->last_sample_hour != 0U) ||
        (history->has_last_sample && history->last_sample_hour == 0U)) {
        return false;
    }
    write_u32(output + MOOD_HISTORY_CRC_OFFSET, crc32_bytes(output, MOOD_HISTORY_CRC_OFFSET));
    return true;
}

bool companion_s3_mood_history_decode(companion_s3_mood_history_t *history, const uint8_t *input,
                                      size_t input_length) {
    companion_s3_mood_history_t decoded = {0};
    size_t offset = MOOD_HISTORY_HEADER_BYTES;

    if (history == NULL || input == NULL || input_length != COMPANION_S3_MOOD_HISTORY_BLOB_BYTES ||
        read_u32(input) != MOOD_HISTORY_MAGIC || input[4] != MOOD_HISTORY_VERSION ||
        input[5] != 0U || input[6] > 1U || input[7] != 0U ||
        read_u32(input + MOOD_HISTORY_CRC_OFFSET) != crc32_bytes(input, MOOD_HISTORY_CRC_OFFSET)) {
        return false;
    }
    decoded.has_last_sample = input[6] == 1U;
    decoded.last_sample_hour = read_u32(input + 8U);
    if ((!decoded.has_last_sample && decoded.last_sample_hour != 0U) ||
        (decoded.has_last_sample && decoded.last_sample_hour == 0U)) {
        return false;
    }

    for (size_t index = 0U; index < COMPANION_S3_MOOD_HISTORY_DAYS; ++index) {
        companion_s3_mood_day_bucket_t *const bucket = &decoded.days[index];
        bucket->epoch_day = read_u32(input + offset);
        bucket->valence_sum = (int32_t)read_u32(input + offset + 4U);
        bucket->arousal_sum = read_u32(input + offset + 8U);
        bucket->sample_count = input[offset + 12U];
        if (bucket->sample_count > COMPANION_S3_MOOD_HISTORY_MAX_SAMPLES_PER_DAY ||
            (bucket->sample_count == 0U &&
             (bucket->epoch_day != 0U || bucket->valence_sum != 0 || bucket->arousal_sum != 0U)) ||
            (bucket->sample_count != 0U &&
             (bucket->epoch_day % COMPANION_S3_MOOD_HISTORY_DAYS != index ||
              bucket->valence_sum < -(int32_t)bucket->sample_count * 1000 ||
              bucket->valence_sum > (int32_t)bucket->sample_count * 1000 ||
              bucket->arousal_sum > (uint32_t)bucket->sample_count * 1000U ||
              !decoded.has_last_sample || bucket->epoch_day > decoded.last_sample_hour / 24U))) {
            return false;
        }
        offset += MOOD_HISTORY_BUCKET_BYTES;
    }
    *history = decoded;
    return true;
}
