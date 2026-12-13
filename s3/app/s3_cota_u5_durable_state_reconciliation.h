#ifndef COMPANION_S3_COTA_U5_DURABLE_STATE_RECONCILIATION_H
#define COMPANION_S3_COTA_U5_DURABLE_STATE_RECONCILIATION_H

#include "joint_ota_journal.h"
#include "s3_cota_u5_durable_state_owner.h"

typedef enum {
    COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE = 0,
    COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_EMPTY_MATCH,
    COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_TRANSACTION_MATCH,
    COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_MISMATCH
} companion_s3_cota_u5_durable_reconciliation_t;

companion_s3_cota_u5_durable_reconciliation_t
companion_s3_cota_u5_durable_state_reconcile(const companion_s3_cota_u5_durable_state_t *peer,
                                             const companion_joint_ota_journal_snapshot_t *local);
bool companion_s3_cota_u5_durable_source_idle(const companion_s3_cota_u5_durable_state_t *peer);
uint32_t companion_s3_cota_u5_durable_preinstall_transaction(
    const companion_s3_cota_u5_durable_state_t *peer);

#endif
