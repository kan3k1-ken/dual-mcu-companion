#include "face_recognition_target.h"

#include <new>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

#include "dl_image_jpeg.hpp"
#include "dl_recognition_database.hpp"
#include "esp_jpeg_dec.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "mbedtls/sha256.h"
extern "C" {
#include "face_model_deployment.h"
}
#include "human_face_detect.hpp"
#include "human_face_recognition.hpp"

static bool model_ready(dl::Model *model) {
    if (model == nullptr || model->get_inputs().empty() || model->get_outputs().empty()) {
        return false;
    }
    for (const auto &entry : model->get_inputs()) {
        if (entry.second == nullptr || entry.second->data == nullptr) {
            return false;
        }
    }
    for (const auto &entry : model->get_outputs()) {
        if (entry.second == nullptr || entry.second->data == nullptr) {
            return false;
        }
    }
    return true;
}

class CheckedDetector : public dl::detect::DetectImpl {
  public:
    CheckedDetector() {
        m_model = nullptr;
        m_image_preprocessor = nullptr;
        m_postprocessor = nullptr;
    }
    CheckedDetector(const CheckedDetector &) = delete;
    CheckedDetector &operator=(const CheckedDetector &) = delete;
    bool load(const char *path, bool landmarks = false) {
        m_model = new (std::nothrow) dl::Model(path, fbs::MODEL_LOCATION_IN_SDCARD);
        if (!model_ready(m_model)) {
            return false;
        }
        m_model->minimize();
        m_image_preprocessor =
            new (std::nothrow) dl::image::ImagePreprocessor(m_model, {0, 0, 0}, {1, 1, 1}, true);
        if (m_image_preprocessor == nullptr) {
            return false;
        }
        if (landmarks) {
            m_postprocessor = new (std::nothrow) dl::detect::MNPPostprocessor(
                m_model, m_image_preprocessor, human_face_detect::MNP::default_score_thr,
                human_face_detect::MNP::default_nms_thr, 10, {{1, 1, 0, 0, {{48, 48}}}});
        } else {
            m_postprocessor = new (std::nothrow) dl::detect::MSRPostprocessor(
                m_model, m_image_preprocessor, human_face_detect::MSR::default_score_thr,
                human_face_detect::MSR::default_nms_thr, 10,
                {{8, 8, 9, 9, {{16, 16}, {32, 32}}}, {16, 16, 9, 9, {{64, 64}, {128, 128}}}});
        }
        return m_postprocessor != nullptr;
    }
    std::list<dl::detect::result_t> refine(const dl::image::img_t &image,
                                           std::list<dl::detect::result_t> candidates) {
        m_postprocessor->clear_result();
        // Match the official MNP crop, retaining all candidates for multi-face rejection.
        for (auto &candidate : candidates) {
            const int cx = (candidate.box[0] + candidate.box[2]) >> 1;
            const int cy = (candidate.box[1] + candidate.box[3]) >> 1;
            const int side =
                std::max(candidate.box[2] - candidate.box[0], candidate.box[3] - candidate.box[1]);
            candidate.box = {cx - (side >> 1), cy - (side >> 1), cx - (side >> 1) + side,
                             cy - (side >> 1) + side};
            candidate.limit_box(image.width, image.height);
            m_image_preprocessor->preprocess(image, candidate.box);
            m_model->run();
            m_postprocessor->postprocess();
        }
        m_postprocessor->nms();
        return m_postprocessor->get_result(image.width, image.height);
    }
};

class CheckedFeature : public dl::feat::FeatImpl {
  public:
    CheckedFeature() {
        m_model = nullptr;
        m_image_preprocessor = nullptr;
        m_postprocessor = nullptr;
    }
    CheckedFeature(const CheckedFeature &) = delete;
    CheckedFeature &operator=(const CheckedFeature &) = delete;
    bool load(const char *path) {
        m_model = new (std::nothrow) dl::Model(path, fbs::MODEL_LOCATION_IN_SDCARD);
        if (!model_ready(m_model)) {
            return false;
        }
        m_model->minimize();
        m_image_preprocessor = new (std::nothrow) dl::image::FeatImagePreprocessor(
            m_model, {127.5, 127.5, 127.5}, {127.5, 127.5, 127.5}, true);
        if (m_image_preprocessor == nullptr) {
            return false;
        }
        m_postprocessor = new (std::nothrow) dl::feat::FeatPostprocessor(m_model);
        return m_postprocessor != nullptr;
    }
};

