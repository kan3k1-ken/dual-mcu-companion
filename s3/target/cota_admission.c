#include "cota_admission.h"
#include "sdkconfig.h"
#include <string.h>

static const char *const keys[2] = {"binding0", "binding1"};

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(value >> (8U * i));
}
static uint32_t crc32(const uint8_t *p, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}
static bool nonzero(const uint8_t *p, size_t bytes) {
    uint8_t value = 0;
    for (size_t i = 0; i < bytes; ++i)
        value |= p[i];
    return value != 0;
}
static bool text_valid(const char *p, size_t bytes) {
    bool ended = false;
    if (p[0] == 0)
        return false;
    for (size_t i = 0; i < bytes; ++i) {
        if (p[i] == 0)
            ended = true;
        else if (ended || (unsigned char)p[i] < 33U || (unsigned char)p[i] > 126U)
            return false;
    }
    return ended;
}
static bool valid(const companion_cota_admission_record_t *r) {
    if (r->phase != COMPANION_COTA_ADMISSION_BOUND &&
        r->phase != COMPANION_COTA_ADMISSION_RETIRED &&
        r->phase != COMPANION_COTA_ADMISSION_ABANDONED)
        return false;
    if (!r->transaction_id || !nonzero(r->package.sha256, 32) ||
        !nonzero(r->manifest.manifest_sha256, 32) || !nonzero(r->policy_sha256, 32) ||
        !text_valid(r->environment, 12) || !text_valid(r->channel, 12) ||
        !text_valid(r->manifest.release_id, 65) ||
        (strcmp(r->environment, "development") && strcmp(r->environment, "release")) ||
        (strcmp(r->channel, "development") && strcmp(r->channel, "beta") &&
         strcmp(r->channel, "stable")))
        return false;
    uint32_t offset = 8192U;
    for (unsigned i = 0; i < 2; ++i) {
        const companion_cota_image_t *image = &r->manifest.images[i];
        const uint32_t maximum = i == 0 ? 832U * 1024U : 5U * 1024U * 1024U;
        if (!text_valid(image->hardware, 65) || !text_valid(image->from_version, 65) ||
            !text_valid(image->to_version, 65) || !strcmp(image->from_version, image->to_version) ||
            !nonzero(image->sha256, 32) || !nonzero(r->source_sha256[i], 32) ||
            !memcmp(image->sha256, r->source_sha256[i], 32) ||
            r->source_counter[i] > r->rollback_floor[i] ||
            image->security_counter <= r->rollback_floor[i] || image->offset != offset ||
            !image->bytes || image->bytes > maximum)
            return false;
        offset += image->bytes;
        if (i == 0)
            offset = (offset + 511U) & ~511U;
    }
    return offset == r->package.bytes;
}

