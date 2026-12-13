#include "xiaozhi_opus_audio_bridge.h"

#include <string.h>

static bool config_valid(const companion_s3_xiaozhi_opus_audio_bridge_config_t *config) {
    return config != NULL && config->context != NULL && config->decode != NULL &&
           config->write_pcm != NULL;
}

bool companion_s3_xiaozhi_opus_audio_bridge_init(
    companion_s3_xiaozhi_opus_audio_bridge_t *bridge,
    const companion_s3_xiaozhi_opus_audio_bridge_config_t *config) {
    if (bridge == NULL || !config_valid(config)) {
        return false;
    }
    (void)memset(bridge, 0, sizeof(*bridge));
    bridge->config = *config;
    bridge->initialized = true;
    return true;
}

bool companion_s3_xiaozhi_opus_audio_bridge_decode(companion_s3_xiaozhi_opus_audio_bridge_t *bridge,
                                                   const uint8_t *opus, size_t opus_bytes,
                                                   int16_t *pcm, size_t pcm_capacity,
                                                   size_t *decoded_samples) {
    if (bridge == NULL || !bridge->initialized || !config_valid(&bridge->config) || opus == NULL ||
        opus_bytes == 0U || opus_bytes > COMPANION_S3_XIAOZHI_OPUS_PACKET_MAX_BYTES ||
        pcm == NULL || pcm_capacity == 0U || decoded_samples == NULL ||
        !bridge->config.decode(bridge->config.context, opus, opus_bytes, pcm, pcm_capacity,
                               decoded_samples) ||
        *decoded_samples == 0U || *decoded_samples > pcm_capacity) {
        return false;
    }
    return true;
}

bool companion_s3_xiaozhi_opus_audio_bridge_write_pcm(
    companion_s3_xiaozhi_opus_audio_bridge_t *bridge, const int16_t *pcm, size_t samples) {
    if (bridge == NULL || !bridge->initialized || !config_valid(&bridge->config) || pcm == NULL ||
        samples == 0U || samples > COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES) {
        return false;
    }
    return bridge->config.write_pcm(bridge->config.context, pcm, samples);
}

bool companion_s3_xiaozhi_opus_audio_bridge_play(companion_s3_xiaozhi_opus_audio_bridge_t *bridge,
                                                 const uint8_t *opus, size_t opus_bytes) {
    size_t decoded_samples = 0U;

    if (!companion_s3_xiaozhi_opus_audio_bridge_decode(
            bridge, opus, opus_bytes, bridge == NULL ? NULL : bridge->pcm,
            COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES, &decoded_samples)) {
        return false;
    }
    return companion_s3_xiaozhi_opus_audio_bridge_write_pcm(bridge, bridge->pcm, decoded_samples);
}
