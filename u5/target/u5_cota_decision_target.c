#include "u5_cota_decision_target.h"
#include "u5_ota_image_confirmation_target.h"

#include <limits.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define DECISION_TARGET_NOINLINE __attribute__((noinline))
#else
#define DECISION_TARGET_NOINLINE
#endif

static uint32_t read32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool fresh(uint32_t now_ms, uint32_t observed_at_ms, uint32_t maximum_age_ms) {
    const uint32_t age = now_ms - observed_at_ms;
    return now_ms != 0U && observed_at_ms != 0U && age <= (uint32_t)INT32_MAX &&
           age <= maximum_age_ms;
}

static bool current_session(const companion_u5_cota_decision_target_t *target) {
    const companion_cota_runtime_t *runtime = target->config.runtime;
    const u5_cota_session_owner_t *owner = &runtime->owner;
    uint8_t session[U5_COTA_SESSION_BYTES];
    return runtime->initialized && !runtime->recovery && owner->state == U5_COTA_OWNER_ACTIVE &&
           owner->uart != NULL && owner->uart->cota_delivery_enabled &&
           !owner->uart->cota_quarantined &&
           owner->generation ==
               (uint32_t)atomic_load_explicit(&owner->uart->rx_discontinuity_sequence,
                                              memory_order_acquire) &&
           u5_cota_session_owner_session(owner, session) &&
           memcmp(target->session, session, sizeof(target->session)) == 0;
}

void companion_u5_cota_decision_target_invalidate(companion_u5_cota_decision_target_t *target) {
    if (target == NULL || !target->initialized) {
        return;
    }
    companion_u5_cota_decision_authorizer_invalidate(&target->authorizer);
    companion_u5_cota_rollback_owner_invalidate(&target->rollback);
    memset(&target->local_snapshot, 0, sizeof(target->local_snapshot));
    memset(&target->peer_snapshot, 0, sizeof(target->peer_snapshot));
    memset(&target->local_health, 0, sizeof(target->local_health));
    memset(target->peer_wire, 0, sizeof(target->peer_wire));
    memset(target->session, 0, sizeof(target->session));
    target->transaction = 0U;
    target->peer_sequence = 0U;
    target->peer_received_at_ms = 0U;
    target->last_snapshot_started_at_ms = 0U;
    target->no_admission_checked_at_ms = 0U;
    target->peer_valid = false;
    target->snapshot_started = false;
    target->no_admission_checked = false;
    target->image_confirmation_reconciled = false;
}

static bool read_evidence(void *context, uint32_t transaction, uint32_t now_ms,
                          companion_u5_cota_decision_evidence_t *evidence) {
    companion_u5_cota_decision_target_t *target = context;
    bool physical = false;
    bool release = false;
    if (target == NULL || !target->initialized || evidence == NULL || transaction == 0U ||
        transaction != target->transaction || !target->peer_valid || !current_session(target) ||
        target->peer_sequence == 0U ||
        target->peer_sequence > target->config.runtime->owner.outgoing.sequence ||
        !target->config.read_local_snapshot(target->config.local_snapshot_context, transaction,
                                            now_ms, &target->local_snapshot) ||
        !target->config.read_local_health(target->config.local_health_context, transaction, now_ms,
                                          target->peer_received_at_ms, &target->local_health)) {
        return false;
    }
    if (target->config.read_binding != NULL &&
        !target->config.read_binding(target->config.binding_context, transaction, now_ms, &physical,
                                     &release)) {
        return false;
    }
    memset(evidence, 0, sizeof(*evidence));
    evidence->local_snapshot = &target->local_snapshot;
    evidence->peer_snapshot = &target->peer_snapshot;
    evidence->local_health = &target->local_health;
    memcpy(evidence->session, target->session, sizeof(evidence->session));
    evidence->peer_received_at_ms = target->peer_received_at_ms;
    evidence->peer_snapshot_sequence = target->peer_sequence;
    evidence->outbound_sequence = target->config.runtime->owner.outgoing.sequence;
    evidence->peer_response_matched = true;
    evidence->physical_binding_verified = physical;
    evidence->release_security_verified = release;
    evidence->stable_power_verified =
        (target->local_health.healthy_mask & COMPANION_U5_COTA_HEALTH_POWER) != 0U;
    evidence->motion_safe =
        (target->local_health.healthy_mask & COMPANION_U5_COTA_HEALTH_MOTION) != 0U;
    evidence->usb_board_write_permitted =
        COMPANION_COTA_USB_BOARD_ONLY && companion_u5_cota_health_validate(&target->local_health) &&
        target->local_health.healthy_mask == COMPANION_U5_COTA_HEALTH_FACT_MASK;
    return true;
}

