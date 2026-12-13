#include "ota_target_backend.h"

#include "cota_successor_binding.h"
#include "esp_app_format.h"
#include "sdkconfig.h"
#include <string.h>

#if defined(CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK) || defined(CONFIG_APP_ANTI_ROLLBACK)
#error "Joint OTA V1 uses protected journal counters, never irreversible efuse anti-rollback"
#endif

static companion_s3_ota_target_result_t reject(companion_s3_ota_target_reason_t reason) {
    return (companion_s3_ota_target_result_t){.reason = reason};
}

static companion_s3_ota_target_result_t accept(void) {
    return (companion_s3_ota_target_result_t){.accepted = true};
}

static bool bound(const companion_s3_ota_target_backend_t *b) {
    return b != NULL && b->initialized && b->gate != NULL && b->facts.physical_binding_released &&
           b->facts.secure_boot_facts_verified && b->facts.flash_encryption_facts_verified;
}

static bool refresh_facts(companion_s3_ota_target_backend_t *b) {
    companion_s3_ota_target_facts_t facts;
    if (b == NULL || !b->initialized || b->read_facts == NULL ||
        !b->read_facts(b->context, &facts)) {
        return false;
    }
    b->facts = facts;
    return true;
}

static bool phase(const companion_joint_ota_t *o, companion_joint_ota_stage_t stage,
                  uint32_t transaction_id, const uint8_t hash[32]) {
    return o != NULL && o->initialized && !o->faulted && o->record.stage == stage &&
           o->record.transaction_id == transaction_id &&
           memcmp(o->record.manifest_sha256, hash, 32U) == 0;
}

static companion_s3_ota_target_result_t fail(companion_s3_ota_target_backend_t *b,
                                             companion_s3_ota_target_reason_t reason) {
    companion_cota_package_verifier_abort(&b->verifier);
    if (b->hashing) {
        mbedtls_sha256_free(&b->readback_hash);
        b->hashing = false;
    }
    b->state = COMPANION_S3_OTA_TARGET_FAULT;
    if (b->active && esp_ota_abort(b->handle) == ESP_OK) {
        b->active = false;
    }
    return reject(reason);
}

static companion_s3_ota_target_result_t gate_result(companion_s3_ota_target_gate_t gate) {
    companion_s3_ota_target_reason_t reason = COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED;
    if (gate == COMPANION_S3_OTA_GATE_ALLOWED) {
        reason = COMPANION_S3_OTA_TARGET_OK;
    } else if (gate == COMPANION_S3_OTA_GATE_WAIT_PEER ||
               gate == COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION ||
               gate == COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER) {
        reason = COMPANION_S3_OTA_TARGET_WAIT_GATE;
    }
    return (companion_s3_ota_target_result_t){
        .accepted = gate == COMPANION_S3_OTA_GATE_ALLOWED,
        .reason = reason,
        .gate_reason = gate,
    };
}

static companion_s3_ota_target_result_t stage_gate(companion_s3_ota_target_backend_t *b) {
    companion_s3_ota_target_result_t result = gate_result(b->gate(b->context, false));
    /* Before SDK begin, an unhealthy sample can pause without a Flash side effect.
     * Resume still requires the original grant and another passing gate. */
    if (result.gate_reason == COMPANION_S3_OTA_GATE_PEER_UNSAFE && !b->active &&
        (b->state == COMPANION_S3_OTA_TARGET_VERIFYING ||
         b->state == COMPANION_S3_OTA_TARGET_BEGINNING)) {
        result.reason = COMPANION_S3_OTA_TARGET_WAIT_GATE;
    }
    if (result.reason == COMPANION_S3_OTA_TARGET_ADMISSION_REJECTED) {
        (void)fail(b, result.reason);
    }
    return result;
}

static bool descriptor(const esp_app_desc_t *desc, const char *version) {
    return desc->magic_word == ESP_APP_DESC_MAGIC_WORD &&
           memchr(desc->version, 0, sizeof(desc->version)) != NULL &&
           strcmp(desc->version, version) == 0 && strstr(desc->version, "-dirty") == NULL;
}

