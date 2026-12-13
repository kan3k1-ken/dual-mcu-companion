#ifndef COMPANION_S3_ESPCLAW_OFFICIAL_FILESYSTEM_H
#define COMPANION_S3_ESPCLAW_OFFICIAL_FILESYSTEM_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    COMPANION_S3_ESPCLAW_PATH_DATA = 0,
    COMPANION_S3_ESPCLAW_PATH_SYSTEM,
} companion_s3_espclaw_path_root_t;

typedef bool (*companion_s3_espclaw_mount_fn)(void *context, const char *path,
                                               const char *partition_label);
typedef bool (*companion_s3_espclaw_mount_ramfs_fn)(void *context, const char *path,
                                                     size_t max_files,
                                                     size_t max_bytes);
typedef bool (*companion_s3_espclaw_publish_root_fn)(void *context,
                                                      companion_s3_espclaw_path_root_t root,
                                                      const char *path);

typedef struct {
    void *context;
    companion_s3_espclaw_mount_fn mount_system_read_only;
    companion_s3_espclaw_mount_fn mount_data_writable;
    companion_s3_espclaw_mount_ramfs_fn mount_ramfs;
    companion_s3_espclaw_mount_fn recover_data;
    companion_s3_espclaw_publish_root_fn publish_root;
} companion_s3_espclaw_filesystem_backend_t;

bool companion_s3_espclaw_official_filesystem_start(
    const companion_s3_espclaw_filesystem_backend_t *backend);

#endif
