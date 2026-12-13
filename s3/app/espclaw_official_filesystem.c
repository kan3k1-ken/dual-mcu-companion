#include "espclaw_official_filesystem.h"

#include <stddef.h>

static const char *const k_system_path = "/system";
static const char *const k_system_partition = "system";
static const char *const k_data_path = "/fatfs";
static const char *const k_data_partition = "storage";
static const char *const k_ramfs_path = "/ramfs";
static const size_t k_ramfs_max_files = 8U;
static const size_t k_ramfs_max_bytes = 512U * 1024U;

bool companion_s3_espclaw_official_filesystem_start(
    const companion_s3_espclaw_filesystem_backend_t *backend) {
    if (backend == NULL || backend->mount_system_read_only == NULL ||
        backend->mount_data_writable == NULL || backend->mount_ramfs == NULL ||
        backend->recover_data == NULL || backend->publish_root == NULL) {
        return false;
    }
    if (!backend->mount_system_read_only(backend->context, k_system_path, k_system_partition) ||
        !backend->mount_data_writable(backend->context, k_data_path, k_data_partition)) {
        return false;
    }
    if (!backend->mount_ramfs(backend->context, k_ramfs_path, k_ramfs_max_files,
                              k_ramfs_max_bytes)) {
        return false;
    }
    (void)backend->recover_data(backend->context, "/system/.recovery", k_data_path);
    return backend->publish_root(backend->context, COMPANION_S3_ESPCLAW_PATH_DATA, k_data_path) &&
           backend->publish_root(backend->context, COMPANION_S3_ESPCLAW_PATH_SYSTEM, k_system_path);
}
