#ifndef COMPANION_S3_ESPCLAW_OFFICIAL_ADAPTER_H
#define COMPANION_S3_ESPCLAW_OFFICIAL_ADAPTER_H

#include <stdbool.h>
#include <stddef.h>

#include "xiaozhi_mcp_catalog.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the pinned official ESP-Claw runtime on the S3 board.  The board
 * adapter owns only storage/path setup and never touches Xiaozhi audio state. */
typedef bool (*companion_s3_espclaw_status_provider_fn)(void *context, char *output,
                                                        size_t output_size);

bool companion_s3_espclaw_official_bind_status_provider(
    companion_s3_espclaw_status_provider_fn provider, void *context);
bool companion_s3_espclaw_official_read_status(char *output, size_t output_size);
bool companion_s3_espclaw_official_start(void);
bool companion_s3_espclaw_official_attach_xiaozhi(companion_s3_xiaozhi_mcp_catalog_t *catalog);

#ifdef __cplusplus
}
#endif

#endif