/* Explicit wire encoding keeps padding, host ABI and endianness out of NVS. */
static void encode(const companion_cota_admission_record_t *r, uint8_t *raw) {
    memset(raw, 0, COMPANION_COTA_ADMISSION_RECORD_BYTES);
    memcpy(raw, "CAB1", 4);
    put32(raw + 4, r->generation);
    raw[8] = (uint8_t)r->phase;
    put32(raw + 12, r->transaction_id);
    put32(raw + 16, r->package.bytes);
    put32(raw + 20, r->policy_epoch);
    memcpy(raw + 24, r->package.sha256, 32);
    memcpy(raw + 56, r->manifest.manifest_sha256, 32);
    memcpy(raw + 88, r->policy_sha256, 32);
    memcpy(raw + 120, r->environment, 12);
    memcpy(raw + 132, r->channel, 12);
    memcpy(raw + 144, r->manifest.release_id, 65);
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t *p = raw + 209U + 279U * i;
        const companion_cota_image_t *image = &r->manifest.images[i];
        memcpy(p, image->hardware, 65);
        memcpy(p + 65, image->from_version, 65);
        memcpy(p + 130, image->to_version, 65);
        memcpy(p + 195, r->source_sha256[i], 32);
        memcpy(p + 227, image->sha256, 32);
        put32(p + 259, r->source_counter[i]);
        put32(p + 263, r->rollback_floor[i]);
        put32(p + 267, image->security_counter);
        put32(p + 271, image->offset);
        put32(p + 275, image->bytes);
    }
    put32(raw + 767, crc32(raw, 767));
}
static bool decode(const uint8_t *raw, companion_cota_admission_record_t *r) {
    if (memcmp(raw, "CAB1", 4) || raw[8] > COMPANION_COTA_ADMISSION_ABANDONED ||
        nonzero(raw + 9, 3) || get32(raw + 767) != crc32(raw, 767))
        return false;
    memset(r, 0, sizeof(*r));
    r->generation = get32(raw + 4);
    r->phase = (companion_cota_admission_phase_t)raw[8];
    if (r->phase == COMPANION_COTA_ADMISSION_EMPTY)
        return r->generation == 0 && !nonzero(raw + 12, 755);
    r->transaction_id = get32(raw + 12);
    r->package.bytes = get32(raw + 16);
    r->policy_epoch = get32(raw + 20);
    memcpy(r->package.sha256, raw + 24, 32);
    memcpy(r->manifest.manifest_sha256, raw + 56, 32);
    memcpy(r->policy_sha256, raw + 88, 32);
    memcpy(r->environment, raw + 120, 12);
    memcpy(r->channel, raw + 132, 12);
    memcpy(r->manifest.release_id, raw + 144, 65);
    for (unsigned i = 0; i < 2; ++i) {
        const uint8_t *p = raw + 209U + 279U * i;
        companion_cota_image_t *image = &r->manifest.images[i];
        memcpy(image->hardware, p, 65);
        memcpy(image->from_version, p + 65, 65);
        memcpy(image->to_version, p + 130, 65);
        memcpy(r->source_sha256[i], p + 195, 32);
        memcpy(image->sha256, p + 227, 32);
        r->source_counter[i] = get32(p + 259);
        r->rollback_floor[i] = get32(p + 263);
        image->security_counter = get32(p + 267);
        image->offset = get32(p + 271);
        image->bytes = get32(p + 275);
    }
    return r->generation != 0 && valid(r);
}
/* A separately authenticated maintenance repair can replace either measured
 * source hash before ADMIT. The target gate must prove both journals empty;
 * peer version, hardware, Trust, counters and floors remain pinned here. */
static bool unstarted_replacement(const companion_cota_admission_record_t *a,
                                  const companion_cota_admission_record_t *b) {
    if (a->phase != COMPANION_COTA_ADMISSION_BOUND || b->phase != COMPANION_COTA_ADMISSION_BOUND ||
        a->transaction_id != b->transaction_id || a->policy_epoch != b->policy_epoch ||
        memcmp(a->policy_sha256, b->policy_sha256, 32) ||
        memcmp(a->environment, b->environment, sizeof(a->environment)) ||
        memcmp(a->channel, b->channel, sizeof(a->channel)) ||
        memcmp(a->source_counter, b->source_counter, sizeof(a->source_counter)) ||
        memcmp(a->rollback_floor, b->rollback_floor, sizeof(a->rollback_floor)))
        return false;
    for (unsigned i = 0; i < 2; ++i) {
        if (memcmp(a->manifest.images[i].hardware, b->manifest.images[i].hardware, 65) ||
            (i == 0U &&
             memcmp(a->manifest.images[i].from_version, b->manifest.images[i].from_version, 65)))
            return false;
    }
    return true;
}
static bool successor(const companion_cota_admission_record_t *a, const uint8_t *old,
                      const companion_cota_admission_record_t *b, const uint8_t *next) {
    if (a->generation == UINT32_MAX || b->generation != a->generation + 1U)
        return false;
    if (a->phase == COMPANION_COTA_ADMISSION_BOUND)
        return ((b->phase == COMPANION_COTA_ADMISSION_RETIRED ||
                 b->phase == COMPANION_COTA_ADMISSION_ABANDONED) &&
                !memcmp(old + 12, next + 12, 755)) ||
               unstarted_replacement(a, b);
    if (a->phase == COMPANION_COTA_ADMISSION_ABANDONED)
        return b->phase == COMPANION_COTA_ADMISSION_BOUND && a->transaction_id != UINT32_MAX &&
               b->transaction_id == a->transaction_id + 1U;
    return b->phase == COMPANION_COTA_ADMISSION_BOUND && b->transaction_id > a->transaction_id;
}
static bool trust_matches(const companion_cota_admission_t *s,
                          const companion_cota_admission_record_t *r) {
    companion_cota_trust_status_t status;
    return companion_cota_trust_nvs_status(s->trust, &status) &&
           status.phase == COMPANION_COTA_TRUST_IDLE && status.policy_epoch == r->policy_epoch &&
           !memcmp(status.policy_sha256, r->policy_sha256, 32);
}
static bool gate(companion_cota_admission_t *s, companion_cota_admission_action_t action,
                 const companion_cota_admission_record_t *after) {
    if (action == COMPANION_COTA_ADMIT_ABANDON_UNSTARTED) {
        companion_cota_trust_status_t status;
        return companion_cota_trust_nvs_status(s->trust, &status) &&
               status.phase == COMPANION_COTA_TRUST_IDLE &&
               s->gate(s->context, action, &s->records[s->active], after);
    }
    return trust_matches(s, after) && s->gate(s->context, action, &s->records[s->active], after);
}

