#include "u5_boot_recovery.h"

#include "u5_ota_partitions.h"

#include <string.h>

bool companion_u5_boot_recovery_entry_window_open(uint32_t started_ms, uint32_t now_ms) {
    return now_ms - started_ms < COMPANION_U5_BOOT_RECOVERY_ENTRY_WINDOW_MS;
}

bool companion_u5_boot_recovery_entry_feed(companion_u5_boot_recovery_entry_t *entry,
                                           uint8_t byte) {
    companion_u5_ota_frame_type_t type;
    uint32_t value;
    if (entry == NULL)
        return false;
    if (entry->count == sizeof(entry->frame)) {
        memmove(entry->frame, entry->frame + 1U, sizeof(entry->frame) - 1U);
        entry->count--;
    }
    entry->frame[entry->count++] = byte;
    return entry->count == sizeof(entry->frame) &&
           companion_u5_ota_transport_decode_control(entry->frame, sizeof(entry->frame), &type,
                                                     &value) &&
           type == COMPANION_U5_OTA_FRAME_NACK && value == COMPANION_U5_BOOT_RECOVERY_ENTRY_VALUE;
}

static companion_u5_boot_recovery_event_t event(companion_u5_boot_recovery_event_kind_t kind,
                                                uint32_t sequence) {
    return (companion_u5_boot_recovery_event_t){.kind = kind, .sequence = sequence};
}

bool companion_u5_boot_recovery_pin_requests(uint32_t gpio_idr) {
    return (gpio_idr & (UINT32_C(1) << 3U)) != 0U;
}

bool companion_u5_boot_recovery_request_test_swap(bool recovery_complete,
                                                  int (*set_pending)(int permanent)) {
    return recovery_complete && set_pending != NULL && set_pending(0) == 0;
}

size_t companion_u5_boot_recovery_encode_diagnostic(uint8_t output[6], uint32_t diagnostic) {
    size_t index;
    if (output == NULL)
        return 0U;
    output[0] = UINT8_C(0xB0);
    output[1] = UINT8_C(0x0D);
    for (index = 0U; index < 4U; ++index)
        output[2U + index] = (uint8_t)(diagnostic >> (index * 8U));
    return 6U;
}

void companion_u5_boot_recovery_init(companion_u5_boot_recovery_t *recovery,
                                     const companion_u5_ota_staging_backend_t *backend) {
    if (recovery == NULL)
        return;
    memset(recovery, 0, sizeof(*recovery));
    companion_u5_ota_stream_decoder_init(&recovery->decoder);
    if (backend == NULL || backend->erase == NULL || backend->write == NULL ||
        backend->read == NULL) {
        recovery->faulted = true;
        return;
    }
    recovery->backend = *backend;
}

companion_u5_boot_recovery_event_t
companion_u5_boot_recovery_feed(companion_u5_boot_recovery_t *recovery, uint8_t byte) {
    companion_u5_ota_data_frame_t frame;
    uint32_t rejected_before;
    if (recovery == NULL || recovery->faulted)
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL, 0U);
    if (recovery->staging.complete)
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_COMPLETE, recovery->next_sequence - 1U);

    rejected_before = recovery->decoder.rejected_frames;
    if (!companion_u5_ota_stream_decoder_feed(&recovery->decoder, byte, &frame)) {
        return recovery->decoder.rejected_frames != rejected_before
                   ? event(COMPANION_U5_BOOT_RECOVERY_EVENT_NACK, recovery->next_sequence)
                   : event(COMPANION_U5_BOOT_RECOVERY_EVENT_NONE, recovery->next_sequence);
    }
    if (frame.length != COMPANION_U5_OTA_TRANSPORT_MAX_PAYLOAD) {
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_NACK, recovery->next_sequence);
    }
    if (recovery->started && recovery->next_sequence > 0U &&
        frame.sequence == recovery->next_sequence - 1U &&
        frame.offset + frame.length == recovery->staging.committed_bytes) {
        if (!recovery->backend.read(recovery->backend.context,
                                    COMPANION_U5_OTA_SECONDARY_START + frame.offset,
                                    recovery->write_buffer, frame.length) ||
            memcmp(recovery->write_buffer, frame.payload, frame.length) != 0) {
            recovery->faulted = true;
            return event(COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL, frame.sequence);
        }
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_ACK, frame.sequence);
    }
    if (frame.sequence != recovery->next_sequence ||
        frame.offset != (recovery->started ? recovery->staging.committed_bytes : 0U)) {
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_NACK, recovery->next_sequence);
    }
    if (!recovery->started) {
        /* The offset check above already requires zero before staging. */
        if (frame.sequence != 0U ||
            !companion_u5_ota_staging_begin(&recovery->staging, &recovery->backend,
                                            COMPANION_U5_OTA_SECONDARY_BYTES)) {
            recovery->faulted = true;
            return event(COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL, 0U);
        }
        recovery->started = true;
    }
    memcpy(recovery->write_buffer, frame.payload, frame.length);
    if (!companion_u5_ota_staging_write(&recovery->staging, frame.offset, recovery->write_buffer,
                                        frame.length)) {
        recovery->faulted = true;
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL, frame.sequence);
    }
    recovery->next_sequence++;
    if (recovery->staging.committed_bytes == COMPANION_U5_OTA_SECONDARY_BYTES) {
        if (!companion_u5_ota_staging_finish(&recovery->staging)) {
            recovery->faulted = true;
            return event(COMPANION_U5_BOOT_RECOVERY_EVENT_FATAL, frame.sequence);
        }
        return event(COMPANION_U5_BOOT_RECOVERY_EVENT_COMPLETE, frame.sequence);
    }
    return event(COMPANION_U5_BOOT_RECOVERY_EVENT_ACK, frame.sequence);
}