bool companion_u5_cota_decision_target_init(
    companion_u5_cota_decision_target_t *target,
    const companion_u5_cota_decision_target_config_t *config) {
    if (target == NULL || config == NULL || target->initialized || config->runtime == NULL ||
        !config->runtime->initialized || config->storage == NULL ||
        config->read_local_snapshot == NULL || config->read_local_health == NULL) {
        return false;
    }
    memset(target, 0, sizeof(*target));
    target->config = *config;
    if (!companion_u5_ota_image_confirmation_target_init(&target->image_confirmation) ||
        !companion_u5_cota_decision_authorizer_init(&target->authorizer, config->storage,
                                                    read_evidence, target)) {
        memset(target, 0, sizeof(*target));
        return false;
    }
    target->initialized = true;
    if (config->read_rollback_boot != NULL) {
        const companion_u5_cota_rollback_owner_config_t rollback_config = {
            .admission_storage = *config->storage,
            .install_storage = config->runtime->install.config.journal_storage,
            .read_evidence = read_evidence,
            .evidence_context = target,
            .read_boot = config->read_rollback_boot,
            .boot_context = config->rollback_boot_context,
        };
        if (!config->runtime->install_bound ||
            !companion_u5_cota_rollback_owner_init(&target->rollback, &rollback_config) ||
            !companion_cota_runtime_bind_rollback(
                config->runtime, companion_u5_cota_rollback_owner_prepare, &target->rollback)) {
            memset(target, 0, sizeof(*target));
            return false;
        }
    }
    return true;
}

static bool read_transaction(companion_u5_cota_decision_target_t *target, uint32_t *transaction) {
    companion_u5_cota_admission_state_t *selected = &target->authorizer.scratch_admission;
    if (transaction == NULL ||
        companion_u5_cota_admission_load(target->config.storage, selected) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !selected->peripheral_baseline_valid || selected->peripheral_baseline_mask == 0U) {
        return false;
    }
    *transaction = read32(selected->body + 4U);
    return *transaction != 0U;
}

static bool local_candidate_matches(const companion_u5_cota_snapshot_t *snapshot,
                                    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                    const uint8_t decision_sha256[32]) {
    const uint16_t required =
        COMPANION_U5_COTA_SNAPSHOT_FLAG_VALID | COMPANION_U5_COTA_SNAPSHOT_FLAG_TRUST_PRESENT |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT | COMPANION_U5_COTA_SNAPSHOT_FLAG_ACTIVE |
        COMPANION_U5_COTA_SNAPSHOT_FLAG_CANDIDATE_RUNNING;
    return snapshot != NULL && companion_u5_cota_snapshot_validate(snapshot) &&
           (snapshot->flags & required) == required &&
           (snapshot->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) == 0U &&
           snapshot->candidate_running && snapshot->active_transaction == read32(body + 4U) &&
           snapshot->security_counter == read32(body + 256U) &&
           snapshot->rollback_floor == read32(body + 248U) &&
           snapshot->trust_epoch == read32(body + 76U) &&
           strcmp(snapshot->hardware, "STM32U575") == 0 &&
           memcmp(snapshot->image_sha256, body + 176U, 32U) == 0 &&
           memcmp(snapshot->trust_sha256, body + 80U, 32U) == 0 &&
           memcmp(snapshot->active_package_sha256, body + 12U, 32U) == 0 &&
           memcmp(snapshot->durable_decision_sha256, decision_sha256, 32U) == 0;
}