uint32_t companion_cota_admission_next_first(const companion_cota_admission_record_t *r) {
    if (r == NULL)
        return 0U;
    if (r->phase == COMPANION_COTA_ADMISSION_EMPTY && r->generation == 0U)
        return 1U;
    if (r->phase == COMPANION_COTA_ADMISSION_BOUND)
        return r->transaction_id;
    if (r->phase == COMPANION_COTA_ADMISSION_ABANDONED && r->transaction_id != UINT32_MAX)
        return r->transaction_id + 1U;
    return 0U;
}
void companion_cota_admission_close(companion_cota_admission_t *s) {
    if (s != NULL) {
        companion_cota_package_verifier_abort(&s->verifier);
        if (s->has_handle)
            nvs_close(s->handle);
        memset(s, 0, sizeof(*s));
    }
}
bool companion_cota_admission_open(companion_cota_admission_t *s,
                                   const companion_cota_trust_nvs_t *trust,
                                   companion_cota_admission_gate_fn check, void *context) {
#if !defined(CONFIG_NVS_ENCRYPTION) || !CONFIG_NVS_ENCRYPTION
    (void)s;
    (void)trust;
    (void)check;
    (void)context;
    return false;
#else
    if (s == NULL || s->has_handle || s->ready || trust == NULL || check == NULL)
        return false;
    memset(s, 0, sizeof(*s));
    s->trust = trust;
    s->gate = check;
    s->context = context;
    if (nvs_open("cota_admit", NVS_READONLY, &s->handle) != ESP_OK)
        goto failed;
    s->has_handle = true;
    for (unsigned i = 0; i < 2; ++i) {
        size_t bytes = sizeof(s->raw[i]);
        if (nvs_get_blob(s->handle, keys[i], s->raw[i], &bytes) != ESP_OK ||
            bytes != sizeof(s->raw[i]) || !decode(s->raw[i], &s->records[i]))
            goto failed;
    }
    const uint32_t a = s->records[0].generation, b = s->records[1].generation;
    if (a == b) {
        if (s->records[0].phase == COMPANION_COTA_ADMISSION_ABANDONED ||
            memcmp(s->raw[0], s->raw[1], sizeof(s->raw[0])))
            goto failed;
    } else {
        s->active = a > b ? 0 : 1;
        const unsigned previous = 1U - s->active;
        if (!successor(&s->records[previous], s->raw[previous], &s->records[s->active],
                       s->raw[s->active]))
            goto failed;
    }
    s->ready = true;
    return true;
failed:
    companion_cota_admission_close(s);
    return false;
#endif
}
bool companion_cota_admission_status(const companion_cota_admission_t *s,
                                     companion_cota_admission_record_t *out) {
    if (s == NULL || !s->ready || out == NULL)
        return false;
    *out = s->records[s->active];
    return true;
}
static bool publish(companion_cota_admission_t *s, companion_cota_admission_action_t action) {
    const unsigned active = s->active, next = 1U - active;
    if (s->records[active].generation == UINT32_MAX)
        return false;
    s->candidate.generation = s->records[active].generation + 1U;
    encode(&s->candidate, s->pending);
    if (!decode(s->pending, &s->candidate) ||
        !successor(&s->records[active], s->raw[active], &s->candidate, s->pending) ||
        !gate(s, action, &s->candidate))
        return false;
    // Once an SDK write can be uncertain, no API may use the previous RAM state.
    s->ready = false;
    if (!s->writable) {
        nvs_handle_t handle;
        if (nvs_open("cota_admit", NVS_READWRITE, &handle) != ESP_OK)
            return false;
        nvs_close(s->handle);
        s->handle = handle;
        s->writable = true;
    }
    if (!gate(s, action, &s->candidate) ||
        nvs_set_blob(s->handle, keys[next], s->pending, sizeof(s->pending)) != ESP_OK ||
        !gate(s, action, &s->candidate) || nvs_commit(s->handle) != ESP_OK)
        return false;
    size_t bytes = sizeof(s->raw[next]);
    if (nvs_get_blob(s->handle, keys[next], s->raw[next], &bytes) != ESP_OK ||
        bytes != sizeof(s->raw[next]) || memcmp(s->raw[next], s->pending, bytes))
        return false;
    bytes = sizeof(s->pending);
    if (nvs_get_blob(s->handle, keys[active], s->pending, &bytes) != ESP_OK ||
        bytes != sizeof(s->pending) || memcmp(s->pending, s->raw[active], bytes))
        return false;
    s->records[next] = s->candidate;
    s->active = (uint8_t)next;
    s->ready = true;
    return true;
}
void companion_cota_admission_select_abort(companion_cota_admission_t *s) {
    if (s != NULL && !s->revalidation_checking) {
        companion_cota_package_verifier_abort(&s->verifier);
        s->selection_checking = false;
        s->selection_prepared = false;
        s->verified = false;
        memset(&s->candidate, 0, sizeof(s->candidate));
        memset(&s->checked, 0, sizeof(s->checked));
    }
}

