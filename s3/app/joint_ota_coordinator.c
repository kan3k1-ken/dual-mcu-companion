#include "joint_ota_coordinator.h"

#include <stddef.h>

static bool record_valid(const companion_joint_ota_record_t *r) {
    if (r == NULL || r->transaction_id == 0U || r->stage < COMPANION_JOINT_OTA_VERIFIED ||
        r->stage > COMPANION_JOINT_OTA_CONFIRM_RECOVERY ||
        r->s3_boots > COMPANION_JOINT_OTA_MAX_BOOTS ||
        r->u5_boots > COMPANION_JOINT_OTA_MAX_BOOTS) {
        return false;
    }
    uint8_t nonzero = 0U;
    for (unsigned i = 0U; i < sizeof(r->manifest_sha256); ++i) {
        nonzero |= r->manifest_sha256[i];
    }
    return nonzero != 0U;
}

static bool persist(companion_joint_ota_t *owner, const companion_joint_ota_t *next) {
    if (!owner->save(owner->context, &next->record)) {
        owner->faulted = true;
        owner->health_active = false;
        owner->record.stage = COMPANION_JOINT_OTA_MAINTENANCE;
        return false;
    }
    *owner = *next;
    return true;
}

bool companion_joint_ota_begin(companion_joint_ota_t *owner,
                               const companion_joint_ota_record_t *verified_package,
                               companion_joint_ota_save_fn save, void *context) {
    if (owner == NULL || owner->initialized || !record_valid(verified_package) || save == NULL ||
        verified_package->stage != COMPANION_JOINT_OTA_VERIFIED ||
        verified_package->sequence != 0U || verified_package->s3_boots != 0U ||
        verified_package->u5_boots != 0U) {
        return false;
    }
    *owner = (companion_joint_ota_t){
        .record = *verified_package, .save = save, .context = context, .initialized = true};
    const companion_joint_ota_t next = *owner;
    return persist(owner, &next);
}

bool companion_joint_ota_restore(companion_joint_ota_t *owner,
                                 const companion_joint_ota_record_t *record,
                                 companion_joint_ota_save_fn save, void *context) {
    if (owner == NULL || owner->initialized || save == NULL || !record_valid(record)) {
        return false;
    }
    *owner = (companion_joint_ota_t){
        .record = *record, .save = save, .context = context, .initialized = true};
    if (record->stage == COMPANION_JOINT_OTA_CONFIRM) {
        // A crash may occur after only one board confirms. Preserve the
        // interrupted-CONFIRM origin, but restrict every action until exact
        // decision, image, counter and boot-state reconciliation.
        companion_joint_ota_t recovered = *owner;
        recovered.record.stage = COMPANION_JOINT_OTA_CONFIRM_RECOVERY;
        return persist(owner, &recovered);
    }
    return true;
}

static bool safe_install(const companion_joint_ota_event_t *e) {
    return e->authorized && e->u5_safe && e->stable_power;
}

static bool healthy_pair(const companion_joint_ota_event_t *e) {
    return e->new_pair_verified && e->s3_healthy && e->u5_healthy && e->link_healthy &&
           e->stable_power && e->u5_safe;
}

static bool finalized_pair(const companion_joint_ota_event_t *e) {
    return healthy_pair(e) && e->s3_confirmed && e->u5_confirmed && e->exact_decision &&
           e->s3_floor_reconciled && e->u5_floor_reconciled;
}

static void sample_pair_health(companion_joint_ota_t *next,
                               const companion_joint_ota_event_t *event) {
    if (!healthy_pair(event)) {
        next->health_active = false;
        return;
    }
    if (!next->health_active ||
        event->now_ms - next->last_health_ms > COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS) {
        next->health_active = true;
        next->healthy_since_ms = event->now_ms;
    }
    next->last_health_ms = event->now_ms;
}