static bool confirmed_matches(const companion_u5_cota_snapshot_t *snapshot,
                              const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                              const uint8_t decision_sha256[32], bool peer) {
    const uint16_t required = COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED |
                              COMPANION_U5_COTA_SNAPSHOT_FLAG_DECISION_PRESENT;
    /* Validation requires zero transaction AND zero package for an idle peer. */
    return snapshot != NULL && companion_u5_cota_snapshot_validate(snapshot) &&
           (snapshot->flags & required) == required &&
           (snapshot->active_transaction == 0U ||
            (snapshot->active_transaction == read32(body + 4U) &&
             memcmp(snapshot->active_package_sha256, body + 12U, 32U) == 0)) &&
           snapshot->trial_attempts == 0U &&
           snapshot->security_counter == read32(body + (peer ? 260U : 256U)) &&
           snapshot->trust_epoch == read32(body + 76U) &&
           strcmp(snapshot->hardware, peer ? "ESP32-S3-N16R8" : "STM32U575") == 0 &&
           memcmp(snapshot->image_sha256, body + (peer ? 208U : 176U), 32U) == 0 &&
           memcmp(snapshot->trust_sha256, body + 80U, 32U) == 0 &&
           memcmp(snapshot->durable_decision_sha256, decision_sha256, 32U) == 0;
}

static bool floor_handoff_ready(const companion_u5_cota_decision_target_t *target,
                                uint32_t rx_activity) {
    const companion_cota_runtime_t *r = target->config.runtime;
    const companion_u5_cota_install_owner_t *install = &r->install;
    const companion_u5_s3_uart_adapter_t *uart = r->owner.uart;
    const bool install_idle =
        install->state == COMPANION_U5_COTA_INSTALL_IDLE && !r->install_admission_bound;
    /* A post-boot TRIAL requery on the already-booted candidate leaves the
     * install owner bound in read-only trial_resume_only TRIAL_ARMED state
     * with candidate_boot_recorded=true and no pending writes. */
    const bool trial_requery_quiescent = r->install_admission_bound && install->trial_resume_only &&
                                         install->state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED &&
                                         install->candidate_boot_recorded &&
                                         !install->candidate_boot_pending &&
                                         install->admitted_transaction == target->transaction;
    return !target->floor_reset_attempted && r->owner.pair_record_bound &&
           r->owner.pair_authenticated && r->install_bound && !r->install_faulted &&
           (install_idle || trial_requery_quiescent) && !r->install_reset_pending &&
           !r->rollback_restricted && !r->rollback_reset_pending && !r->admit_read_pending &&
           r->admit.progress.state != U5_COTA_ADMIT_CHECKING &&
           install->config.request_reset != NULL && install->config.confirmed_reset_ready != NULL &&
           install->config.confirmed_reset_ready(install->config.context) &&
           current_session(target) && !r->tx_active && r->tx_count == 0U &&
           !r->owner.outgoing.pending &&
           (r->owner.incoming.request_length == 0U || r->owner.incoming.response_length != 0U) &&
           r->owner.reader.state == U5_COTA_READER_IDLE &&
           r->owner.snapshot_state == U5_COTA_SNAPSHOT_IDLE && uart->frame_length == 0U &&
           uart->cota_length == 0U && !uart->cota_pending &&
           atomic_load_explicit(&uart->rx_write_index, memory_order_acquire) ==
               atomic_load_explicit(&uart->rx_read_index, memory_order_acquire) &&
           rx_activity ==
               (uint32_t)atomic_load_explicit(&uart->rx_activity_sequence, memory_order_acquire);
}

