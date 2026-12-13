#include "xiaozhi_opus_audio_uplink.h"

#include <string.h>

static bool config_valid(const companion_s3_xiaozhi_opus_audio_uplink_config_t *config) {
    return config != NULL && config->context != NULL && config->encode != NULL &&
           config->send != NULL;
}

static size_t queue_index(const companion_s3_xiaozhi_opus_audio_uplink_t *uplink, size_t offset) {
    return (uplink->head + offset) % COMPANION_S3_XIAOZHI_OPUS_UPLINK_QUEUE_CAPACITY;
}

bool companion_s3_xiaozhi_opus_audio_uplink_init(
    companion_s3_xiaozhi_opus_audio_uplink_t *uplink,
    const companion_s3_xiaozhi_opus_audio_uplink_config_t *config) {
    if (uplink == NULL || !config_valid(config)) {
        return false;
    }
    (void)memset(uplink, 0, sizeof(*uplink));
    uplink->config = *config;
    uplink->initialized = true;
    return true;
}

bool companion_s3_xiaozhi_opus_audio_uplink_submit(companion_s3_xiaozhi_opus_audio_uplink_t *uplink,
                                                   const int16_t *pcm, size_t samples) {
    companion_s3_xiaozhi_opus_audio_packet_t packet = {0};

    if (uplink == NULL || !uplink->initialized || !config_valid(&uplink->config) || pcm == NULL ||
        samples != COMPANION_S3_XIAOZHI_PCM_FRAME_SAMPLES ||
        !uplink->config.encode(uplink->config.context, pcm, samples, packet.bytes,
                               sizeof(packet.bytes), &packet.count) ||
        packet.count == 0U || packet.count > sizeof(packet.bytes)) {
        return false;
    }
    if (uplink->count == COMPANION_S3_XIAOZHI_OPUS_UPLINK_QUEUE_CAPACITY) {
        uplink->head = queue_index(uplink, 1U);
        uplink->count--;
        uplink->dropped_frames++;
    }
    uplink->queue[queue_index(uplink, uplink->count)] = packet;
    uplink->count++;
    return true;
}

bool companion_s3_xiaozhi_opus_audio_uplink_drain_one(
    companion_s3_xiaozhi_opus_audio_uplink_t *uplink) {
    companion_s3_xiaozhi_opus_audio_packet_t *packet;

    if (uplink == NULL || !uplink->initialized || !config_valid(&uplink->config) ||
        uplink->count == 0U) {
        return false;
    }
    packet = &uplink->queue[uplink->head];
    if (!uplink->config.send(uplink->config.context, packet->bytes, packet->count)) {
        return false;
    }
    (void)memset(packet, 0, sizeof(*packet));
    uplink->head = queue_index(uplink, 1U);
    uplink->count--;
    return true;
}

size_t companion_s3_xiaozhi_opus_audio_uplink_pending(
    const companion_s3_xiaozhi_opus_audio_uplink_t *uplink) {
    return uplink != NULL && uplink->initialized ? uplink->count : 0U;
}

uint32_t companion_s3_xiaozhi_opus_audio_uplink_dropped(
    const companion_s3_xiaozhi_opus_audio_uplink_t *uplink) {
    return uplink != NULL && uplink->initialized ? uplink->dropped_frames : 0U;
}

void companion_s3_xiaozhi_opus_audio_uplink_reset(
    companion_s3_xiaozhi_opus_audio_uplink_t *uplink) {
    if (uplink != NULL && uplink->initialized) {
        (void)memset(uplink->queue, 0, sizeof(uplink->queue));
        uplink->head = 0U;
        uplink->count = 0U;
    }
}

void companion_s3_xiaozhi_opus_audio_uplink_close(
    companion_s3_xiaozhi_opus_audio_uplink_t *uplink) {
    if (uplink != NULL) {
        (void)memset(uplink, 0, sizeof(*uplink));
    }
}