static bool current_image(const companion_cota_image_t *image, uint32_t floor) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_app_desc_t desc;
    return running != NULL && esp_ota_get_partition_description(running, &desc) == ESP_OK &&
           descriptor(&desc, image->from_version) && desc.secure_version <= floor &&
           desc.secure_version < image->security_counter;
}

static bool source_metadata(companion_cota_read_fn read, void *context,
                            const companion_cota_image_t *image) {
    esp_image_header_t header;
    esp_image_segment_header_t segment;
    esp_app_desc_t desc;
    const uint32_t prefix = sizeof(header) + sizeof(segment);
    return image->bytes >= prefix + sizeof(desc) &&
           read(context, image->offset, (uint8_t *)&header, sizeof(header)) &&
           read(context, image->offset + sizeof(header), (uint8_t *)&segment, sizeof(segment)) &&
           header.magic == ESP_IMAGE_HEADER_MAGIC && header.chip_id == ESP_CHIP_ID_ESP32S3 &&
           header.segment_count > 0U && header.segment_count <= ESP_IMAGE_MAX_SEGMENTS &&
           header.hash_appended == 1U && segment.data_len >= sizeof(desc) &&
           segment.data_len <= image->bytes - prefix &&
           read(context, image->offset + prefix, (uint8_t *)&desc, sizeof(desc)) &&
           descriptor(&desc, image->to_version) && desc.secure_version == image->security_counter;
}

static bool inactive(const esp_partition_t *partition, uint32_t bytes) {
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    return partition != NULL && running != NULL && boot != NULL &&
           partition->type == ESP_PARTITION_TYPE_APP &&
           partition->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
           partition->subtype <= ESP_PARTITION_SUBTYPE_APP_OTA_15 &&
           partition->address != running->address && boot->address == running->address &&
           bytes <= partition->size;
}

static bool read_partition(void *context, uint32_t offset, uint8_t *out, size_t bytes) {
    const companion_s3_ota_target_backend_t *b = context;
    return offset <= b->image.bytes && bytes <= b->image.bytes - offset &&
           esp_partition_read(b->partition, offset, out, bytes) == ESP_OK;
}

static bool readback(companion_s3_ota_target_backend_t *b) {
    uint8_t digest[32];
    esp_app_desc_t desc;
    return companion_cota_hash_region(read_partition, b, b->image.bytes, 0, b->image.bytes,
                                      digest) &&
           memcmp(digest, b->image.sha256, sizeof(digest)) == 0 &&
           esp_ota_get_partition_description(b->partition, &desc) == ESP_OK &&
           descriptor(&desc, b->image.to_version) &&
           desc.secure_version == b->image.security_counter;
}

bool companion_s3_ota_target_backend_init(companion_s3_ota_target_backend_t *b,
                                          const companion_s3_ota_target_facts_t *facts,
                                          companion_s3_ota_target_gate_fn gate,
                                          companion_s3_ota_target_facts_fn read_facts,
                                          void *context) {
    if (b == NULL || b->initialized || facts == NULL || gate == NULL || read_facts == NULL) {
        return false;
    }
    *b = (companion_s3_ota_target_backend_t){.facts = *facts,
                                             .gate = gate,
                                             .read_facts = read_facts,
                                             .context = context,
                                             .initialized = true};
    return true;
}

bool companion_s3_ota_target_stage_in_progress(const companion_s3_ota_target_backend_t *b) {
    return b != NULL && b->initialized && b->state >= COMPANION_S3_OTA_TARGET_VERIFYING &&
           b->state <= COMPANION_S3_OTA_TARGET_READING_BACK;
}