static DECISION_TARGET_NOINLINE void try_confirm_image(companion_u5_cota_decision_target_t *target,
                                                       uint32_t now_ms) {
    companion_u5_cota_admission_state_t *selected = &target->authorizer.scratch_admission;
    companion_u5_cota_snapshot_t *local = &target->local_snapshot;
    companion_u5_cota_health_t *health = &target->local_health;
    companion_u5_ota_image_state_t image_state = COMPANION_U5_OTA_IMAGE_STATE_INVALID;
    uint8_t decision_sha256[32];
    bool physical = false;
    bool release = false;

    memset(local, 0, sizeof(*local));
    memset(health, 0, sizeof(*health));
    if (target->config.runtime->rollback_restricted ||
        !target->config.runtime->owner.pair_record_bound ||
        !target->config.runtime->owner.pair_authenticated || !target->peer_valid || now_ms == 0U ||
        target->image_confirmation_faulted || target->peer_sequence == 0U ||
        target->peer_sequence > target->config.runtime->owner.outgoing.sequence ||
        !fresh(now_ms, target->peer_received_at_ms, COMPANION_U5_COTA_DECISION_PEER_FRESH_MS) ||
        !current_session(target) ||
        !companion_u5_ota_image_confirmation_state(&target->image_confirmation, &image_state) ||
        (image_state != COMPANION_U5_OTA_IMAGE_STATE_CANDIDATE &&
         image_state != COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED) ||
        companion_u5_cota_admission_load(target->config.storage, selected) !=
            COMPANION_U5_COTA_ADMISSION_LOAD_VALID ||
        !selected->peripheral_baseline_valid || selected->peripheral_baseline_mask == 0U ||
        !selected->decision_present || target->transaction != read32(selected->body + 4U) ||
        !companion_u5_cota_admission_body_validate(selected->body) ||
        !companion_u5_cota_decision_id(selected->body, decision_sha256) ||
        !confirmed_matches(&target->peer_snapshot, selected->body, decision_sha256, true) ||
        !target->config.read_local_snapshot(target->config.local_snapshot_context,
                                            target->transaction, now_ms, local) ||
        local->observed_timestamp_ms == 0U || local->observed_timestamp_ms > UINT32_MAX ||
        !fresh(now_ms, (uint32_t)local->observed_timestamp_ms,
               COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS)) {
        return;
    }

    const uint32_t rx_activity = (uint32_t)atomic_load_explicit(
        &target->config.runtime->owner.uart->rx_activity_sequence, memory_order_acquire);
    const bool confirmed = image_state == COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED;
    const uint32_t peer_floor = target->peer_snapshot.rollback_floor;
    if (confirmed && !confirmed_matches(local, selected->body, decision_sha256, false)) {
        return;
    }
    if (confirmed && local->rollback_floor == local->security_counter) {
        target->image_confirmation_reconciled =
            peer_floor == read32(selected->body + 252U) ||
            peer_floor == target->peer_snapshot.security_counter;
        return;
    }
    if (peer_floor != read32(selected->body + 252U) ||
        (confirmed ? !target->image_confirmation_complete || target->floor_reset_attempted ||
                         local->active_transaction != target->transaction ||
                         local->rollback_floor != read32(selected->body + 248U) ||
                         memcmp(target->written_decision_sha256, decision_sha256, 32U) != 0
                   : target->image_confirmation_attempted ||
                         !local_candidate_matches(local, selected->body, decision_sha256)) ||
        target->config.read_binding == NULL ||
        !target->config.read_binding(target->config.binding_context, target->transaction, now_ms,
                                     &physical, &release) ||
        !physical || !release ||
        !target->config.read_local_health(target->config.local_health_context, target->transaction,
                                          now_ms, target->peer_received_at_ms, health) ||
        !companion_u5_cota_health_validate(health) ||
        health->valid_mask != COMPANION_U5_COTA_HEALTH_FACT_MASK ||
        health->healthy_mask != COMPANION_U5_COTA_HEALTH_FACT_MASK ||
        !fresh(now_ms, health->observed_at_ms, COMPANION_U5_COTA_HEALTH_MAX_OBSERVATION_AGE_MS) ||
        health->security_counter != local->security_counter ||
        health->rollback_floor != local->rollback_floor ||
        memcmp(health->package_sha256, local->active_package_sha256, 32U) != 0 ||
        memcmp(health->image_sha256, local->image_sha256, 32U) != 0 || !current_session(target)) {
        memset(decision_sha256, 0, sizeof(decision_sha256));
        return;
    }

    if (confirmed) {
        if (floor_handoff_ready(target, rx_activity)) {
            const companion_u5_cota_install_owner_config_t *install =
                &target->config.runtime->install.config;
            target->floor_reset_attempted = true;
            install->request_reset(install->context);
        }
        return;
    }
    target->image_confirmation_attempted = true;
    if (!companion_u5_ota_image_confirm(&target->image_confirmation) ||
        !companion_u5_ota_image_confirmation_state(&target->image_confirmation, &image_state) ||
        image_state != COMPANION_U5_OTA_IMAGE_STATE_CONFIRMED) {
        target->image_confirmation_faulted = true;
        memset(decision_sha256, 0, sizeof(decision_sha256));
        return;
    }
    target->image_confirmation_complete = true;
    memcpy(target->written_decision_sha256, decision_sha256, sizeof(decision_sha256));
    memset(decision_sha256, 0, sizeof(decision_sha256));
}

