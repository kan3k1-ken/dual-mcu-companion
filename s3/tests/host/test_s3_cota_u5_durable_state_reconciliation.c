#include "s3_cota_u5_durable_state_reconciliation.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static companion_s3_cota_u5_durable_state_t empty_peer(void) {
    return (companion_s3_cota_u5_durable_state_t){
        .admission_result = 1U,
        .admission_valid = 1U,
        .install_result = 0U,
    };
}

static companion_joint_ota_journal_snapshot_t active_journal(uint32_t transaction) {
    companion_joint_ota_journal_snapshot_t local = {.present = true};
    local.record.transaction_id = transaction;
    return local;
}

static void test_empty_pair_matches_empty_durable_state(void) {
    companion_s3_cota_u5_durable_state_t peer = empty_peer();
    const companion_joint_ota_journal_snapshot_t local = {0};
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_EMPTY_MATCH);
    peer.admission_result = 0U;
    peer.admission_valid = 0U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_EMPTY_MATCH);
}

static void test_transaction_matches_admission_and_install(void) {
    companion_s3_cota_u5_durable_state_t peer = empty_peer();
    companion_joint_ota_journal_snapshot_t local = active_journal(42U);
    peer.admission_transaction = 42U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_TRANSACTION_MATCH);
    peer.install_valid = 1U;
    peer.install_result = 1U;
    peer.install_transaction = 42U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_TRANSACTION_MATCH);
}

static void test_orphaned_or_conflicting_transaction_fails_closed(void) {
    companion_s3_cota_u5_durable_state_t peer = empty_peer();
    companion_joint_ota_journal_snapshot_t local = {0};
    peer.admission_transaction = 42U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_MISMATCH);
    local = active_journal(42U);
    peer.admission_transaction = 43U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_MISMATCH);
    peer.admission_transaction = 42U;
    peer.install_valid = 1U;
    peer.install_result = 1U;
    peer.install_transaction = 43U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_MISMATCH);
}

static void test_unavailable_journals_do_not_match(void) {
    companion_s3_cota_u5_durable_state_t peer = empty_peer();
    companion_joint_ota_journal_snapshot_t local = {0};
    peer.admission_valid = 0U;
    peer.admission_result = 3U;
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE);
    CHECK(companion_s3_cota_u5_durable_state_reconcile(NULL, &local) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE);
    CHECK(companion_s3_cota_u5_durable_state_reconcile(&peer, NULL) ==
          COMPANION_S3_COTA_U5_DURABLE_RECONCILIATION_UNAVAILABLE);
}

static void test_orphan_requires_confirmed_source_and_both_explicitly_empty_journals(void) {
    const companion_s3_cota_u5_durable_state_t idle = {.swap_type = 1U, .image_state = 3U};
    companion_s3_cota_u5_durable_state_t invalid = idle;
    CHECK(companion_s3_cota_u5_durable_source_idle(&idle));
    CHECK(!companion_s3_cota_u5_durable_source_idle(NULL));
#define NON_IDLE(field, value)                                                                     \
    do {                                                                                           \
        invalid = idle;                                                                            \
        invalid.field = (value);                                                                   \
        CHECK(!companion_s3_cota_u5_durable_source_idle(&invalid));                                \
    } while (0)
    NON_IDLE(swap_type, 2U);
    NON_IDLE(image_state, 2U);
    NON_IDLE(admission_result, 3U);
    NON_IDLE(admission_valid, 1U);
    NON_IDLE(admission_transaction, 1U);
    NON_IDLE(install_result, 5U);
    NON_IDLE(install_valid, 1U);
    NON_IDLE(install_transaction, 1U);
#undef NON_IDLE
}

static void test_preinstall_requires_exactly_one_admission_and_no_install_or_swap(void) {
    const companion_s3_cota_u5_durable_state_t preinstall = {
        .swap_type = 1U,
        .image_state = 3U,
        .admission_result = 1U,
        .admission_valid = 1U,
        .admission_transaction = 2U,
    };
    companion_s3_cota_u5_durable_state_t invalid;
    CHECK(companion_s3_cota_u5_durable_preinstall_transaction(&preinstall) == 2U);
    CHECK(companion_s3_cota_u5_durable_preinstall_transaction(NULL) == 0U);
    CHECK(!companion_s3_cota_u5_durable_source_idle(&preinstall));
#define NO_RESUME(field, value)                                                                    \
    do {                                                                                           \
        invalid = preinstall;                                                                      \
        invalid.field = (value);                                                                   \
        CHECK(companion_s3_cota_u5_durable_preinstall_transaction(&invalid) == 0U);                \
    } while (0)
    NO_RESUME(swap_type, 2U);
    NO_RESUME(image_state, 2U);
    NO_RESUME(admission_result, 3U);
    NO_RESUME(admission_valid, 0U);
    NO_RESUME(admission_transaction, 0U);
    NO_RESUME(install_result, 5U);
    NO_RESUME(install_valid, 1U);
    NO_RESUME(install_transaction, 2U);
#undef NO_RESUME
}

int main(void) {
    test_empty_pair_matches_empty_durable_state();
    test_transaction_matches_admission_and_install();
    test_orphaned_or_conflicting_transaction_fails_closed();
    test_unavailable_journals_do_not_match();
    test_orphan_requires_confirmed_source_and_both_explicitly_empty_journals();
    test_preinstall_requires_exactly_one_admission_and_no_install_or_swap();
    if (failures != 0) {
        return 1;
    }
    puts("PASS: U5 durable transactions reconcile against the S3 joint OTA journal");
    return 0;
}
