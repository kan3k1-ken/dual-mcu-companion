#ifndef COMPANION_U5_COTA_ADMISSION_JOURNAL_H
#define COMPANION_U5_COTA_ADMISSION_JOURNAL_H

#include "u5_cota_admit.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One record is deliberately much smaller than a Persistent Flash page. The
 * target adapter erases one complete page per slot, while this exact record
 * gives host and target implementations the same byte contract. */
#define COMPANION_U5_COTA_ADMISSION_SLOT_COUNT 2U
#define COMPANION_U5_COTA_ADMISSION_RECORD_BYTES 512U
#define COMPANION_U5_COTA_ADMISSION_RECORD_HEADER_BYTES 16U
#define COMPANION_U5_COTA_ADMISSION_RECORD_CRC_BYTES 4U
#define COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET                                             \
    COMPANION_U5_COTA_ADMISSION_RECORD_HEADER_BYTES
#define COMPANION_U5_COTA_ADMISSION_RECORD_CRC_OFFSET                                              \
    (COMPANION_U5_COTA_ADMISSION_RECORD_BODY_OFFSET + U5_COTA_ADMIT_BODY_BYTES)

typedef struct {
    void *context;
    bool (*read)(void *context, uint8_t slot, uint8_t *record, size_t size);
    bool (*erase)(void *context, uint8_t slot);
    bool (*program)(void *context, uint8_t slot, const uint8_t *record, size_t size);
} companion_u5_cota_admission_storage_t;

typedef struct {
    uint32_t generation;
    uint32_t peripheral_baseline_mask;
    uint32_t verified_image_bytes;
    uint8_t slot;
    uint8_t body[U5_COTA_ADMIT_BODY_BYTES];
    bool initialized;
    bool peripheral_baseline_valid;
    bool decision_present;
} companion_u5_cota_admission_state_t;

/* This callback is supplied by the serialized target owner after independently
 * checking the continuous joint-health window, exact running pair and peer's
 * durable decision. It must not treat the CJD1 admission body as authority. */
typedef bool (*companion_u5_cota_decision_authorize_fn)(
    void *context, const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
    const companion_u5_cota_admission_state_t *current);

typedef enum {
    COMPANION_U5_COTA_ADMISSION_LOAD_EMPTY = 0,
    COMPANION_U5_COTA_ADMISSION_LOAD_VALID,
    COMPANION_U5_COTA_ADMISSION_LOAD_CORRUPT,
    COMPANION_U5_COTA_ADMISSION_LOAD_IO_ERROR,
} companion_u5_cota_admission_load_result_t;

/* The CJD1 body is shared with joint confirmation. Validate the exact
 * identity, hashes and source/floor/target counter ordering before storing it. */
bool companion_u5_cota_admission_body_validate(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES]);

/* Record encoding is canonical and independent of native struct padding. */
bool companion_u5_cota_admission_record_encode(const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                               uint32_t generation, uint8_t *record, size_t size);
bool companion_u5_cota_admission_record_encode_with_baseline(
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t generation, uint32_t baseline_mask,
    uint8_t *record, size_t size);
bool companion_u5_cota_admission_record_decode(const uint8_t *record, size_t size,
                                               uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                               uint32_t *generation);
bool companion_u5_cota_admission_select(const uint8_t *slot0, const uint8_t *slot1,
                                        companion_u5_cota_admission_state_t *selected);

/* Empty is a valid first-boot result. A non-erased but unusable pair is
 * corruption and must stay closed; storage callback failures are distinct. */
companion_u5_cota_admission_load_result_t
companion_u5_cota_admission_load(const companion_u5_cota_admission_storage_t *storage,
                                 companion_u5_cota_admission_state_t *selected);

/* Writes only the inactive slot, then reads and decodes both slots again. A
 * failed write never advances the returned state. */
bool companion_u5_cota_admission_write(const companion_u5_cota_admission_storage_t *storage,
                                       const uint8_t body[U5_COTA_ADMIT_BODY_BYTES],
                                       companion_u5_cota_admission_state_t *selected);
bool companion_u5_cota_admission_write_with_baseline(
    const companion_u5_cota_admission_storage_t *storage,
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t baseline_mask,
    companion_u5_cota_admission_state_t *selected);
bool companion_u5_cota_admission_write_verified(
    const companion_u5_cota_admission_storage_t *storage,
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], uint32_t baseline_mask, uint32_t image_bytes,
    companion_u5_cota_admission_state_t *selected);

/* Upgrades only an exact V2 admission to a distinct V3 decision record in the
 * inactive existing slot, then reads it back. The authorizer is mandatory and
 * also runs for an idempotent replay; a failed write may still have committed,
 * so callers must reread before retry. No boot confirmation occurs here. */
bool companion_u5_cota_admission_write_decision(
    const companion_u5_cota_admission_storage_t *storage,
    const uint8_t body[U5_COTA_ADMIT_BODY_BYTES], companion_u5_cota_decision_authorize_fn authorize,
    void *authorize_context, companion_u5_cota_admission_state_t *selected);

#endif
