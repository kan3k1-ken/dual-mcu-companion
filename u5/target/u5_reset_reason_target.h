#ifndef COMPANION_U5_RESET_REASON_TARGET_H
#define COMPANION_U5_RESET_REASON_TARGET_H

#include <stdint.h>

/* Samples RCC reset flags without clearing or acknowledging them. */
uint32_t companion_u5_target_reset_reason_read(void);

#endif
