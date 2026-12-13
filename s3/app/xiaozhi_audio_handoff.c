#include "xiaozhi_audio_handoff.h"

bool companion_s3_xiaozhi_audio_handoff_edge(bool previous_active, bool active) {
    return previous_active != active;
}
