#ifndef U5_COTA_PAIR_RECORD_H
#define U5_COTA_PAIR_RECORD_H

#include "u5_cota_session_owner.h"

#define U5_COTA_PAIR_RECORD_BYTES 70U
#define U5_COTA_PAIR_PROGRAM_BYTES 16U
#define U5_COTA_PAIR_STORAGE_BYTES 80U

typedef bool (*u5_cota_pair_storage_read_fn)(void *, uint8_t, uint8_t *, size_t);

/* CPR1 is shared with S3 encrypted NVS. Both copies must be identical and
 * valid, and the recipient UID must match hardware. CRC is corruption
 * detection, not authorization. This API never writes or repairs storage. */
bool u5_cota_pair_record_load(u5_cota_pair_storage_read_fn read, void *context,
                              const uint8_t local_uid[12], u5_cota_pair_record_t *record);

typedef enum {
    U5_COTA_PAIR_INSTALL_DISABLED = 0,
    U5_COTA_PAIR_INSTALL_REFUSED,
    U5_COTA_PAIR_INSTALL_PRESENT,
    U5_COTA_PAIR_INSTALL_INSTALLED,
    U5_COTA_PAIR_INSTALL_UNCERTAIN
} u5_cota_pair_install_result_t;

/* Local authenticated maintenance only. The guard revalidates the exact input,
 * recipient, clean image, native protections and local idle/power/safety before
 * each effect; it must not mutate input or reenter storage. Read returns the
 * complete padded 80 bytes; program writes one erased aligned 16-byte unit.
 * There is deliberately no erase callback. Conflicting/torn units refuse;
 * already exact units may be resumed without reprogramming their ECC bits.
 * The sole task owner serializes all access. Caller wipes the borrowed record.
 * INSTALLED/PRESENT requires both complete copies under current authorization,
 * not bilateral commissioning or OTA acceptance. */
typedef bool (*u5_cota_pair_install_guard_fn)(void *, const u5_cota_pair_record_t *);
typedef bool (*u5_cota_pair_program_fn)(void *, uint8_t, size_t, const uint8_t *, size_t);
typedef struct {
    void *context;
    u5_cota_pair_storage_read_fn read;
    u5_cota_pair_program_fn program;
    u5_cota_pair_install_guard_fn guard;
} u5_cota_pair_install_config_t;

u5_cota_pair_install_result_t
u5_cota_pair_record_install(const u5_cota_pair_install_config_t *config,
                            const uint8_t local_uid[12], const u5_cota_pair_record_t *record);

#endif
