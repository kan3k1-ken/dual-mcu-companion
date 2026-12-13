#include "local_model_resident_assets.h"

#include <stdlib.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#include "mbedtls/sha256.h"
#endif

static void *resident_alloc(size_t bytes) {
#if defined(ESP_PLATFORM)
    void *memory = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory == NULL) {
        memory = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
    }
    return memory;
#else
    return malloc(bytes);
#endif
}

static bool resident_hash_matches(const uint8_t *bytes, size_t byte_count,
                                  const uint8_t expected[COMPANION_S3_MODEL_SHA256_BYTES]) {
#if defined(ESP_PLATFORM)
    mbedtls_sha256_context sha;
    uint8_t digest[COMPANION_S3_MODEL_SHA256_BYTES];
    bool valid = false;

    if (bytes == NULL || byte_count == 0U || expected == NULL) {
        return false;
    }
    mbedtls_sha256_init(&sha);
    if (mbedtls_sha256_starts(&sha, 0) == 0 &&
        mbedtls_sha256_update(&sha, bytes, byte_count) == 0 &&
        mbedtls_sha256_finish(&sha, digest) == 0) {
        valid = memcmp(digest, expected, sizeof(digest)) == 0;
    }
    mbedtls_sha256_free(&sha);
    return valid;
#else
    /* The target adapter is ESP-IDF-only.  A non-target build must not turn
     * an unverified byte buffer into an apparently runnable model. */
    (void)bytes;
    (void)byte_count;
    (void)expected;
    return false;
#endif
}

static bool resident_manifest_valid(const companion_s3_local_model_resident_assets_t *assets) {
    const companion_s3_model_manifest_t *manifest;

    if (assets == NULL || !assets->initialized || assets->storage == NULL ||
        assets->target_backend == NULL || !assets->target_backend->initialized ||
        !assets->target_backend->staged || !assets->storage->mounted) {
        return false;
    }
    manifest = &assets->target_backend->manifest;
    return manifest->load_strategy == COMPANION_S3_MODEL_LOAD_RESIDENT &&
           strcmp(manifest->format, "ple-int4-btk1-v2") == 0 && manifest->flash_bytes > 0U &&
           manifest->flash_bytes <= COMPANION_S3_LOCAL_MODEL_RESIDENT_MAX_BYTES &&
           manifest->tokenizer_present;
}

bool companion_s3_local_model_resident_assets_init(
    companion_s3_local_model_resident_assets_t *assets, companion_s3_sd_storage_backend_t *storage,
    companion_s3_local_model_target_backend_t *target_backend) {
    if (assets == NULL || storage == NULL || target_backend == NULL) {
        return false;
    }
    *assets = (companion_s3_local_model_resident_assets_t){
        .storage = storage,
        .target_backend = target_backend,
        .initialized = true,
    };
    return true;
}

bool companion_s3_local_model_resident_assets_read(void *context, const uint8_t **model_image,
                                                   size_t *model_image_bytes,
                                                   const uint8_t **tokenizer_asset,
                                                   size_t *tokenizer_asset_bytes) {
    companion_s3_local_model_resident_assets_t *const assets = context;
    const companion_s3_model_manifest_t *manifest;
    size_t read_bytes = 0U;

    if (model_image != NULL) {
        *model_image = NULL;
    }
    if (model_image_bytes != NULL) {
        *model_image_bytes = 0U;
    }
    if (tokenizer_asset != NULL) {
        *tokenizer_asset = NULL;
    }
    if (tokenizer_asset_bytes != NULL) {
        *tokenizer_asset_bytes = 0U;
    }
    if (!resident_manifest_valid(assets) || model_image == NULL || model_image_bytes == NULL ||
        tokenizer_asset == NULL || tokenizer_asset_bytes == NULL) {
        return false;
    }
    manifest = &assets->target_backend->manifest;
    companion_s3_local_model_resident_assets_reset(assets);
    assets->model_image = resident_alloc(manifest->flash_bytes);
    assets->tokenizer_asset = resident_alloc(COMPANION_S3_MODEL_MAX_TOKENIZER_BYTES);
    if (assets->model_image == NULL || assets->tokenizer_asset == NULL ||
        !companion_s3_sd_storage_backend_read_committed(
            assets->storage, manifest->artifact_path, strlen(manifest->artifact_path) + 1U,
            assets->model_image, manifest->flash_bytes, &read_bytes) ||
        read_bytes != manifest->flash_bytes) {
        companion_s3_local_model_resident_assets_reset(assets);
        return false;
    }
    read_bytes = 0U;
    if (!companion_s3_sd_storage_backend_read_committed(
            assets->storage, manifest->tokenizer_path, strlen(manifest->tokenizer_path) + 1U,
            assets->tokenizer_asset, COMPANION_S3_MODEL_MAX_TOKENIZER_BYTES, &read_bytes) ||
        read_bytes == 0U || read_bytes > COMPANION_S3_MODEL_MAX_TOKENIZER_BYTES) {
        companion_s3_local_model_resident_assets_reset(assets);
        return false;
    }
    /* The activation evidence was collected before these reads. Re-hash the
     * exact buffers that will be handed to llm_load/bpe_tokenizer_load so a
     * writable card cannot swap an artifact after activation or expose a
     * torn read as trusted inference input. */
    if (!resident_hash_matches(assets->model_image, manifest->flash_bytes,
                               manifest->artifact_sha256) ||
        !resident_hash_matches(assets->tokenizer_asset, read_bytes, manifest->tokenizer_sha256)) {
        companion_s3_local_model_resident_assets_reset(assets);
        return false;
    }
    assets->model_image_bytes = manifest->flash_bytes;
    assets->tokenizer_asset_bytes = read_bytes;
    assets->loaded = true;
    *model_image = assets->model_image;
    *model_image_bytes = assets->model_image_bytes;
    *tokenizer_asset = assets->tokenizer_asset;
    *tokenizer_asset_bytes = assets->tokenizer_asset_bytes;
    return true;
}

void companion_s3_local_model_resident_assets_reset(
    companion_s3_local_model_resident_assets_t *assets) {
    if (assets == NULL) {
        return;
    }
    free(assets->model_image);
    free(assets->tokenizer_asset);
    assets->model_image = NULL;
    assets->tokenizer_asset = NULL;
    assets->model_image_bytes = 0U;
    assets->tokenizer_asset_bytes = 0U;
    assets->loaded = false;
}
