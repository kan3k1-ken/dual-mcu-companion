#ifndef COMPANION_S3_VIDEO_TUNING_H
#define COMPANION_S3_VIDEO_TUNING_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define COMPANION_S3_VIDEO_EXPERIMENT_MAX_FPS (30U)

typedef struct {
    uint16_t width;
    uint8_t quality;
} companion_s3_video_options_t;

static inline bool companion_s3_video_quality_valid(uint32_t quality) {
    return quality == 10U || quality == 12U || quality == 16U;
}

static inline bool companion_s3_video_options_valid(const companion_s3_video_options_t *options) {
    return options != NULL && (options->width == 320U || options->width == 640U) &&
           companion_s3_video_quality_valid(options->quality);
}

static inline bool companion_s3_video_options_default(const companion_s3_video_options_t *options) {
    return options != NULL && options->width == 320U && options->quality == 12U;
}

static inline bool companion_s3_video_options_parse(const char *resolution, const char *quality,
                                                    companion_s3_video_options_t *options) {
    companion_s3_video_options_t parsed = {.width = 320U, .quality = 12U};
    if (options == NULL) {
        return false;
    }
    if (resolution != NULL) {
        if (strcmp(resolution, "vga") == 0) {
            parsed.width = 640U;
        } else if (strcmp(resolution, "qvga") != 0) {
            return false;
        }
    }
    if (quality != NULL) {
        if (strcmp(quality, "10") == 0) {
            parsed.quality = 10U;
        } else if (strcmp(quality, "16") == 0) {
            parsed.quality = 16U;
        } else if (strcmp(quality, "12") != 0) {
            return false;
        }
    }
    *options = parsed;
    return true;
}

#endif
