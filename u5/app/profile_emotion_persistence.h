#ifndef COMPANION_U5_PROFILE_EMOTION_PERSISTENCE_H
#define COMPANION_U5_PROFILE_EMOTION_PERSISTENCE_H

#include "profile_emotion_service.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_PROFILE_JOURNAL_SLOT_COUNT (2U)
#define COMPANION_U5_PROFILE_JOURNAL_SLOT_BYTES (2048U)

typedef bool (*companion_u5_profile_journal_read_slot_fn)(void *context, uint8_t slot,
                                                          uint8_t *bytes, size_t capacity,
                                                          size_t *length);
typedef bool (*companion_u5_profile_journal_write_slot_fn)(void *context, uint8_t slot,
                                                           const uint8_t *bytes, size_t length);

typedef struct {
    void *context;
    companion_u5_profile_journal_read_slot_fn read_slot;
    companion_u5_profile_journal_write_slot_fn write_slot;
} companion_u5_profile_journal_config_t;

typedef struct {
    companion_u5_profile_journal_config_t config;
    uint32_t generation;
    uint8_t active_slot;
    bool initialized;
    /* True only when both backend reads succeeded and contained no record. */
    bool empty;
    bool restore_fault;
} companion_u5_profile_journal_t;

typedef enum {
    COMPANION_U5_PROFILE_JOURNAL_SOURCE_NONE = 0,
    COMPANION_U5_PROFILE_JOURNAL_SOURCE_PERSISTENT,
    COMPANION_U5_PROFILE_JOURNAL_SOURCE_LEGACY,
} companion_u5_profile_journal_source_t;

/* The journal persists U5-owned profile, relationship, authorization, affect
 * summary and anti-replay identifiers. It excludes raw image/audio, biometric
 * templates, feature vectors and transient observation snapshots. */
bool companion_u5_profile_journal_init(companion_u5_profile_journal_t *journal,
                                       const companion_u5_profile_journal_config_t *config);

/* Encodes one field-wise, CRC-protected journal record. The output is stable
 * across compiler layout and padding changes and contains no raw media. */
bool companion_u5_profile_journal_encode(const companion_u5_profile_emotion_service_t *service,
                                         uint32_t generation, uint8_t *slot, size_t slot_capacity,
                                         size_t *slot_length);

/* Decodes exactly one complete journal record. Failure leaves service empty. */
bool companion_u5_profile_journal_decode(const uint8_t *slot, size_t slot_length,
                                         companion_u5_profile_emotion_service_t *service,
                                         uint32_t *generation);

/* Selects the newest valid record. Equal generations fail closed rather than
 * choosing an ambiguous state. */
bool companion_u5_profile_journal_select_newest(const uint8_t *slot_a, size_t slot_a_length,
                                                const uint8_t *slot_b, size_t slot_b_length,
                                                companion_u5_profile_emotion_service_t *service,
                                                uint32_t *generation, uint8_t *active_slot);

/* Selects one logical slot while migrating between physical regions. A valid
 * newer record wins. Equal generations must be byte-identical; otherwise the
 * split state is rejected rather than selected arbitrarily. */
bool companion_u5_profile_journal_select_migration_source(
    const uint8_t *persistent, size_t persistent_length, const uint8_t *legacy,
    size_t legacy_length, companion_u5_profile_journal_source_t *source, uint32_t *generation);

/* Restore chooses the newest valid backend slot. If no slot is valid, it
 * initializes an empty safe service and returns false. */
bool companion_u5_profile_journal_restore(companion_u5_profile_journal_t *journal,
                                          companion_u5_profile_emotion_service_t *service);

/* Save writes only the inactive slot and rereads/verifies it before advancing
 * the active generation. A failed write leaves the older valid slot intact. */
bool companion_u5_profile_journal_save(companion_u5_profile_journal_t *journal,
                                       const companion_u5_profile_emotion_service_t *service);

#endif