bool companion_joint_ota_step(companion_joint_ota_t *owner, const companion_joint_ota_event_t *e) {
    if (owner == NULL || e == NULL || !owner->initialized || owner->faulted ||
        e->transaction_id != owner->record.transaction_id || owner->record.sequence == UINT32_MAX ||
        e->sequence != owner->record.sequence + 1U || e->kind < COMPANION_JOINT_OTA_INSTALL ||
        e->kind > COMPANION_JOINT_OTA_SUCCESSOR_PAIR_READY) {
        return false;
    }
    companion_joint_ota_t next = *owner;
    companion_joint_ota_record_t *r = &next.record;
    if (e->kind == COMPANION_JOINT_OTA_CANCEL) {
        if (!e->authorized || r->stage > COMPANION_JOINT_OTA_WAIT_POWER) {
            return false;
        }
        r->stage = COMPANION_JOINT_OTA_CANCELLED;
    } else if (e->kind == COMPANION_JOINT_OTA_FAIL) {
        if (r->stage < COMPANION_JOINT_OTA_S3_TRIAL || r->stage > COMPANION_JOINT_OTA_CONFIRM) {
            return false;
        }
        r->stage = r->stage == COMPANION_JOINT_OTA_CONFIRM ? COMPANION_JOINT_OTA_MAINTENANCE
                                                           : COMPANION_JOINT_OTA_ROLLBACK;
    } else if (e->kind == COMPANION_JOINT_OTA_S3_BOOT) {
        if (r->stage < COMPANION_JOINT_OTA_S3_TRIAL || r->stage > COMPANION_JOINT_OTA_HEALTH) {
            return false;
        }
        if (r->s3_boots == COMPANION_JOINT_OTA_MAX_BOOTS) {
            r->stage = COMPANION_JOINT_OTA_ROLLBACK;
        } else {
            ++r->s3_boots;
        }
        /* A measured restart revokes the uninterrupted pair-health window,
         * including after transfer/trial has advanced beyond S3_TRIAL. */
        next.health_active = false;
    } else if (e->kind == COMPANION_JOINT_OTA_S3_CONFIRMED) {
        if ((r->stage != COMPANION_JOINT_OTA_CONFIRM &&
             r->stage != COMPANION_JOINT_OTA_CONFIRM_RECOVERY) ||
            !e->s3_confirmed || !e->exact_decision || !next.health_active ||
            e->now_ms - next.last_health_ms > COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS ||
            (int32_t)(e->now_ms - next.healthy_since_ms) < 0 ||
            e->now_ms - next.healthy_since_ms < COMPANION_JOINT_OTA_HEALTH_MS) {
            return false;
        }
        r->stage = COMPANION_JOINT_OTA_CONFIRM_RECOVERY;
        next.health_active = false;
    } else {
        switch (r->stage) {
        case COMPANION_JOINT_OTA_VERIFIED:
            if (e->kind != COMPANION_JOINT_OTA_INSTALL || !e->authorized || !e->u5_safe ||
                !e->old_pair_verified || !e->s3_candidate_verified || !e->u5_candidate_verified) {
                return false;
            }
            r->stage = COMPANION_JOINT_OTA_WAIT_POWER;
            break;
        case COMPANION_JOINT_OTA_WAIT_POWER:
            if (e->kind != COMPANION_JOINT_OTA_POWER_READY || !safe_install(e) ||
                !e->old_pair_verified || !e->s3_candidate_verified || !e->u5_candidate_verified) {
                return false;
            }
            r->stage = COMPANION_JOINT_OTA_S3_TRIAL;
            break;
        case COMPANION_JOINT_OTA_S3_TRIAL:
            if (e->kind == COMPANION_JOINT_OTA_SUCCESSOR_PAIR_READY && r->s3_boots != 0U &&
                r->u5_boots == 0U && e->s3_candidate_verified && e->u5_candidate_verified &&
                healthy_pair(e)) {
                /* The paired successor starts from a measured local U5 trial.
                 * It has no ordinary UART staging/boot sequence to replay. */
                r->u5_boots = 1U;
                r->stage = COMPANION_JOINT_OTA_HEALTH;
            } else if (e->kind == COMPANION_JOINT_OTA_S3_READY && r->s3_boots != 0U &&
                       safe_install(e) && e->s3_candidate_verified && e->s3_healthy &&
                       e->u5_healthy && e->link_healthy && e->transitional_pair_verified) {
                r->stage = COMPANION_JOINT_OTA_U5_TRANSFER;
            } else {
                return false;
            }
            break;
        case COMPANION_JOINT_OTA_U5_TRANSFER:
            if (e->kind != COMPANION_JOINT_OTA_U5_STAGED || !safe_install(e) ||
                !e->s3_candidate_verified || !e->u5_candidate_verified ||
                !e->transitional_pair_verified || !e->link_healthy) {
                return false;
            }
            r->stage = COMPANION_JOINT_OTA_U5_TRIAL;
            break;
        case COMPANION_JOINT_OTA_U5_TRIAL:
            if (e->kind == COMPANION_JOINT_OTA_U5_BOOT) {
                if (r->u5_boots == COMPANION_JOINT_OTA_MAX_BOOTS) {
                    r->stage = COMPANION_JOINT_OTA_ROLLBACK;
                } else {
                    ++r->u5_boots;
                }
            } else if (e->kind == COMPANION_JOINT_OTA_U5_READY && r->u5_boots != 0U &&
                       e->s3_candidate_verified && e->u5_candidate_verified && healthy_pair(e)) {
                r->stage = COMPANION_JOINT_OTA_HEALTH;
            } else {
                return false;
            }
            break;
        case COMPANION_JOINT_OTA_HEALTH:
            if (e->kind != COMPANION_JOINT_OTA_HEALTH_SAMPLE) {
                return false;
            }
            sample_pair_health(&next, e);
            if (next.health_active &&
                e->now_ms - next.healthy_since_ms >= COMPANION_JOINT_OTA_HEALTH_MS) {
                r->stage = COMPANION_JOINT_OTA_CONFIRM;
            }
            break;
        case COMPANION_JOINT_OTA_CONFIRM:
            if (e->kind == COMPANION_JOINT_OTA_HEALTH_SAMPLE) {
                sample_pair_health(&next, e);
                break;
            }
            if (e->kind != COMPANION_JOINT_OTA_CONFIRM_ACK || !finalized_pair(e) ||
                !next.health_active ||
                e->now_ms - next.last_health_ms > COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS ||
                (int32_t)(e->now_ms - next.healthy_since_ms) < 0 ||
                e->now_ms - next.healthy_since_ms < COMPANION_JOINT_OTA_HEALTH_MS) {
                return false;
            }
            r->stage = COMPANION_JOINT_OTA_COMPLETED;
            break;
        case COMPANION_JOINT_OTA_CONFIRM_RECOVERY:
            if (e->kind == COMPANION_JOINT_OTA_HEALTH_SAMPLE) {
                if (e->s3_candidate_verified && e->u5_candidate_verified && healthy_pair(e)) {
                    sample_pair_health(&next, e);
                } else if (finalized_pair(e)) {
                    sample_pair_health(&next, e);
                } else {
                    next.health_active = false;
                }
                break;
            }
            if (e->kind != COMPANION_JOINT_OTA_FINALIZE_ACK || !finalized_pair(e) ||
                !next.health_active ||
                e->now_ms - next.last_health_ms > COMPANION_JOINT_OTA_MAX_HEALTH_GAP_MS ||
                (int32_t)(e->now_ms - next.healthy_since_ms) < 0 ||
                e->now_ms - next.healthy_since_ms < COMPANION_JOINT_OTA_HEALTH_MS) {
                return false;
            }
            r->stage = COMPANION_JOINT_OTA_COMPLETED;
            break;
        case COMPANION_JOINT_OTA_ROLLBACK:
            if (e->kind != COMPANION_JOINT_OTA_OLD_PAIR_READY || !e->old_pair_verified ||
                !e->s3_healthy || !e->u5_healthy || !e->link_healthy || !e->stable_power) {
                return false;
            }
            r->stage = COMPANION_JOINT_OTA_REVERTED;
            break;
        default:
            return false;
        }
    }
    r->sequence = e->sequence;
    if (e->kind == COMPANION_JOINT_OTA_HEALTH_SAMPLE && r->stage == owner->record.stage) {
        // Health observations authorize no durable action. Reset always starts
        // a new full window; only the transition to CONFIRM must reach Flash.
        *owner = next;
        return true;
    }
    return persist(owner, &next);
}

bool companion_joint_ota_restricted(const companion_joint_ota_t *owner) {
    return owner == NULL || !owner->initialized || owner->faulted ||
           (owner->record.stage != COMPANION_JOINT_OTA_VERIFIED &&
            owner->record.stage != COMPANION_JOINT_OTA_CANCELLED &&
            owner->record.stage != COMPANION_JOINT_OTA_REVERTED &&
            owner->record.stage != COMPANION_JOINT_OTA_COMPLETED);
}
