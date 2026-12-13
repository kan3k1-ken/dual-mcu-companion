#ifndef COMPANION_U5_PROFILE_FLASH_BACKEND_H
#define COMPANION_U5_PROFILE_FLASH_BACKEND_H

#include "profile_emotion_persistence.h"

#include <stdbool.h>

/* Bind the journal to the first two OTA Persistent pages. Legacy tail pages
 * are read-only migration sources. Calls are task-context only. */
bool companion_u5_profile_flash_backend_init(companion_u5_profile_journal_t *journal);

#endif
