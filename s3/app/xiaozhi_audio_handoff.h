#ifndef COMPANION_S3_XIAOZHI_AUDIO_HANDOFF_H
#define COMPANION_S3_XIAOZHI_AUDIO_HANDOFF_H

#include <stdbool.h>

/* Returns true only when the effective microphone handoff state changes. */
bool companion_s3_xiaozhi_audio_handoff_edge(bool previous_active, bool active);

#endif