static bool verified_path(companion_s3_face_model_id_t id, char (&path)[128]) {
    companion_s3_face_model_descriptor_t descriptor = {};
    if (!companion_s3_face_model_deployment_descriptor(id, &descriptor)) {
        return false;
    }
    const int length = snprintf(path, sizeof(path), "/sdcard%s", descriptor.path);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(path)) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (file == nullptr) {
        return false;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts(&sha, 0) == 0;
    uint8_t buffer[512], digest[32];
    size_t total = 0, count;
    while (ok && (count = fread(buffer, 1, sizeof(buffer), file)) != 0) {
        if (count > descriptor.byte_count - total) {
            ok = false;
        } else {
            total += count;
            ok = mbedtls_sha256_update(&sha, buffer, count) == 0;
        }
    }
    const bool read_ok = ferror(file) == 0;
    const bool closed = fclose(file) == 0;
    ok = ok && read_ok && closed && total == descriptor.byte_count &&
         mbedtls_sha256_finish(&sha, digest) == 0 &&
         memcmp(digest, descriptor.sha256, sizeof(digest)) == 0;
    mbedtls_sha256_free(&sha);
    return ok;
}

static bool database_valid(const char *path, int feature_length, unsigned *records,
                           std::vector<uint16_t> *stored_ids = nullptr) {
    if (stored_ids != nullptr) {
        stored_ids->clear();
    }
    FILE *file = fopen(path, "rb");
    if (file == nullptr) {
        return false;
    }
    dl::recognition::database_meta meta = {};
    bool ok = fread(&meta, sizeof(meta), 1, file) == 1 && meta.feat_len > 0 &&
              meta.feat_len <= 1024 && meta.num_feats_total <= 64 &&
              meta.num_feats_valid <= meta.num_feats_total &&
              (feature_length == 0 || meta.feat_len == feature_length);
    unsigned valid = 0;
    for (unsigned i = 0; ok && i < meta.num_feats_total; ++i) {
        uint16_t id = 0;
        ok = fread(&id, sizeof(id), 1, file) == 1 && (id == 0 || id == i + 1);
        if (ok && id != 0 && stored_ids != nullptr) {
            stored_ids->push_back(id);
        }
        valid += id != 0;
        for (unsigned j = 0; ok && j < meta.feat_len; ++j) {
            float value;
            ok = fread(&value, sizeof(value), 1, file) == 1 && std::isfinite(value);
        }
    }
    ok = ok && valid == meta.num_feats_valid && fgetc(file) == EOF && ferror(file) == 0;
    const bool closed = fclose(file) == 0;
    *records = valid;
    return ok && closed;
}

static void reset_result(companion_s3_face_result_t *result, companion_s3_face_result_kind_t kind) {
    if (result != nullptr) {
        *result = {};
        result->kind = kind;
    }
}

