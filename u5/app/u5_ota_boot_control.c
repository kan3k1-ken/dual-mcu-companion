#include "u5_ota_boot_control.h"

#include <stddef.h>
#include <string.h>

static uint32_t read_u32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8U) | ((uint32_t)data[2] << 16U) |
           ((uint32_t)data[3] << 24U);
}

static bool nonzero(const uint8_t *data, size_t bytes) {
    for (size_t i = 0U; i < bytes; ++i) {
        if (data[i] != 0U) {
            return true;
        }
    }
    return false;
}

static bool decision_valid(const uint8_t *body) {
    static const size_t hashes[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    if (body == NULL || memcmp(body, "CJD1", 4U) != 0 || read_u32(body + 4U) == 0U ||
        read_u32(body + 8U) <= 8192U ||
        read_u32(body + 8U) > 8192U + 832U * 1024U + 5U * 1024U * 1024U + 511U) {
        return false;
    }
    for (size_t i = 0U; i < sizeof(hashes) / sizeof(hashes[0]); ++i) {
        if (!nonzero(body + hashes[i], COMPANION_U5_OTA_IMAGE_HASH_BYTES)) {
            return false;
        }
    }
    for (size_t i = 0U; i < 2U; ++i) {
        if (memcmp(body + 112U + i * 32U, body + 176U + i * 32U, 32U) == 0 ||
            read_u32(body + 240U + i * 4U) > read_u32(body + 248U + i * 4U) ||
            read_u32(body + 248U + i * 4U) >= read_u32(body + 256U + i * 4U)) {
            return false;
        }
    }
    return true;
}

static bool active(const companion_u5_ota_boot_control_t *control) {
    return control != NULL && (control->state == COMPANION_U5_OTA_CONFIRM_WAITING ||
                               control->state == COMPANION_U5_OTA_CONFIRM_DECIDED);
}

static bool fault(companion_u5_ota_boot_control_t *control) {
    control->state = COMPANION_U5_OTA_CONFIRM_FAULT;
    control->healthy_window_active = false;
    return false;
}

static bool snapshot_valid(const companion_u5_ota_boot_control_t *control,
                           const companion_u5_ota_joint_snapshot_t *snapshot, uint32_t now) {
    if (!snapshot->health.stable_power || !snapshot->health.runtime_healthy ||
        !snapshot->health.link_healthy || !snapshot->health.pair_compatible ||
        snapshot->local_candidate == snapshot->local_confirmed ||
        (uint32_t)(now - snapshot->observed_at_ms) > COMPANION_U5_OTA_CONFIRM_MAX_GAP_MS ||
        (uint32_t)(now - snapshot->peer_observed_at_ms) > COMPANION_U5_OTA_CONFIRM_MAX_GAP_MS ||
        memcmp(snapshot->session, control->session, sizeof(control->session)) != 0) {
        return false;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        if (memcmp(snapshot->running_hashes[i], control->decision + 176U + i * 32U, 32U) != 0 ||
            snapshot->running_counters[i] != read_u32(control->decision + 256U + i * 4U)) {
            return false;
        }
    }
    return true;
}

static bool observe(companion_u5_ota_boot_control_t *control,
                    companion_u5_ota_joint_snapshot_t *snapshot) {
    memset(snapshot, 0, sizeof(*snapshot));
    if (!control->io.snapshot(control->io.context, snapshot)) {
        control->healthy_window_active = false;
        return false;
    }
    const uint32_t now = control->io.now_ms(control->io.context);
    if (!snapshot_valid(control, snapshot, now)) {
        control->healthy_window_active = false;
        return false;
    }
    if (!control->healthy_window_active ||
        (uint32_t)(now - control->last_observation_ms) > COMPANION_U5_OTA_CONFIRM_MAX_GAP_MS ||
        (uint32_t)(snapshot->observed_at_ms - control->last_local_sample_ms) >
            COMPANION_U5_OTA_CONFIRM_MAX_GAP_MS ||
        (uint32_t)(snapshot->peer_observed_at_ms - control->last_peer_sample_ms) >
            COMPANION_U5_OTA_CONFIRM_MAX_GAP_MS) {
        control->healthy_since_ms = now;
        control->healthy_window_active = true;
    }
    control->last_observation_ms = now;
    control->last_local_sample_ms = snapshot->observed_at_ms;
    control->last_peer_sample_ms = snapshot->peer_observed_at_ms;
    return (uint32_t)(now - control->healthy_since_ms) >= COMPANION_U5_OTA_CONFIRM_HEALTH_WINDOW_MS;
}

static bool peer_decided(const companion_u5_ota_boot_control_t *control,
                         const companion_u5_ota_joint_snapshot_t *snapshot) {
    return snapshot->peer_decision_durable &&
           memcmp(snapshot->peer_decision, control->decision, sizeof(control->decision)) == 0;
}

bool companion_u5_ota_boot_control_init(companion_u5_ota_boot_control_t *control,
                                        const uint8_t *admitted_decision, const uint8_t *session,
                                        const companion_u5_ota_joint_io_t *io) {
    if (control == NULL) {
        return false;
    }
    *control = (companion_u5_ota_boot_control_t){.state = COMPANION_U5_OTA_CONFIRM_FAULT};
    if (!decision_valid(admitted_decision) || session == NULL ||
        !nonzero(session, COMPANION_U5_OTA_LINK_SESSION_BYTES) || io == NULL ||
        io->snapshot == NULL || io->now_ms == NULL || io->read_decision == NULL ||
        io->write_decision == NULL || io->confirm_image == NULL) {
        return false;
    }
    control->io = *io;
    memcpy(control->decision, admitted_decision, sizeof(control->decision));
    memcpy(control->session, session, sizeof(control->session));
    control->state = COMPANION_U5_OTA_CONFIRM_WAITING;
    return true;
}

bool companion_u5_ota_boot_control_poll(companion_u5_ota_boot_control_t *control) {
    companion_u5_ota_joint_snapshot_t snapshot;
    if (control != NULL && control->state == COMPANION_U5_OTA_CONFIRM_DONE) {
        return true;
    }
    return active(control) && observe(control, &snapshot);
}

bool companion_u5_ota_boot_control_prepare(companion_u5_ota_boot_control_t *control,
                                           const uint8_t *proposed_decision) {
    companion_u5_ota_joint_snapshot_t snapshot;
    uint8_t stored[COMPANION_U5_OTA_JOINT_DECISION_BYTES] = {0};
    if (!active(control) || proposed_decision == NULL ||
        memcmp(proposed_decision, control->decision, sizeof(control->decision)) != 0 ||
        !observe(control, &snapshot) || !peer_decided(control, &snapshot)) {
        return false;
    }
    const companion_u5_ota_decision_read_t result =
        control->io.read_decision(control->io.context, stored);
    if (result == COMPANION_U5_OTA_DECISION_EMPTY) {
        if (!observe(control, &snapshot) || !peer_decided(control, &snapshot)) {
            return false;
        }
        /* Once either image is confirmed, a missing journal is not a fresh start. */
        if (snapshot.peer_confirmed || snapshot.local_confirmed ||
            control->state == COMPANION_U5_OTA_CONFIRM_DECIDED ||
            !control->io.write_decision(control->io.context, control->decision)) {
            return fault(control);
        }
        memset(stored, 0, sizeof(stored));
        if (control->io.read_decision(control->io.context, stored) !=
            COMPANION_U5_OTA_DECISION_PRESENT) {
            return fault(control);
        }
    } else if (result != COMPANION_U5_OTA_DECISION_PRESENT) {
        return fault(control);
    }
    if (memcmp(stored, control->decision, sizeof(stored)) != 0) {
        return fault(control);
    }
    control->state = COMPANION_U5_OTA_CONFIRM_DECIDED;
    /* Persistence can outlast a sample. A durable record alone is not an ACK. */
    return observe(control, &snapshot) && peer_decided(control, &snapshot);
}

bool companion_u5_ota_boot_control_confirm(companion_u5_ota_boot_control_t *control) {
    companion_u5_ota_joint_snapshot_t snapshot;
    uint8_t stored[COMPANION_U5_OTA_JOINT_DECISION_BYTES] = {0};
    if (control != NULL && control->state == COMPANION_U5_OTA_CONFIRM_DONE) {
        return true;
    }
    if (!active(control) || control->state != COMPANION_U5_OTA_CONFIRM_DECIDED) {
        return false;
    }
    if (control->io.read_decision(control->io.context, stored) !=
            COMPANION_U5_OTA_DECISION_PRESENT ||
        memcmp(stored, control->decision, sizeof(stored)) != 0) {
        return fault(control);
    }
    if (!observe(control, &snapshot) || !peer_decided(control, &snapshot) ||
        !snapshot.peer_confirmed) {
        return false;
    }
    if (!snapshot.local_candidate || !control->io.confirm_image(control->io.context)) {
        return fault(control);
    }
    if (!observe(control, &snapshot) || !peer_decided(control, &snapshot) ||
        !snapshot.peer_confirmed || !snapshot.local_confirmed) {
        return fault(control);
    }
    control->state = COMPANION_U5_OTA_CONFIRM_DONE;
    return true;
}