bool companion_cota_admission_select_begin(companion_cota_admission_t *s, uint32_t transaction_id,
                                           const companion_cota_file_id_t *package,
                                           const companion_cota_admission_facts_t *facts,
                                           companion_cota_read_fn read, void *context,
                                           companion_cota_workspace_t *workspace) {
    if (s == NULL || !s->ready || !transaction_id || package == NULL || facts == NULL ||
        read == NULL || workspace == NULL || s->selection_checking || s->selection_prepared ||
        s->revalidation_checking || s->verifier.active)
        return false;
    s->verified = false;
    companion_cota_trust_status_t trust;
    if (!companion_cota_trust_nvs_status(s->trust, &trust) ||
        trust.phase != COMPANION_COTA_TRUST_IDLE)
        return false;
    companion_cota_admission_record_t *r = &s->candidate;
    memset(r, 0, sizeof(*r));
    r->phase = COMPANION_COTA_ADMISSION_BOUND;
    r->transaction_id = transaction_id;
    r->package = *package;
    r->policy_epoch = trust.policy_epoch;
    memcpy(r->policy_sha256, trust.policy_sha256, 32);
    memcpy(r->environment, facts->policy.environment, 12);
    memcpy(r->channel, facts->policy.channel, 12);
    memcpy(r->source_sha256, facts->source_sha256, sizeof(r->source_sha256));
    memcpy(r->source_counter, facts->source_counter, sizeof(r->source_counter));
    memcpy(r->rollback_floor, facts->policy.rollback_floor, sizeof(r->rollback_floor));
    if (!text_valid(r->environment, 12) || !text_valid(r->channel, 12))
        return false;
    s->policy = facts->policy;
    if (!trust_matches(s, r) || !companion_cota_trust_nvs_bind(s->trust, &s->policy) ||
        companion_cota_package_verifier_begin(&s->verifier, read, context, r->package.bytes,
                                              r->package.sha256, &s->policy,
                                              workspace) != COMPANION_COTA_OK)
        return false;
    s->selection_checking = true;
    return true;
}

companion_cota_result_t companion_cota_admission_select_step(companion_cota_admission_t *s,
                                                             bool *complete) {
    companion_cota_result_t result;
    bool done = false;
    if (complete != NULL) {
        *complete = false;
    }
    if (s == NULL || complete == NULL || !s->ready || !s->selection_checking ||
        !s->verifier.active) {
        return COMPANION_COTA_INVALID_INPUT;
    }
    result = companion_cota_package_verifier_step(&s->verifier, &done, &s->checked);
    if (result != COMPANION_COTA_OK) {
        companion_cota_admission_select_abort(s);
        return result;
    }
    if (!done) {
        return COMPANION_COTA_OK;
    }
    s->selection_checking = false;
    companion_cota_admission_record_t *r = &s->candidate;
    r->manifest = s->checked;
    if (!valid(r)) {
        companion_cota_admission_select_abort(s);
        return COMPANION_COTA_POLICY_REJECTED;
    }
    s->selection_prepared = true;
    *complete = true;
    return COMPANION_COTA_OK;
}

