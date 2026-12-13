#ifndef COMPANION_S3_COTA_PAIR_RECORD_H
#define COMPANION_S3_COTA_PAIR_RECORD_H

#include "s3_cota_pair_auth.h"

#include <stdbool.h>

typedef struct {
    s3_cota_pair_record_t record;
    bool ready;
} companion_s3_cota_pair_record_store_t;

/* Reads the two independently retained encrypted-NVS copies. It never creates,
 * repairs, or writes pairing material. */
bool companion_s3_cota_pair_record_load(companion_s3_cota_pair_record_store_t *store);
void companion_s3_cota_pair_record_clear(companion_s3_cota_pair_record_store_t *store);

typedef enum {
    COMPANION_S3_COTA_PAIR_INSTALL_DISABLED = 0,
    COMPANION_S3_COTA_PAIR_INSTALL_REFUSED,
    COMPANION_S3_COTA_PAIR_INSTALL_PRESENT,
    COMPANION_S3_COTA_PAIR_INSTALL_INSTALLED,
    COMPANION_S3_COTA_PAIR_INSTALL_UNCERTAIN
} companion_s3_cota_pair_install_result_t;

/* Dedicated local maintenance caller only, after encrypted NVS initialization
 * and authentication of this exact record, recipient and clean running image.
 * The guard must revalidate that authorization and local idle/power/safety on
 * every call, must not reenter NVS or mutate the record, and must never log the
 * secret. The input and calling task stack must reside in internal RAM.
 *
 * Normal firmware returns DISABLED with no SDK access. The explicit maintenance
 * build writes only missing cota_pair/pair0,pair1, never overwrites any existing
 * differing/corrupt bytes, and permits restart with the identical record after
 * one copy was committed. INSTALLED/PRESENT requires exact two-copy readback
 * under current authorization. An attempted write with uncertain outcome returns
 * UNCERTAIN; retry only the same record after storage/transport reconciliation.
 * Caller wipes its input after use. This is not bilateral pairing acceptance. */
typedef bool (*companion_s3_cota_pair_install_guard_fn)(void *context,
                                                        const s3_cota_pair_record_t *record);
companion_s3_cota_pair_install_result_t
companion_s3_cota_pair_record_install(const s3_cota_pair_record_t *record,
                                      companion_s3_cota_pair_install_guard_fn guard, void *context);

#endif
