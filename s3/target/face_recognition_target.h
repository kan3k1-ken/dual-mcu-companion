#ifndef COMPANION_S3_FACE_RECOGNITION_TARGET_H
#define COMPANION_S3_FACE_RECOGNITION_TARGET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "face_capture_gate.h"

#ifdef __cplusplus
extern "C" {
#endif

#define COMPANION_S3_FACE_MIN_EDGE_PIXELS 48U
#define COMPANION_S3_FACE_MATCH_MIN_SIMILARITY 0.78f
#define COMPANION_S3_FACE_MATCH_MIN_MARGIN 0.08f

typedef enum {
    COMPANION_S3_FACE_RESULT_UNAVAILABLE = 0,
    COMPANION_S3_FACE_RESULT_UNKNOWN,
    COMPANION_S3_FACE_RESULT_RECOGNIZED,
    COMPANION_S3_FACE_RESULT_NO_FACE,
    COMPANION_S3_FACE_RESULT_MULTIPLE_FACES,
    COMPANION_S3_FACE_RESULT_LOW_QUALITY,
    COMPANION_S3_FACE_RESULT_NO_ENROLLMENTS,
    COMPANION_S3_FACE_RESULT_MODEL_ERROR,
    COMPANION_S3_FACE_RESULT_ENROLLED,
    COMPANION_S3_FACE_RESULT_ALREADY_ENROLLED,
    COMPANION_S3_FACE_RESULT_STORAGE_ERROR
} companion_s3_face_result_kind_t;

typedef struct {
    companion_s3_face_result_kind_t kind;
    uint16_t profile_id;
    uint16_t face_count;
    uint32_t elapsed_ms;
    float similarity;
    float runner_up_similarity;
    companion_face_capture_sample_t capture_sample;
} companion_s3_face_result_t;

typedef struct {
    char database_path[97];
    bool initialized;
} companion_s3_face_recognition_target_t;

bool companion_s3_face_recognition_target_init(companion_s3_face_recognition_target_t *target,
                                               const char *database_path);
void companion_s3_face_recognition_target_deinit(companion_s3_face_recognition_target_t *target);
bool companion_s3_face_recognition_target_recognize_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result);
bool companion_s3_face_recognition_target_enroll_admin_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result);
/* Authenticated media owner must serialize enrollment and recognition. The
 * returned ID identifies a template, not a role or an authorization grant. */
bool companion_s3_face_recognition_target_enroll_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result);
bool companion_s3_face_recognition_target_assess_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result);

#ifdef __cplusplus
}
#endif

#endif