bool companion_cota_admission_select_commit(companion_cota_admission_t *s) {
    if (s == NULL || !s->ready || s->selection_checking || !s->selection_prepared ||
        s->verifier.active) {
        return false;
    }
    companion_cota_admission_record_t *r = &s->candidate;
    if (!valid(r) || !trust_matches(s, r)) {
        companion_cota_admission_select_abort(s);
        return false;
    }
    const companion_cota_admission_record_t *before = &s->records[s->active];
    if (before->phase == COMPANION_COTA_ADMISSION_BOUND) {
        r->generation = before->generation;
        encode(r, s->pending);
        if (!memcmp(s->pending, s->raw[s->active], sizeof(s->pending))) {
            s->verified = gate(s, COMPANION_COTA_ADMIT_SELECT, r);
        } else {
            s->verified = unstarted_replacement(before, r) &&
                          publish(s, COMPANION_COTA_ADMIT_REPLACE_UNSTARTED);
        }
    } else {
        s->verified = publish(s, COMPANION_COTA_ADMIT_SELECT);
    }
    s->selection_prepared = false;
    if (!s->verified) {
        companion_cota_admission_select_abort(s);
    }
    return s->verified;
}

bool companion_cota_admission_select(companion_cota_admission_t *s, uint32_t transaction_id,
                                     const companion_cota_file_id_t *package,
                                     const companion_cota_admission_facts_t *facts,
                                     companion_cota_read_fn read, void *context,
                                     companion_cota_workspace_t *workspace) {
    bool complete = false;
    if (!companion_cota_admission_select_begin(s, transaction_id, package, facts, read, context,
                                               workspace)) {
        return false;
    }
    while (!complete) {
        if (companion_cota_admission_select_step(s, &complete) != COMPANION_COTA_OK) {
            return false;
        }
    }
    return companion_cota_admission_select_commit(s);
}
bool companion_cota_admission_begin(companion_cota_admission_t *s, companion_joint_ota_t *owner,
                                    companion_joint_ota_save_fn save, void *context) {
    if (s == NULL || !s->ready || !s->verified || owner == NULL || owner->initialized ||
        save == NULL)
        return false;
    const companion_cota_admission_record_t *r = &s->records[s->active];
    if (r->phase != COMPANION_COTA_ADMISSION_BOUND || !gate(s, COMPANION_COTA_ADMIT_BEGIN, r))
        return false;
    companion_joint_ota_record_t record = {.transaction_id = r->transaction_id,
                                           .stage = COMPANION_JOINT_OTA_VERIFIED};
    memcpy(record.manifest_sha256, r->manifest.manifest_sha256, 32);
    if (!companion_joint_ota_begin(owner, &record, save, context)) {
        s->ready = false;
        return false;
    }
    return true;
}
bool companion_cota_admission_matches(const companion_cota_admission_t *s,
                                      const companion_joint_ota_t *owner) {
    if (s == NULL || !s->ready || !s->verified || owner == NULL || !owner->initialized ||
        owner->faulted)
        return false;
    const companion_cota_admission_record_t *r = &s->records[s->active];
    return r->phase == COMPANION_COTA_ADMISSION_BOUND && trust_matches(s, r) &&
           r->transaction_id == owner->record.transaction_id &&
           !memcmp(r->manifest.manifest_sha256, owner->record.manifest_sha256, 32);
}
bool companion_cota_admission_revalidate_begin(companion_cota_admission_t *s,
                                               companion_cota_read_fn read, void *context,
                                               companion_cota_workspace_t *workspace) {
    if (s == NULL || !s->ready || s->selection_checking || s->selection_prepared || read == NULL ||
        workspace == NULL || s->revalidation_checking || s->verifier.active)
        return false;
    s->verified = false;
    const companion_cota_admission_record_t *r = &s->records[s->active];
    if (r->phase != COMPANION_COTA_ADMISSION_BOUND)
        return false;
    memset(&s->policy, 0, sizeof(s->policy));
    memcpy(s->policy.environment, r->environment, 12);
    memcpy(s->policy.channel, r->channel, 12);
    for (unsigned i = 0; i < 2; ++i) {
        memcpy(s->policy.hardware[i], r->manifest.images[i].hardware, 65);
        memcpy(s->policy.current_version[i], r->manifest.images[i].from_version, 65);
        s->policy.rollback_floor[i] = r->rollback_floor[i];
    }
    s->candidate = *r;
    if (!trust_matches(s, r) || !companion_cota_trust_nvs_bind(s->trust, &s->policy) ||
        companion_cota_package_verifier_begin(&s->verifier, read, context, r->package.bytes,
                                              r->package.sha256, &s->policy,
                                              workspace) != COMPANION_COTA_OK)
        return false;
    s->revalidation_checking = true;
    return true;
}

