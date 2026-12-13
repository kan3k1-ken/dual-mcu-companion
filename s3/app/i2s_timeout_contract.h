#ifndef COMPANION_S3_I2S_TIMEOUT_CONTRACT_H
#define COMPANION_S3_I2S_TIMEOUT_CONTRACT_H

#include <stdint.h>

/* ESP-IDF i2s_channel_read/write consume timeout values in milliseconds. */
uint32_t companion_s3_i2s_api_timeout_ms(uint32_t timeout_ms);

#endif
