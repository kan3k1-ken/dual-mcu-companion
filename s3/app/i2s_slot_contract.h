#ifndef COMPANION_S3_I2S_SLOT_CONTRACT_H
#define COMPANION_S3_I2S_SLOT_CONTRACT_H

#include <stdbool.h>
#include <stdint.h>

/* Values mirror ESP-IDF i2s_std_slot_mask_t without pulling target headers
 * into host contracts. */
#define COMPANION_S3_I2S_SLOT_LEFT 1U
#define COMPANION_S3_I2S_SLOT_RIGHT 2U
#define COMPANION_S3_I2S_SLOT_BOTH 3U

uint32_t companion_s3_i2s_slot_mask_for_capture(bool stereo_diagnostic);

/* The product duplex controller follows the official Xiaozhi duplex codec. */
uint32_t companion_s3_i2s_controller_id(void);

/* A shared microphone/speaker I2S bus must keep TX clocks running while
 * listening has no speaker payload. */
bool companion_s3_i2s_idle_tx_zero_fill_required(void);

#endif
