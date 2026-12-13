#include "u5_ota_staging.h"

#include "u5_ota_partitions.h"

#include <string.h>

static bool erased(const uint8_t *bytes, size_t length) {
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        if (bytes[index] != UINT8_MAX) {
            return false;
        }
    }
    return true;
}

bool companion_u5_ota_staging_begin(companion_u5_ota_staging_t *staging,
                                    const companion_u5_ota_staging_backend_t *backend,
                                    uint32_t image_bytes) {
    if (staging == NULL)
        return false;
    *staging = (companion_u5_ota_staging_t){0};
    if (backend == NULL || backend->erase == NULL || backend->write == NULL ||
        backend->read == NULL || image_bytes == 0U ||
        image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES) {
        staging->faulted = true;
        return false;
    }
    staging->backend = *backend;
    staging->image_bytes = image_bytes;
    if (!staging->backend.erase(staging->backend.context, COMPANION_U5_OTA_SECONDARY_START,
                                COMPANION_U5_OTA_SECONDARY_BYTES)) {
        staging->faulted = true;
        return false;
    }
    staging->active = true;
    staging->ready = true;
    return true;
}

bool companion_u5_ota_staging_begin_deferred(companion_u5_ota_staging_t *staging,
                                             const companion_u5_ota_staging_backend_t *backend,
                                             uint32_t image_bytes) {
    if (staging == NULL) {
        return false;
    }
    *staging = (companion_u5_ota_staging_t){0};
    if (backend == NULL || backend->erase == NULL || backend->write == NULL ||
        backend->read == NULL || image_bytes == 0U ||
        image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES) {
        staging->faulted = true;
        return false;
    }
    staging->backend = *backend;
    staging->image_bytes = image_bytes;
    staging->erase_bytes = COMPANION_U5_OTA_SECONDARY_BYTES;
    staging->preparing = true;
    return true;
}

bool companion_u5_ota_staging_prepare_step(companion_u5_ota_staging_t *staging) {
    uint32_t bytes;
    if (staging == NULL || !staging->preparing || staging->faulted || staging->ready) {
        return false;
    }
    bytes = staging->erase_bytes - staging->erase_offset;
    if (bytes > COMPANION_U5_OTA_FLASH_PAGE_BYTES) {
        bytes = COMPANION_U5_OTA_FLASH_PAGE_BYTES;
    }
    if (bytes == 0U ||
        !staging->backend.erase(staging->backend.context,
                                COMPANION_U5_OTA_SECONDARY_START + staging->erase_offset, bytes)) {
        staging->faulted = true;
        staging->preparing = false;
        return false;
    }
    staging->erase_offset += bytes;
    if (staging->erase_offset == staging->erase_bytes) {
        staging->preparing = false;
        staging->ready = true;
        staging->active = true;
    }
    return true;
}

bool companion_u5_ota_staging_resume(companion_u5_ota_staging_t *staging,
                                     const companion_u5_ota_staging_backend_t *backend,
                                     uint32_t image_bytes, uint32_t committed_bytes) {
    if (staging == NULL) {
        return false;
    }
    *staging = (companion_u5_ota_staging_t){0};
    if (backend == NULL || backend->erase == NULL || backend->write == NULL ||
        backend->read == NULL || image_bytes == 0U ||
        image_bytes > COMPANION_U5_OTA_SECONDARY_BYTES || committed_bytes > image_bytes ||
        (committed_bytes != image_bytes &&
         committed_bytes % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U)) {
        staging->faulted = true;
        return false;
    }
    staging->backend = *backend;
    staging->image_bytes = image_bytes;
    staging->committed_bytes = committed_bytes;
    staging->erase_offset = COMPANION_U5_OTA_SECONDARY_BYTES;
    staging->erase_bytes = COMPANION_U5_OTA_SECONDARY_BYTES;
    staging->active = committed_bytes != image_bytes;
    staging->ready = true;
    staging->complete = committed_bytes == image_bytes;
    return true;
}

bool companion_u5_ota_staging_write(companion_u5_ota_staging_t *staging, uint32_t offset,
                                    const uint8_t *bytes, size_t length) {
    uint8_t expected[COMPANION_U5_OTA_FLASH_PROGRAM_BYTES];
    if (staging == NULL || bytes == NULL || !staging->active || !staging->ready ||
        staging->faulted || staging->complete || length == 0U ||
        length > COMPANION_U5_OTA_STAGING_MAX_WRITE_BYTES || offset != staging->committed_bytes ||
        offset > staging->image_bytes || length > staging->image_bytes - offset ||
        offset % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U ||
        (length != staging->image_bytes - offset &&
         length % COMPANION_U5_OTA_FLASH_PROGRAM_BYTES != 0U))
        return false;
    /* A reset can leave a prefix programmed before durable journal progress.
     * Compare complete hardware program units, including final-tail padding,
     * and never program a matching unit again (STM32U5 Flash has ECC).
     * A torn nonmatching unit needs recovery; it must not be patched in place. */
    for (size_t done = 0U; done < length; done += sizeof(expected)) {
        const uint32_t address = COMPANION_U5_OTA_SECONDARY_START + offset + (uint32_t)done;
        const size_t count = length - done < sizeof(expected) ? length - done : sizeof(expected);
        memset(expected, UINT8_MAX, sizeof(expected));
        memcpy(expected, bytes + done, count);
        if (!staging->backend.read(staging->backend.context, address, staging->verify,
                                   sizeof(expected))) {
            staging->active = false;
            staging->faulted = true;
            return false;
        }
        if (memcmp(staging->verify, expected, sizeof(expected)) == 0) {
            continue;
        }
        if (!erased(staging->verify, sizeof(expected)) ||
            !staging->backend.write(staging->backend.context, address, expected,
                                    sizeof(expected)) ||
            !staging->backend.read(staging->backend.context, address, staging->verify,
                                   sizeof(expected)) ||
            memcmp(staging->verify, expected, sizeof(expected)) != 0) {
            staging->active = false;
            staging->faulted = true;
            return false;
        }
    }
    staging->committed_bytes += (uint32_t)length;
    return true;
}

bool companion_u5_ota_staging_finish(companion_u5_ota_staging_t *staging) {
    if (staging == NULL || !staging->active || staging->faulted || staging->complete ||
        staging->committed_bytes != staging->image_bytes)
        return false;
    staging->active = false;
    staging->complete = true;
    return true;
}