static companion_s3_ota_target_result_t
stage_begin(companion_s3_ota_target_backend_t *b, const companion_joint_ota_t *coordinator,
            companion_cota_read_fn read, void *read_context, uint32_t package_bytes,
            const uint8_t package_sha256[32], const companion_cota_policy_t *policy,
            const companion_cota_successor_anchor_t *anchor,
            companion_cota_workspace_t *workspace) {
    if (b == NULL || !b->initialized || b->state != COMPANION_S3_OTA_TARGET_IDLE || b->active ||
        coordinator == NULL || policy == NULL || workspace == NULL || read == NULL) {
        return reject(COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    }
    if (anchor != NULL && (!coordinator->initialized || coordinator->faulted ||
                           coordinator->record.stage != COMPANION_JOINT_OTA_WAIT_POWER ||
                           coordinator->record.transaction_id != anchor->transaction)) {
        return reject(COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    }
    if (!refresh_facts(b) || !bound(b)) {
        return reject(COMPANION_S3_OTA_TARGET_NOT_BOUND);
    }
    const companion_s3_ota_target_result_t gate = gate_result(b->gate(b->context, false));
    if (!gate.accepted) {
        return gate;
    }
    const companion_cota_result_t checked =
        anchor == NULL
            ? companion_cota_package_verifier_begin(&b->verifier, read, read_context, package_bytes,
                                                    NULL, policy, workspace)
            : companion_cota_successor_package_verifier_begin(&b->verifier, read, read_context,
                                                              package_bytes, package_sha256, policy,
                                                              anchor, workspace);
    if (checked != COMPANION_COTA_OK) {
        return (companion_s3_ota_target_result_t){
            .reason = COMPANION_S3_OTA_TARGET_PACKAGE_REJECTED, .package_reason = checked};
    }
    const uint32_t transaction_id = coordinator->record.transaction_id;
    if (transaction_id == 0U || !phase(coordinator, COMPANION_JOINT_OTA_WAIT_POWER, transaction_id,
                                       b->verifier.candidate.manifest_sha256)) {
        companion_cota_package_verifier_abort(&b->verifier);
        return reject(COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    }
    b->transaction_id = transaction_id;
    memcpy(b->manifest_sha256, b->verifier.candidate.manifest_sha256, sizeof(b->manifest_sha256));
    b->source_floor = policy->rollback_floor[1];
    b->read = read;
    b->read_context = read_context;
    b->workspace = workspace;
    b->offset = 0U;
    b->state = COMPANION_S3_OTA_TARGET_VERIFYING;
    return accept();
}

companion_s3_ota_target_result_t companion_s3_ota_target_stage_begin(
    companion_s3_ota_target_backend_t *b, const companion_joint_ota_t *coordinator,
    companion_cota_read_fn read, void *read_context, uint32_t package_bytes,
    const companion_cota_policy_t *policy, companion_cota_workspace_t *workspace) {
    return stage_begin(b, coordinator, read, read_context, package_bytes, NULL, policy, NULL,
                       workspace);
}

companion_s3_ota_target_result_t companion_s3_ota_target_stage_begin_successor(
    companion_s3_ota_target_backend_t *b, const companion_joint_ota_t *coordinator,
    companion_cota_read_fn read, void *read_context, uint32_t package_bytes,
    const uint8_t package_sha256[32], const companion_cota_policy_t *policy,
    const companion_cota_successor_anchor_t *anchor, companion_cota_workspace_t *workspace) {
    if (anchor == NULL || package_sha256 == NULL ||
        !companion_cota_successor_nonzero(package_sha256, 32U)) {
        return reject(COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    }
    return stage_begin(b, coordinator, read, read_context, package_bytes, package_sha256, policy,
                       anchor, workspace);
}

companion_s3_ota_target_result_t
companion_s3_ota_target_stage_step(companion_s3_ota_target_backend_t *b,
                                   const companion_joint_ota_t *coordinator) {
    if (!companion_s3_ota_target_stage_in_progress(b) || b->workspace == NULL || b->read == NULL) {
        return reject(COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    }
    if (!phase(coordinator, COMPANION_JOINT_OTA_WAIT_POWER, b->transaction_id,
               b->manifest_sha256)) {
        return fail(b, COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    }
    if (!refresh_facts(b) || !bound(b)) {
        return fail(b, COMPANION_S3_OTA_TARGET_NOT_BOUND);
    }
    companion_s3_ota_target_result_t gate = stage_gate(b);
    if (!gate.accepted) {
        return gate;
    }
    if (b->state == COMPANION_S3_OTA_TARGET_VERIFYING) {
        companion_cota_manifest_t manifest;
        bool complete = false;
        const companion_cota_result_t checked =
            companion_cota_package_verifier_step(&b->verifier, &complete, &manifest);
        if (checked != COMPANION_COTA_OK) {
            companion_s3_ota_target_result_t result =
                fail(b, COMPANION_S3_OTA_TARGET_PACKAGE_REJECTED);
            result.package_reason = checked;
            return result;
        }
        if (complete) {
            if (memcmp(manifest.manifest_sha256, b->manifest_sha256, 32U) != 0) {
                return fail(b, COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
            }
            b->image = manifest.images[1];
            b->state = COMPANION_S3_OTA_TARGET_BEGINNING;
        }
        return accept();
    }
    if (b->state == COMPANION_S3_OTA_TARGET_BEGINNING) {
        if (!source_metadata(b->read, b->read_context, &b->image) ||
            !current_image(&b->image, b->source_floor)) {
            return fail(b, COMPANION_S3_OTA_TARGET_IMAGE_REJECTED);
        }
        b->partition = esp_ota_get_next_update_partition(NULL);
        if (!inactive(b->partition, b->image.bytes)) {
            return fail(b, COMPANION_S3_OTA_TARGET_PARTITION_REJECTED);
        }
        gate = stage_gate(b);
        if (!gate.accepted) {
            return gate;
        }
        if (esp_ota_begin(b->partition, OTA_WITH_SEQUENTIAL_WRITES, &b->handle) != ESP_OK) {
            return fail(b, COMPANION_S3_OTA_TARGET_BEGIN_FAILED);
        }
        b->active = true;
        b->state = COMPANION_S3_OTA_TARGET_WRITING;
        return accept();
    }
    uint8_t *const chunk = b->workspace->payload;
    const uint32_t remaining = b->image.bytes - b->offset;
    const size_t bytes =
        remaining < COMPANION_COTA_VERIFY_STEP_BYTES ? remaining : COMPANION_COTA_VERIFY_STEP_BYTES;
    if (b->state == COMPANION_S3_OTA_TARGET_WRITING) {
        if (!b->read(b->read_context, b->image.offset + b->offset, chunk, bytes)) {
            return fail(b, COMPANION_S3_OTA_TARGET_SOURCE_READ_FAILED);
        }
        gate = stage_gate(b);
        if (!gate.accepted) {
            return gate;
        }
        if (esp_ota_write(b->handle, chunk, bytes) != ESP_OK) {
            return fail(b, COMPANION_S3_OTA_TARGET_WRITE_FAILED);
        }
        b->offset += (uint32_t)bytes;
        if (b->offset == b->image.bytes) {
            b->state = COMPANION_S3_OTA_TARGET_FINISHING;
        }
        return accept();
    }
    if (b->state == COMPANION_S3_OTA_TARGET_FINISHING) {
        const esp_err_t ended = esp_ota_end(b->handle);
        b->active = false; // ESP-IDF consumes the handle even if image validation fails.
        if (ended != ESP_OK) {
            return fail(b, COMPANION_S3_OTA_TARGET_FINISH_FAILED);
        }
        mbedtls_sha256_init(&b->readback_hash);
        b->hashing = true;
        if (mbedtls_sha256_starts(&b->readback_hash, 0) != 0) {
            return fail(b, COMPANION_S3_OTA_TARGET_READBACK_FAILED);
        }
        b->offset = 0U;
        b->state = COMPANION_S3_OTA_TARGET_READING_BACK;
        return accept();
    }
    if (!read_partition(b, b->offset, chunk, bytes)) {
        return fail(b, COMPANION_S3_OTA_TARGET_READBACK_FAILED);
    }
    const bool last_chunk = bytes == remaining;
    if (last_chunk) {
        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(b->partition, &desc) != ESP_OK ||
            !descriptor(&desc, b->image.to_version) ||
            desc.secure_version != b->image.security_counter) {
            return fail(b, COMPANION_S3_OTA_TARGET_READBACK_FAILED);
        }
        /* A pause here must leave this chunk unhashed so it can be read again. */
        gate = stage_gate(b);
        if (!gate.accepted) {
            return gate;
        }
    }
    if (mbedtls_sha256_update(&b->readback_hash, chunk, bytes) != 0) {
        return fail(b, COMPANION_S3_OTA_TARGET_READBACK_FAILED);
    }
    b->offset += (uint32_t)bytes;
    if (last_chunk) {
        uint8_t digest[32];
        if (mbedtls_sha256_finish(&b->readback_hash, digest) != 0 ||
            memcmp(digest, b->image.sha256, sizeof(digest)) != 0) {
            return fail(b, COMPANION_S3_OTA_TARGET_READBACK_FAILED);
        }
        mbedtls_sha256_free(&b->readback_hash);
        b->hashing = false;
        b->state = COMPANION_S3_OTA_TARGET_READY;
    }
    return accept();
}

companion_s3_ota_target_result_t
companion_s3_ota_target_activate(companion_s3_ota_target_backend_t *b,
                                 const companion_joint_ota_t *coordinator) {
    if (b == NULL || b->state != COMPANION_S3_OTA_TARGET_READY || b->active) {
        return reject(COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    }
    if (!refresh_facts(b) || !bound(b)) {
        return reject(COMPANION_S3_OTA_TARGET_NOT_BOUND);
    }
    if (!phase(coordinator, COMPANION_JOINT_OTA_S3_TRIAL, b->transaction_id, b->manifest_sha256)) {
        return reject(COMPANION_S3_OTA_TARGET_TRANSACTION_REJECTED);
    }
    if (!inactive(b->partition, b->image.bytes) || !readback(b)) {
        return fail(b, COMPANION_S3_OTA_TARGET_READBACK_FAILED);
    }
    const companion_s3_ota_target_result_t gate = gate_result(b->gate(b->context, true));
    if (!gate.accepted) {
        return gate;
    }
    if (esp_ota_set_boot_partition(b->partition) != ESP_OK) {
        return fail(b, COMPANION_S3_OTA_TARGET_BOOT_PARTITION_FAILED);
    }
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (boot == NULL || boot->address != b->partition->address) {
        return fail(b, COMPANION_S3_OTA_TARGET_BOOT_PARTITION_FAILED);
    }
    b->state = COMPANION_S3_OTA_TARGET_ACTIVATED;
    return accept();
}

companion_s3_ota_target_result_t
companion_s3_ota_target_abort(companion_s3_ota_target_backend_t *b) {
    if (b == NULL || !b->initialized || b->state == COMPANION_S3_OTA_TARGET_ACTIVATED) {
        return reject(COMPANION_S3_OTA_TARGET_INVALID_INPUT);
    }
    if (b->active && esp_ota_abort(b->handle) != ESP_OK) {
        b->state = COMPANION_S3_OTA_TARGET_FAULT;
        return reject(COMPANION_S3_OTA_TARGET_ABORT_FAILED);
    }
    b->active = false;
    companion_cota_package_verifier_abort(&b->verifier);
    if (b->hashing) {
        mbedtls_sha256_free(&b->readback_hash);
        b->hashing = false;
    }
    b->read = NULL;
    b->workspace = NULL;
    b->partition = NULL;
    if (b->state != COMPANION_S3_OTA_TARGET_FAULT) {
        b->state = COMPANION_S3_OTA_TARGET_IDLE;
    }
    return accept();
}