static dl::image::img_t decode_face_jpeg(const uint8_t *jpeg, size_t bytes, bool keep_source_size) {
    if (jpeg == nullptr || bytes == 0 || bytes > 65536) {
        return {};
    }
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    jpeg_dec_handle_t decoder = nullptr;
    jpeg_dec_io_t io = {.inbuf = const_cast<uint8_t *>(jpeg), .inbuf_len = (int)bytes};
    jpeg_dec_header_info_t header = {};
    int output_bytes = 0;
    if (jpeg_dec_open(&config, &decoder) != JPEG_ERR_OK || decoder == nullptr ||
        jpeg_dec_parse_header(decoder, &io, &header) != JPEG_ERR_OK || header.width == 0 ||
        header.height == 0 || header.width > 640 || header.height > 480) {
        if (decoder != nullptr) {
            jpeg_dec_close(decoder);
        }
        return {};
    }
    uint16_t width = header.width, height = header.height;
    if (!keep_source_size && (width > 320 || height > 240)) {
        // Only scale the product's VGA profile; preserve smaller images and
        // never distort an arbitrary upload's aspect ratio for recognition.
        if (width != 640 || height != 480) {
            jpeg_dec_close(decoder);
            return {};
        }
        jpeg_dec_close(decoder);
        decoder = nullptr;
        config.scale = {.width = 320, .height = 240};
        io = {.inbuf = const_cast<uint8_t *>(jpeg), .inbuf_len = (int)bytes};
        if (jpeg_dec_open(&config, &decoder) != JPEG_ERR_OK || decoder == nullptr ||
            jpeg_dec_parse_header(decoder, &io, &header) != JPEG_ERR_OK) {
            if (decoder != nullptr) {
                jpeg_dec_close(decoder);
            }
            return {};
        }
        width = 320;
        height = 240;
    }
    const int expected_bytes = static_cast<int>(width) * height * 3;
    if (jpeg_dec_get_outbuf_len(decoder, &output_bytes) != JPEG_ERR_OK ||
        output_bytes != expected_bytes) {
        jpeg_dec_close(decoder);
        return {};
    }
    void *output = heap_caps_aligned_alloc(16, (size_t)output_bytes, MALLOC_CAP_SPIRAM);
    if (output == nullptr) {
        jpeg_dec_close(decoder);
        return {};
    }
    io.outbuf = static_cast<uint8_t *>(output);
    io.out_size = output_bytes;
    if (jpeg_dec_process(decoder, &io) != JPEG_ERR_OK) {
        heap_caps_free(output);
        jpeg_dec_close(decoder);
        return {};
    }
    jpeg_dec_close(decoder);
    return {.data = output,
            .width = width,
            .height = height,
            .pix_type = dl::image::DL_IMAGE_PIX_TYPE_RGB888};
}

static bool recover_database(const char *path) {
    char backup[112];
    const int length = snprintf(backup, sizeof(backup), "%s.backup", path);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(backup)) {
        return false;
    }
    struct stat info = {};
    if (stat(backup, &info) != 0) {
        return errno == ENOENT;
    }
    unsigned count = 0;
    if (stat(path, &info) == 0) {
        return database_valid(path, 0, &count) && remove(backup) == 0;
    }
    return errno == ENOENT && database_valid(backup, 0, &count) && rename(backup, path) == 0;
}

