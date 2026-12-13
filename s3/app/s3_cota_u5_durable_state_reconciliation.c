#include "s3_cota_u5_durable_state_reconciliation.h"

bool companion_s3_cota_u5_durable_source_idle(const companion_s3_cota_u5_durable_state_t *peer) {
    /* U5DS v1: MCUboot NONE=1, confirmed image=3, both journals EMPTY=0. */
    return peer != NULL && peer->swap_type == 1U && peer->image_state == 3U &&
           peer->admission_result == 0U && peer->admission_valid == 0U &&
           peer->admission_transaction == 0U && peer->install_result == 0U &&
           peer->install_valid == 0U && peer->install_transaction == 0U;
}

uint32_t companion_s3_cota_u5_durable_preinstall_transaction(
    const companion_s3_cota_u5_durable_state_t *peer) {
    return peer != NULL && peer->swap_type == 1U && peer->image_state == 3U &&
                   peer->admission_result == 1U && peer->admission_valid == 1U &&
                   peer->install_result == 0U && peer->install_valid == 0U &&
                   peer->install_transaction == 0U
               ? peer->admission_transaction
               : 0U;
}

companion_s3_cota_u5_durable_reconciliation_t
companion_s3_cota_u5_durable_state_reconcile(const companion_s3_cota_u5_durable_state_t *peer,
                                             const companion_joint_ota_journal_snapshot_t *local) {
    if (peer == NULL || local == NULL) {
        return COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE;
    }
    if ((peer->admission_valid != 0U && peer->admission_result != 1U) ||
        (peer->admission_valid == 0U && peer->admission_result != 0U) ||
        (peer->install_valid == 0U && peer->install_result != 0U)) {
        return COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE;
    }
    if (!local->present) {
        return peer->admission_transaction == 0U && peer->install_transaction == 0U
                   ? COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_EMPTY_MATCH
                   : COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_MISMATCH;
    }
    if (local->record.transaction_id == 0U || peer->admission_valid == 0U ||
        peer->admission_transaction != local->record.transaction_id ||
        (peer->install_valid != 0U && peer->install_transaction != local->record.transaction_id)) {
        return COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_MISMATCH;
    }
    return COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_TRANSACTION_MATCH;
}