static DECISION_TARGET_NOINLINE bool take_peer_snapshot(companion_u5_cota_decision_target_t *target,
                                                        uint32_t now_ms) {
    u5_cota_session_owner_t *owner = &target->config.runtime->owner;
    u5_cota_snapshot_provenance_t provenance = {0};
    size_t length = 0U;
    companion_u5_cota_snapshot_t *decoded = &target->local_snapshot;
    memset(decoded, 0, sizeof(*decoded));
    if (!u5_cota_session_owner_snapshot_take_provenance(
            owner, target->transaction, target->peer_wire, sizeof(target->peer_wire), &length,
            &provenance) ||
        !companion_u5_cota_snapshot_decode(target->peer_wire, length, decoded) ||
        (decoded->active_transaction != target->transaction &&
         !((decoded->flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U &&
           decoded->active_transaction == 0U && decoded->trial_attempts == 0U)) ||
        memcmp(provenance.session, target->session, sizeof(target->session)) != 0 ||
        provenance.request_sequence <= target->peer_sequence ||
        provenance.request_sequence > owner->outgoing.sequence ||
        (int32_t)(now_ms - provenance.received_at_ms) < 0) {
        companion_u5_cota_decision_target_invalidate(target);
        companion_cota_runtime_invalidate(target->config.runtime);
        return false;
    }
    target->peer_snapshot = *decoded;
    memset(decoded, 0, sizeof(*decoded));
    target->peer_sequence = provenance.request_sequence;
    target->peer_received_at_ms = provenance.received_at_ms;
    target->peer_valid = true;
    target->image_confirmation_reconciled = false;
    companion_cota_runtime_t *runtime = target->config.runtime;
    companion_u5_cota_install_owner_t *install = &runtime->install;
    if (runtime->install_bound && !runtime->admit_bound && !runtime->install_admission_bound &&
        !runtime->install_faulted && !runtime->rollback_restricted &&
        !install->candidate_boot_recorded) {
        companion_u5_cota_image_identity_t identity;
        install->resume_peer_transaction = 0U;
        if (owner->pair_authenticated && target->peer_snapshot.candidate_running &&
            install->config.resume_admission != NULL &&
            install->config.resume_admission(install->config.resume_context, target->transaction,
                                             &target->peer_snapshot, &identity)) {
            install->resume_peer_transaction = target->transaction;
            install->resume_peer_received_ms = provenance.received_at_ms;
        }
    }
    if ((target->peer_snapshot.flags & COMPANION_U5_COTA_SNAPSHOT_FLAG_CONFIRMED) != 0U) {
        companion_u5_cota_decision_authorizer_invalidate(&target->authorizer);
        try_confirm_image(target, now_ms);
    } else {
        (void)companion_u5_cota_decision_authorizer_sample(&target->authorizer, now_ms);
    }
    return true;
}

bool companion_u5_cota_decision_target_step(companion_u5_cota_decision_target_t *target,
                                            uint32_t now_ms) {
    companion_cota_runtime_t *runtime;
    u5_cota_session_owner_t *owner;
    uint32_t transaction = 0U;
    uint8_t session[U5_COTA_SESSION_BYTES];
    if (target == NULL || !target->initialized) {
        return false;
    }
    runtime = target->config.runtime;
    owner = &runtime->owner;
    if (!runtime->initialized || runtime->recovery ||
        !u5_cota_session_owner_session(owner, session) || now_ms == 0U) {
        companion_u5_cota_decision_target_invalidate(target);
        return true;
    }
    if (runtime->decision_bound) {
        if (runtime->decision_prepare != companion_u5_cota_decision_authorizer_prepare ||
            runtime->decision_context != &target->authorizer) {
            companion_u5_cota_decision_target_invalidate(target);
            return false;
        }
    } else if (!companion_cota_runtime_bind_decision(
                   runtime, companion_u5_cota_decision_authorizer_prepare, &target->authorizer)) {
        companion_u5_cota_decision_target_invalidate(target);
        return false;
    }
    /* Rollback recovery advances at the runtime cadence, including between
     * reverse SNAPSHOT polls. Original matched RX time still bounds authority. */
    if (runtime->rollback_restricted && target->peer_valid && current_session(target) &&
        fresh(now_ms, target->peer_received_at_ms, COMPANION_U5_COTA_DECISION_PEER_FRESH_MS)) {
        companion_u5_cota_rollback_owner_poll(&target->rollback);
    }
    /* ADMIT owns its package reader and one first-source SNAPSHOT. Never
     * consume that reply or start a competing reverse request. */
    if (runtime->admit_bound && runtime->admit.progress.state == U5_COTA_ADMIT_CHECKING) {
        companion_u5_cota_decision_target_invalidate(target);
        return true;
    }
    /* The serialized runtime consumes its own reverse replies. Drain a
     * previously issued decision snapshot, then yield the slot to BEGIN. */
    if (runtime->install_probe_pending || runtime->source_requested ||
        (runtime->install_probe_waiting_slot && owner->snapshot_state == U5_COTA_SNAPSHOT_IDLE)) {
        return true;
    }
    /* The U5 runtime task runs every 20 ms. The durable two-slot CRC read is
     * needed only when a new reverse poll is due or a matched reply arrived. */
    if (target->transaction == 0U && target->no_admission_checked &&
        owner->snapshot_state == U5_COTA_SNAPSHOT_IDLE) {
        const uint32_t elapsed = now_ms - target->no_admission_checked_at_ms;
        if ((int32_t)elapsed >= 0 && elapsed < COMPANION_U5_COTA_DECISION_SNAPSHOT_INTERVAL_MS) {
            return true;
        }
    }
    if (target->transaction != 0U && target->snapshot_started &&
        owner->snapshot_state != U5_COTA_SNAPSHOT_READY &&
        owner->snapshot_state != U5_COTA_SNAPSHOT_ERROR && current_session(target)) {
        const uint32_t elapsed = now_ms - target->last_snapshot_started_at_ms;
        if ((int32_t)elapsed >= 0 && elapsed < COMPANION_U5_COTA_DECISION_SNAPSHOT_INTERVAL_MS) {
            return true;
        }
    }
    if (!read_transaction(target, &transaction)) {
        const bool had_pending_snapshot =
            target->transaction != 0U && owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE;
        companion_u5_cota_decision_target_invalidate(target);
        if (had_pending_snapshot) {
            companion_cota_runtime_invalidate(runtime);
            return true;
        }
        target->no_admission_checked_at_ms = now_ms;
        target->no_admission_checked = true;
        return true;
    }
    target->no_admission_checked = false;
    if (target->transaction != 0U && transaction != target->transaction &&
        owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE) {
        companion_u5_cota_decision_target_invalidate(target);
        companion_cota_runtime_invalidate(runtime);
        return true;
    }
    if (transaction != target->transaction ||
        memcmp(target->session, session, sizeof(target->session)) != 0) {
        companion_u5_cota_decision_target_invalidate(target);
        target->transaction = transaction;
        memcpy(target->session, session, sizeof(target->session));
    }
    if (!current_session(target)) {
        companion_u5_cota_decision_target_invalidate(target);
        return true;
    }
    if (owner->snapshot_state == U5_COTA_SNAPSHOT_READY) {
        if (!take_peer_snapshot(target, now_ms)) {
            return true;
        }
    } else if (owner->snapshot_state == U5_COTA_SNAPSHOT_ERROR) {
        uint8_t reason = 0U;
        if (!u5_cota_session_owner_snapshot_reject_take(owner, transaction, &reason)) {
            companion_u5_cota_decision_target_invalidate(target);
            companion_cota_runtime_invalidate(runtime);
            return true;
        }
        (void)reason;
        companion_u5_cota_decision_authorizer_invalidate(&target->authorizer);
        target->peer_valid = false;
        target->image_confirmation_reconciled = false;
        target->peer_sequence = 0U;
        target->peer_received_at_ms = 0U;
    }
    if (runtime->install_probe_waiting_slot || owner->snapshot_state != U5_COTA_SNAPSHOT_IDLE ||
        owner->outgoing.pending || owner->reader.state != U5_COTA_READER_IDLE) {
        return true;
    }
    if (target->snapshot_started) {
        const uint32_t elapsed = now_ms - target->last_snapshot_started_at_ms;
        if ((int32_t)elapsed < 0) {
            companion_u5_cota_decision_target_invalidate(target);
            companion_cota_runtime_invalidate(runtime);
            return true;
        }
        if (elapsed < COMPANION_U5_COTA_DECISION_SNAPSHOT_INTERVAL_MS) {
            return true;
        }
    }
    if (!u5_cota_session_owner_snapshot_start(owner, transaction,
                                              COMPANION_U5_COTA_DECISION_SNAPSHOT_TIMEOUT_MS)) {
        companion_u5_cota_decision_target_invalidate(target);
        companion_cota_runtime_invalidate(runtime);
        return true;
    }
    target->last_snapshot_started_at_ms = now_ms;
    target->snapshot_started = true;
    return true;
}
