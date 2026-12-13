#ifndef COMPANION_S3_CAMERA_TARGET_BACKEND_H
#define COMPANION_S3_CAMERA_TARGET_BACKEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>

typedef enum {
    COMPANION_S3_CAMERA_TARGET_UNBOUND = 0,
    COMPANION_S3_CAMERA_TARGET_READY,
    COMPANION_S3_CAMERA_TARGET_ACTIVE,
    COMPANION_S3_CAMERA_TARGET_FAULT
} companion_s3_camera_target_state_t;

typedef bool (*companion_s3_camera_init_fn)(void *context);
typedef bool (*companion_s3_camera_capture_fn)(void *context, void *buffer, size_t capacity,
                                               size_t *length);
typedef bool (*companion_s3_camera_void_fn)(void *context);

typedef struct {
    companion_s3_camera_init_fn init;
    companion_s3_camera_capture_fn capture;
    companion_s3_camera_void_fn stop;
    companion_s3_camera_void_fn deinit;
} companion_s3_camera_target_ops_t;

typedef struct {
    companion_s3_camera_target_state_t state;
    const companion_s3_camera_target_ops_t *ops;
    void *context;
    size_t frame_capacity;
    atomic_uint_least32_t capture_health_event;
    uint32_t (*read_health_time)(void);
} companion_s3_camera_target_backend_t;

bool companion_s3_camera_target_bind(companion_s3_camera_target_backend_t *backend,
                                     const companion_s3_camera_target_ops_t *ops, void *context,
                                     size_t frame_capacity, bool physical_binding_released);
bool companion_s3_camera_target_start(companion_s3_camera_target_backend_t *backend);
bool companion_s3_camera_target_capture(companion_s3_camera_target_backend_t *backend, void *buffer,
                                        size_t capacity, size_t *length);
bool companion_s3_camera_target_stop(companion_s3_camera_target_backend_t *backend);
bool companion_s3_camera_target_deinit(companion_s3_camera_target_backend_t *backend);

#endif