void companion_cota_admission_revalidate_abort(companion_cota_admission_t *s) {
    if (s != NULL && s->revalidation_checking) {
        companion_cota_package_verifier_abort(&s->verifier);
        s->revalidation_checking = false;
        s->verified = false;
    }
}

companion_cota_result_t companion_cota_admission_revalidate_step(companion_cota_admission_t *s,
                                                                 bool *complete) {
    bool done = false;
    if (complete != NULL)
        *complete = false;
    if (s == NULL || complete == NULL || !s->ready || !s->revalidation_checking ||
        !s->verifier.active)
        return COMPANION_COTA_INVALID_INPUT;
    const companion_cota_result_t result =
        companion_cota_package_verifier_step(&s->verifier, &done, &s->checked);
    if (result != COMPANION_COTA_OK) {
        companion_cota_admission_revalidate_abort(s);
        return result;
    }
    if (!done)
        return COMPANION_COTA_OK;

    s->revalidation_checking = false;
    const companion_cota_admission_record_t *r = &s->records[s->active];
    s->candidate.manifest = s->checked;
    encode(&s->candidate, s->pending);
    s->verified = !memcmp(s->pending, s->raw[s->active], sizeof(s->pending)) &&
                  gate(s, COMPANION_COTA_ADMIT_REVALIDATE, r);
    *complete = s->verified;
    return s->verified ? COMPANION_COTA_OK : COMPANION_COTA_POLICY_REJECTED;
}

bool companion_cota_admission_revalidate(companion_cota_admission_t *s, companion_cota_read_fn read,
                                         void *context, companion_cota_workspace_t *workspace) {
    bool complete = false;
    if (!companion_cota_admission_revalidate_begin(s, read, context, workspace))
        return false;
    while (!complete) {
        if (companion_cota_admission_revalidate_step(s, &complete) != COMPANION_COTA_OK)
            return false;
    }
    return true;
}
bool companion_cota_admission_retire(companion_cota_admission_t *s,
                                     const companion_joint_ota_t *owner) {
    if (s == NULL || !s->ready || s->revalidation_checking || owner == NULL ||
        !owner->initialized || owner->faulted)
        return false;
    const companion_cota_admission_record_t *r = &s->records[s->active];
    if ((r->phase != COMPANION_COTA_ADMISSION_BOUND &&
         r->phase != COMPANION_COTA_ADMISSION_RETIRED) ||
        r->transaction_id != owner->record.transaction_id ||
        memcmp(r->manifest.manifest_sha256, owner->record.manifest_sha256, 32) ||
        (owner->record.stage != COMPANION_JOINT_OTA_COMPLETED &&
         owner->record.stage != COMPANION_JOINT_OTA_REVERTED &&
         owner->record.stage != COMPANION_JOINT_OTA_CANCELLED))
        return false;
    if (r->phase == COMPANION_COTA_ADMISSION_RETIRED)
        return gate(s, COMPANION_COTA_ADMIT_RETIRE, r);
    s->candidate = *r;
    s->candidate.phase = COMPANION_COTA_ADMISSION_RETIRED;
    return publish(s, COMPANION_COTA_ADMIT_RETIRE);
}

bool companion_cota_admission_abandon_unstarted(companion_cota_admission_t *s) {
    if (s == NULL || !s->ready || !s->has_handle || s->verified || s->selection_checking ||
        s->selection_prepared || s->verifier.active ||
        s->records[s->active].phase != COMPANION_COTA_ADMISSION_BOUND)
        return false;
    s->candidate = s->records[s->active];
    s->candidate.phase = COMPANION_COTA_ADMISSION_ABANDONED;
    return publish(s, COMPANION_COTA_ADMIT_ABANDON_UNSTARTED);
}