static companion_s3_face_result_kind_t publish_feature(const char *path,
                                                       const dl::TensorBase *feature,
                                                       bool first_only, uint16_t *template_id) {
    if (feature == nullptr || feature->data == nullptr || feature->dtype != dl::DATA_TYPE_FLOAT ||
        feature->size <= 0 || feature->size > 1024) {
        return COMPANION_S3_FACE_RESULT_MODEL_ERROR;
    }
    const auto *values = static_cast<const float *>(feature->data);
    double norm = 0;
    for (int i = 0; i < feature->size; ++i) {
        if (!std::isfinite(values[i])) {
            return COMPANION_S3_FACE_RESULT_MODEL_ERROR;
        }
        norm += static_cast<double>(values[i]) * values[i];
    }
    if (!std::isfinite(norm) || norm < 0.000001) {
        return COMPANION_S3_FACE_RESULT_MODEL_ERROR;
    }
    if (!recover_database(path)) {
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    struct stat info = {};
    errno = 0;
    const bool exists = stat(path, &info) == 0;
    if (!exists && errno != ENOENT) {
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    unsigned count = 0;
    if (exists && !database_valid(path, feature->size, &count)) {
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    // Do not let the vendor constructor recreate a corrupt/unreadable database.
    FILE *source = exists ? fopen(path, "rb") : nullptr;
    dl::recognition::database_meta meta = {};
    meta.feat_len = static_cast<uint16_t>(feature->size);
    if (exists && (source == nullptr || fread(&meta, sizeof(meta), 1, source) != 1)) {
        if (source != nullptr) {
            fclose(source);
        }
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    if ((first_only && meta.num_feats_total != 0) || meta.num_feats_total >= 64) {
        if (source != nullptr) {
            fclose(source);
        }
        return first_only ? COMPANION_S3_FACE_RESULT_ALREADY_ENROLLED
                          : COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    const uint16_t id = ++meta.num_feats_total;
    ++meta.num_feats_valid;
    char pending[112];
    const int length = snprintf(pending, sizeof(pending), "%s.pending", path);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(pending)) {
        if (source != nullptr) {
            fclose(source);
        }
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    FILE *output = fopen(pending, "wb");
    bool ok = output != nullptr;
    if (ok) {
        ok = fwrite(&meta, sizeof(meta), 1, output) == 1;
    }
    // ESP-DL's on-disk ABI is metadata + (uint16 ID, float vector) records.
    // Stage the complete replacement because enroll_feat updates the live header first.
    uint8_t chunk[512];
    size_t bytes = 0;
    while (ok && source != nullptr && (bytes = fread(chunk, 1, sizeof(chunk), source)) != 0) {
        ok = fwrite(chunk, 1, bytes, output) == bytes;
    }
    if (source != nullptr) {
        const bool read_ok = ferror(source) == 0;
        const bool close_ok = fclose(source) == 0;
        ok = ok && read_ok && close_ok;
    }
    if (ok) {
        ok = fwrite(&id, sizeof(id), 1, output) == 1 &&
             fwrite(values, sizeof(float), feature->size, output) ==
                 static_cast<size_t>(feature->size) &&
             fflush(output) == 0 && fsync(fileno(output)) == 0;
    }
    if (output != nullptr) {
        const bool closed = fclose(output) == 0;
        ok = ok && closed;
    }
    std::vector<uint16_t> ids;
    if (!ok || !database_valid(pending, feature->size, &count, &ids) ||
        count != meta.num_feats_valid || ids.empty() || ids.back() != id) {
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    // FatFs cannot rename onto an existing file. Retain the old database as a
    // validated backup until the next operation confirms the published database.
    char backup[112];
    snprintf(backup, sizeof(backup), "%s.backup", path);
    if (exists && rename(path, backup) != 0) {
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    if (rename(pending, path) != 0) {
        if (exists) {
            (void)rename(backup, path);
        }
        return COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    }
    *template_id = id;
    return COMPANION_S3_FACE_RESULT_ENROLLED;
}

static bool face_has_usable_geometry(const dl::detect::result_t &face) {
    if (face.keypoint.size() != 10U || face.box.size() < 4U) {
        return false;
    }
    const int width = face.box[2] - face.box[0];
    const int height = face.box[3] - face.box[1];
    return width >= static_cast<int>(COMPANION_S3_FACE_MIN_EDGE_PIXELS) &&
           height >= static_cast<int>(COMPANION_S3_FACE_MIN_EDGE_PIXELS);
}

bool companion_s3_face_recognition_target_init(companion_s3_face_recognition_target_t *target,
                                               const char *database_path) {
    if (target == nullptr || database_path == nullptr ||
        strcmp(database_path, "/sdcard/profiles/face.db") != 0) {
        return false;
    }

    companion_s3_face_recognition_target_deinit(target);
    strcpy(target->database_path, database_path);
    target->initialized = true;
    return true;
}

void companion_s3_face_recognition_target_deinit(companion_s3_face_recognition_target_t *target) {
    if (target == nullptr) {
        return;
    }
    *target = {};
}

static bool process_jpeg(companion_s3_face_recognition_target_t *target, const uint8_t *jpeg,
                         size_t jpeg_bytes, companion_s3_face_result_t *result, bool assess_only,
                         bool enroll_admin, bool enroll = false) {
    reset_result(result, COMPANION_S3_FACE_RESULT_UNAVAILABLE);
    if (target == nullptr || !target->initialized || jpeg == nullptr || jpeg_bytes == 0U ||
        result == nullptr) {
        return false;
    }

    const int64_t started_us = esp_timer_get_time();
    auto image = decode_face_jpeg(jpeg, jpeg_bytes, assess_only);
    if (image.data == nullptr) {
        result->kind = COMPANION_S3_FACE_RESULT_MODEL_ERROR;
        return false;
    }

    result->kind = COMPANION_S3_FACE_RESULT_MODEL_ERROR;
    char path[128];
    std::list<dl::detect::result_t> faces;
    bool detected = false;
    if (verified_path(COMPANION_S3_FACE_MODEL_LANDMARK_MSR, path)) {
        CheckedDetector detector;
        if (detector.load(path)) {
            faces = detector.run(image);
            detected = true;
        }
    }
    if (detected && !faces.empty()) {
        detected = false;
        if (verified_path(COMPANION_S3_FACE_MODEL_LANDMARK_MNP, path)) {
            CheckedDetector landmarks;
            if (landmarks.load(path, true)) {
                faces = landmarks.refine(image, faces);
                detected = true;
            }
        }
    }
    unsigned records = 0;
    struct stat db_stat = {};
    result->face_count = static_cast<uint16_t>(faces.size());
    auto &sample = result->capture_sample;
    sample.width = static_cast<uint16_t>(image.width);
    sample.height = static_cast<uint16_t>(image.height);
    sample.faces = result->face_count;
    if (detected && faces.size() == 1 && faces.front().box.size() >= 4) {
        const auto &face = faces.front();
        for (unsigned i = 0; i < 4; ++i) {
            sample.box[i] = static_cast<int16_t>(face.box[i]);
        }
        sample.landmarks = face.keypoint.size() == 10;
        if (sample.landmarks) {
            for (unsigned i = 0; i < 10; ++i) {
                sample.points[i] = static_cast<int16_t>(face.keypoint[i]);
            }
        }
        const int left = std::max(1, face.box[0]), top = std::max(1, face.box[1]);
        const int right = std::min(image.width - 1, face.box[2]);
        const int bottom = std::min(image.height - 1, face.box[3]);
        const auto *pixels = static_cast<const uint8_t *>(image.data);
        unsigned sum = 0, gradient = 0, count = 0;
        auto luma = [&](int x, int y) {
            const size_t p = (static_cast<size_t>(y) * image.width + x) * 3;
            return (77 * pixels[p] + 150 * pixels[p + 1] + 29 * pixels[p + 2]) >> 8;
        };
        for (int y = top; y < bottom; y += 4) {
            for (int x = left; x < right; x += 4) {
                const int value = luma(x, y);
                sum += value;
                gradient += std::abs(value - luma(x - 1, y)) + std::abs(value - luma(x, y - 1));
                ++count;
            }
        }
        if (count != 0) {
            sample.luminance = sum / count;
            sample.detail = gradient / (2 * count);
        }
    }
    if (!detected) {
        result->kind = COMPANION_S3_FACE_RESULT_MODEL_ERROR;
    } else if (faces.empty()) {
        result->kind = COMPANION_S3_FACE_RESULT_NO_FACE;
    } else if (faces.size() != 1U) {
        result->kind = COMPANION_S3_FACE_RESULT_MULTIPLE_FACES;
    } else if (!face_has_usable_geometry(faces.front())) {
        result->kind = COMPANION_S3_FACE_RESULT_LOW_QUALITY;
    } else if (assess_only) {
        result->kind = COMPANION_S3_FACE_RESULT_UNKNOWN;
    } else if (!recover_database(target->database_path)) {
        result->kind = COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
    } else if (enroll_admin || enroll) {
        if (companion_face_capture_quality(&sample) != COMPANION_FACE_CAPTURE_READY) {
            result->kind = COMPANION_S3_FACE_RESULT_LOW_QUALITY;
        } else {
            CheckedFeature feature_model;
            if (!verified_path(COMPANION_S3_FACE_MODEL_FEATURE, path) ||
                !feature_model.load(path)) {
                result->kind = COMPANION_S3_FACE_RESULT_MODEL_ERROR;
            } else {
                auto *feature = feature_model.run(image, faces.front().keypoint);
                result->kind = publish_feature(target->database_path, feature, enroll_admin,
                                               &result->profile_id);
            }
        }
    } else if (stat(target->database_path, &db_stat) != 0) {
        result->kind = COMPANION_S3_FACE_RESULT_NO_ENROLLMENTS;
    } else if (!database_valid(target->database_path, 0, &records)) {
        result->kind = COMPANION_S3_FACE_RESULT_MODEL_ERROR;
    } else if (records == 0) {
        result->kind = COMPANION_S3_FACE_RESULT_NO_ENROLLMENTS;
    } else {
        CheckedFeature feature_model;
        std::vector<uint16_t> stored_ids;
        if (verified_path(COMPANION_S3_FACE_MODEL_FEATURE, path) && feature_model.load(path) &&
            database_valid(target->database_path, feature_model.get_feat_len(), &records,
                           &stored_ids)) {
            dl::recognition::DataBase database(target->database_path, feature_model.get_feat_len());
            auto *feature = feature_model.run(image, faces.front().keypoint);
            auto matches = feature != nullptr && feature->data != nullptr &&
                                   database.get_num_feats() == static_cast<int>(records)
                               ? database.query_feat(feature, -2.0f, 2)
                               : std::vector<dl::recognition::result_t>{};
            if (matches.empty()) {
                result->kind = COMPANION_S3_FACE_RESULT_UNKNOWN;
            } else {
                result->similarity = matches.front().similarity;
                if (matches.size() > 1U) {
                    result->runner_up_similarity = matches[1].similarity;
                }
                result->kind =
                    !std::isfinite(result->similarity) ||
                            result->similarity < COMPANION_S3_FACE_MATCH_MIN_SIMILARITY ||
                            (matches.size() > 1U &&
                             (!std::isfinite(result->runner_up_similarity) ||
                              result->similarity - result->runner_up_similarity <
                                  COMPANION_S3_FACE_MATCH_MIN_MARGIN))
                        ? COMPANION_S3_FACE_RESULT_UNKNOWN
                        : COMPANION_S3_FACE_RESULT_RECOGNIZED;
                if (result->kind == COMPANION_S3_FACE_RESULT_RECOGNIZED) {
                    // ESP-DL query IDs are one-based positions in the active record list.
                    const unsigned position = matches.front().id;
                    if (position == 0 || position > stored_ids.size()) {
                        result->kind = COMPANION_S3_FACE_RESULT_MODEL_ERROR;
                    } else {
                        result->profile_id = stored_ids[position - 1];
                    }
                }
            }
        }
    }
    heap_caps_free(image.data);
    result->elapsed_ms = static_cast<uint32_t>((esp_timer_get_time() - started_us) / 1000);
    ESP_LOGI("s3_face", "result=%u faces=%u elapsed_ms=%lu psram_free=%u psram_largest=%u",
             static_cast<unsigned>(result->kind), result->face_count,
             static_cast<unsigned long>(result->elapsed_ms),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)));
    return result->kind != COMPANION_S3_FACE_RESULT_MODEL_ERROR &&
           result->kind != COMPANION_S3_FACE_RESULT_STORAGE_ERROR;
}

bool companion_s3_face_recognition_target_recognize_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result) {
    return process_jpeg(target, jpeg, jpeg_bytes, result, false, false);
}

bool companion_s3_face_recognition_target_enroll_admin_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result) {
    return process_jpeg(target, jpeg, jpeg_bytes, result, false, true);
}

bool companion_s3_face_recognition_target_enroll_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result) {
    return process_jpeg(target, jpeg, jpeg_bytes, result, false, false, true);
}

bool companion_s3_face_recognition_target_assess_jpeg(
    companion_s3_face_recognition_target_t *target, const uint8_t *jpeg, size_t jpeg_bytes,
    companion_s3_face_result_t *result) {
    return process_jpeg(target, jpeg, jpeg_bytes, result, true, false);
}
