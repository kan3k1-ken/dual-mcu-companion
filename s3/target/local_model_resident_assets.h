#ifndef COMPANION_S3_LOCAL_MODEL_RESIDENT_ASSETS_H
#define COMPANION_S3_LOCAL_MODEL_RESIDENT_ASSETS_H

#include "local_model_inference_target.h"
#include "local_model_target_backend.h"
#include "sd_storage_backend.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The pinned PLE/BTK1 decoder binds tensors in-place and therefore requires a
 * resident image.  This is an explicit target limit, not a claim that every
 * SD-card model can run on the board.  Larger or paged/streaming models stay
 * unavailable until a separate streaming executor is reviewed. */
#define COMPANION_S3_LOCAL_MODEL_RESIDENT_MAX_BYTES (4U * 1024U * 1024U)

typedef struct {
    companion_s3_sd_storage_backend_t *storage;
    companion_s3_local_model_target_backend_t *target_backend;
    uint8_t *model_image;
    size_t model_image_bytes;
    uint8_t *tokenizer_asset;
    size_t tokenizer_asset_bytes;
    bool initialized;
    bool loaded;
} companion_s3_local_model_resident_assets_t;

bool companion_s3_local_model_resident_assets_init(
    companion_s3_local_model_resident_assets_t *assets, companion_s3_sd_storage_backend_t *storage,
    companion_s3_local_model_target_backend_t *target_backend);

/* Callback consumed by companion_s3_local_model_inference_target_prepare().
 * The callback owns the buffers until reset and only reads committed files
 * after the target backend has completed independent manifest/hash/activation
 * checks. */
bool companion_s3_local_model_resident_assets_read(void *context, const uint8_t **model_image,
                                                   size_t *model_image_bytes,
                                                   const uint8_t **tokenizer_asset,
                                                   size_t *tokenizer_asset_bytes);

void companion_s3_local_model_resident_assets_reset(
    companion_s3_local_model_resident_assets_t *assets);

#endif
