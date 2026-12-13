#ifndef U5_OTA_STAGING_H
#define U5_OTA_STAGING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMPANION_U5_OTA_STAGING_MAX_WRITE_BYTES 512U

typedef bool (*companion_u5_ota_staging_erase_fn)(void *context, uint32_t address, uint32_t bytes);
typedef bool (*companion_u5_ota_staging_write_fn)(void *context, uint32_t address,
                                                  const uint8_t *bytes, size_t length);
typedef bool (*companion_u5_ota_staging_read_fn)(void *context, uint32_t address, uint8_t *bytes,
                                                 size_t length);

typedef struct {
    void *context;
    companion_u5_ota_staging_erase_fn erase;
    companion_u5_ota_staging_write_fn write;
    companion_u5_ota_staging_read_fn read;
} companion_u5_ota_staging_backend_t;

typedef struct {
    companion_u5_ota_staging_backend_t backend;
    uint32_t image_bytes;
    uint32_t committed_bytes;
    uint32_t erase_offset;
    uint32_t erase_bytes;
    bool active;
    bool preparing;
    bool ready;
    bool complete;
    bool faulted;
    uint8_t verify[COMPANION_U5_OTA_STAGING_MAX_WRITE_BYTES];
} companion_u5_ota_staging_t;

bool companion_u5_ota_staging_begin(companion_u5_ota_staging_t *staging,
                                    const companion_u5_ota_staging_backend_t *backend,
                                    uint32_t image_bytes);
/* Preparation covers the full Secondary slot (including its trailer).
 * Deferred preparation erases exactly one target Flash page per step. */
bool companion_u5_ota_staging_begin_deferred(companion_u5_ota_staging_t *staging,
                                             const companion_u5_ota_staging_backend_t *backend,
                                             uint32_t image_bytes);
bool companion_u5_ota_staging_prepare_step(companion_u5_ota_staging_t *staging);
/* Reattach checked journal progress after an interrupted transfer. */
bool companion_u5_ota_staging_resume(companion_u5_ota_staging_t *staging,
                                     const companion_u5_ota_staging_backend_t *backend,
                                     uint32_t image_bytes, uint32_t committed_bytes);
/* Backends read/write complete 16-byte Flash units. The final logical image
 * tail is padded with FF. Matching units are compared, never reprogrammed. */
bool companion_u5_ota_staging_write(companion_u5_ota_staging_t *staging, uint32_t offset,
                                    const uint8_t *bytes, size_t length);
bool companion_u5_ota_staging_finish(companion_u5_ota_staging_t *staging);

#endif
