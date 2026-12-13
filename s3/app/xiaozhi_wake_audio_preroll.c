#include "xiaozhi_wake_audio_preroll.h"

#include <string.h>

bool companion_s3_xiaozhi_wake_audio_preroll_encode(
    companion_s3_xiaozhi_wake_audio_cache_t *cache,
    companion_s3_xiaozhi_wake_audio_encode_fn encode, companion_s3_xiaozhi_wake_audio_send_fn emit,
    void *context, size_t *emitted_frames) {
    int16_t pcm[COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES];
    uint8_t opus[COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES];
    const size_t cached_samples = companion_s3_xiaozhi_wake_audio_cache_size(cache);
    size_t packets = 0U;

    if (emitted_frames != NULL) {
        *emitted_frames = 0U;
    }
    if (cache == NULL || encode == NULL || emit == NULL ||
        cached_samples < COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
        return false;
    }
    for (size_t offset = 0U; offset + COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES <= cached_samples;
         offset += COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
        size_t opus_bytes = 0U;

        if (companion_s3_xiaozhi_wake_audio_cache_read(cache, offset, pcm,
                                                       COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) !=
            COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
            break;
        }
        (void)memset(opus, 0, sizeof(opus));
        if (!encode(context, pcm, COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES, opus, sizeof(opus),
                    &opus_bytes) ||
            opus_bytes == 0U || opus_bytes > sizeof(opus) || !emit(context, opus, opus_bytes)) {
            companion_s3_xiaozhi_wake_audio_cache_clear(cache);
            if (emitted_frames != NULL) {
                *emitted_frames = packets;
            }
            return false;
        }
        ++packets;
    }
    companion_s3_xiaozhi_wake_audio_cache_clear(cache);
    if (emitted_frames != NULL) {
        *emitted_frames = packets;
    }
    return packets > 0U;
}

bool companion_s3_xiaozhi_wake_audio_preroll_send(companion_s3_xiaozhi_wake_audio_cache_t *cache,
                                                  companion_s3_xiaozhi_wake_audio_encode_fn encode,
                                                  companion_s3_xiaozhi_wake_audio_send_fn send,
                                                  void *context, size_t *sent_frames) {
    return companion_s3_xiaozhi_wake_audio_preroll_encode(cache, encode, send, context,
                                                          sent_frames);
}
