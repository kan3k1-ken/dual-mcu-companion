#ifndef COMPANION_S3_OFFLINE_TTS_ASSET_H
#define COMPANION_S3_OFFLINE_TTS_ASSET_H

#include "storage_service.h"

#define COMPANION_S3_OFFLINE_TTS_ASSET_PATH "/models/tts/esp_tts_voice_data_xiaole.dat"
#define COMPANION_S3_OFFLINE_TTS_ASSET_BYTES (2938039U)

static const companion_s3_storage_write_manifest_t k_offline_tts_manifest = {
    .byte_count = COMPANION_S3_OFFLINE_TTS_ASSET_BYTES,
    .sha256 =
        {
            0xe4U, 0xaaU, 0xadU, 0xc1U, 0x56U, 0x6bU, 0x98U, 0x4eU, 0x3fU, 0xfcU, 0x47U,
            0xf6U, 0x54U, 0xffU, 0x52U, 0xedU, 0x3fU, 0xb8U, 0xf5U, 0xafU, 0x42U, 0x0fU,
            0xfbU, 0x18U, 0x7bU, 0xd8U, 0xa8U, 0x74U, 0x17U, 0x06U, 0xd3U, 0x82U,
        },
};

#endif
