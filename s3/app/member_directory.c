#include "member_directory.h"

#include <limits.h>
#include <string.h>

#define COMPANION_S3_MEMBER_PIN_ATTEMPTS (64U)

static const char *const PERMISSION_NAMES[COMPANION_S3_MEMBER_PERM_COUNT] = {
    "chat", "photo", "voice", "motion", "network", "scan", "policy", "alarm"};

static void clear_bytes(void *buffer, size_t length) {
    volatile uint8_t *bytes = buffer;
    while (length != 0U) {
        *bytes++ = 0U;
        --length;
    }
}

static bool pin_valid(const char *pin, size_t length) {
    if (pin == NULL || length != COMPANION_S3_MEMBER_PIN_DIGITS) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        if (pin[i] < '0' || pin[i] > '9') {
            return false;
        }
    }
    return true;
}

static bool name_valid(const uint8_t *name, size_t length) {
    bool has_visible = false;
    if (name == NULL || length == 0U || length > COMPANION_S3_MEMBER_NAME_BYTES) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        if (name[i] < 0x20U || name[i] == 0x7FU) {
            return false;
        }
        if (name[i] != ' ') {
            has_visible = true;
        }
    }
    return has_visible;
}

static bool validity_valid(bool forever, int64_t expires_at_unix_ms) {
    if (forever) {
        return expires_at_unix_ms == 0;
    }
    return expires_at_unix_ms >= COMPANION_S3_MEMBER_MIN_EXPIRY_UNIX_MS &&
           expires_at_unix_ms < COMPANION_S3_MEMBER_MAX_EXPIRY_UNIX_MS;
}

static bool permissions_valid(uint16_t permissions) {
    return (permissions & (uint16_t)(~COMPANION_S3_MEMBER_PERM_ALL)) == 0U;
}

static bool slot_valid(const companion_s3_member_slot_t *slot) {
    if (slot->id == 0U) {
        return true;
    }
    return slot->credential_epoch != 0U && (slot->forever == 0U || slot->forever == 1U) &&
           validity_valid(slot->forever != 0U, slot->expires_at_unix_ms) &&
           permissions_valid(slot->permissions) && name_valid(slot->name, slot->name_length);
}

static bool table_valid(const companion_s3_member_table_t *table) {
    if (table->version != COMPANION_S3_MEMBER_TABLE_VERSION || table->next_id == 0U ||
        table->reserved != 0U) {
        return false;
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        const companion_s3_member_slot_t *slot = &table->slots[i];
        if (!slot_valid(slot)) {
            return false;
        }
        if (slot->id == 0U) {
            continue;
        }
        if (slot->id >= table->next_id) {
            return false;
        }
        for (size_t j = i + 1U; j < COMPANION_S3_MEMBER_MAX_COUNT; ++j) {
            if (table->slots[j].id == slot->id) {
                return false;
            }
        }
    }
    return true;
}

static void slot_to_view(const companion_s3_member_slot_t *slot, companion_s3_member_view_t *view) {
    *view = (companion_s3_member_view_t){
        .id = slot->id,
        .credential_epoch = slot->credential_epoch,
        .expires_at_unix_ms = slot->forever != 0U ? 0 : slot->expires_at_unix_ms,
        .permissions = slot->permissions,
        .forever = slot->forever != 0U,
    };
    memcpy(view->name, slot->name, slot->name_length);
    view->name[slot->name_length] = '\0';
}

static bool slot_matches_pin(const companion_s3_member_config_t *config,
                             const companion_s3_member_slot_t *slot, const char *pin,
                             bool *matched) {
    uint8_t verifier[COMPANION_S3_MEMBER_VERIFIER_BYTES] = {0};
    uint8_t difference = 0U;
    *matched = false;
    if (!config->derive_pin(config->context, pin, slot->salt, verifier)) {
        clear_bytes(verifier, sizeof(verifier));
        return false;
    }
    for (size_t i = 0U; i < sizeof(verifier); ++i) {
        difference |= verifier[i] ^ slot->verifier[i];
    }
    clear_bytes(verifier, sizeof(verifier));
    *matched = difference == 0U;
    return true;
}

static bool pin_collides(const companion_s3_member_directory_t *directory, const char *pin,
                         bool *collides) {
    *collides = false;
    if (directory->config.pin_taken_by_owner != NULL) {
        bool taken_by_owner = false;
        if (!directory->config.pin_taken_by_owner(directory->config.context, pin,
                                                  &taken_by_owner)) {
            return false;
        }
        if (taken_by_owner) {
            *collides = true;
            return true;
        }
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        const companion_s3_member_slot_t *slot = &directory->table.slots[i];
        bool matched = false;
        if (slot->id == 0U) {
            continue;
        }
        if (!slot_matches_pin(&directory->config, slot, pin, &matched)) {
            return false;
        }
        if (matched) {
            *collides = true;
            return true;
        }
    }
    return true;
}

static bool generate_unique_pin(const companion_s3_member_directory_t *directory,
                                char pin_out[COMPANION_S3_MEMBER_PIN_DIGITS + 1U]) {
    uint8_t entropy[2];
    char candidate[COMPANION_S3_MEMBER_PIN_DIGITS + 1U] = {0};
    for (size_t attempt = 0U; attempt < COMPANION_S3_MEMBER_PIN_ATTEMPTS; ++attempt) {
        uint16_t raw = 0U;
        uint16_t value = 0U;
        bool collides = false;
        if (!directory->config.random_bytes(directory->config.context, entropy, sizeof(entropy))) {
            clear_bytes(entropy, sizeof(entropy));
            clear_bytes(candidate, sizeof(candidate));
            return false;
        }
        raw = (uint16_t)(((uint16_t)entropy[0] << 8U) | (uint16_t)entropy[1]);
        /* Reject biased tail values above 59999 so 0000..9999 stays uniform. */
        if (raw >= 60000U) {
            continue;
        }
        value = (uint16_t)(raw % 10000U);
        candidate[0] = (char)('0' + (value / 1000U));
        candidate[1] = (char)('0' + ((value / 100U) % 10U));
        candidate[2] = (char)('0' + ((value / 10U) % 10U));
        candidate[3] = (char)('0' + (value % 10U));
        candidate[4] = '\0';
        if (!pin_collides(directory, candidate, &collides)) {
            clear_bytes(entropy, sizeof(entropy));
            clear_bytes(candidate, sizeof(candidate));
            return false;
        }
        if (!collides) {
            memcpy(pin_out, candidate, sizeof(candidate));
            clear_bytes(entropy, sizeof(entropy));
            clear_bytes(candidate, sizeof(candidate));
            return true;
        }
    }
    clear_bytes(entropy, sizeof(entropy));
    clear_bytes(candidate, sizeof(candidate));
    return false;
}

static bool commit_table(companion_s3_member_directory_t *directory,
                         const companion_s3_member_table_t *staged) {
    if (!directory->config.save(directory->config.context, staged)) {
        const companion_s3_member_config_t config = directory->config;
        (void)companion_s3_member_directory_init(directory, &config);
        return false;
    }
    directory->table = *staged;
    return true;
}

static companion_s3_member_slot_t *find_slot(companion_s3_member_table_t *table,
                                             uint32_t member_id) {
    if (member_id == 0U) {
        return NULL;
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        if (table->slots[i].id == member_id) {
            return &table->slots[i];
        }
    }
    return NULL;
}

static const companion_s3_member_slot_t *find_slot_const(const companion_s3_member_table_t *table,
                                                         uint32_t member_id) {
    if (member_id == 0U) {
        return NULL;
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        if (table->slots[i].id == member_id) {
            return &table->slots[i];
        }
    }
    return NULL;
}

bool companion_s3_member_directory_init(companion_s3_member_directory_t *directory,
                                        const companion_s3_member_config_t *config) {
    companion_s3_member_load_result_t loaded;
    if (directory == NULL || config == NULL || config->load == NULL || config->save == NULL ||
        config->random_bytes == NULL || config->derive_pin == NULL ||
        config->next_session_id == NULL) {
        return false;
    }
    *directory = (companion_s3_member_directory_t){.config = *config};
    loaded = config->load(config->context, &directory->table);
    if (loaded == COMPANION_S3_MEMBER_LOAD_EMPTY) {
        directory->table = (companion_s3_member_table_t){
            .version = COMPANION_S3_MEMBER_TABLE_VERSION,
            .next_id = 1U,
            .global_epoch = 1U,
        };
        directory->storage_fault = false;
    } else if (loaded == COMPANION_S3_MEMBER_LOAD_OK && table_valid(&directory->table)) {
        directory->storage_fault = false;
    } else {
        clear_bytes(&directory->table, sizeof(directory->table));
        directory->storage_fault = true;
    }
    directory->initialized = true;
    return true;
}

size_t companion_s3_member_directory_list(const companion_s3_member_directory_t *directory,
                                          companion_s3_member_view_t *views, size_t capacity) {
    size_t count = 0U;
    if (directory == NULL || !directory->initialized || directory->storage_fault || views == NULL) {
        return 0U;
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT && count < capacity; ++i) {
        const companion_s3_member_slot_t *slot = &directory->table.slots[i];
        if (slot->id == 0U) {
            continue;
        }
        slot_to_view(slot, &views[count]);
        ++count;
    }
    return count;
}

const char *companion_s3_member_directory_create(
    companion_s3_member_directory_t *directory, const uint8_t *name, size_t name_length,
    bool forever, int64_t expires_at_unix_ms, uint16_t permissions,
    companion_s3_member_view_t *created, char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U]) {
    companion_s3_member_table_t staged;
    companion_s3_member_slot_t *free_slot = NULL;
    char pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U] = {0};

    if (created != NULL) {
        *created = (companion_s3_member_view_t){0};
    }
    if (generated_pin != NULL) {
        clear_bytes(generated_pin, COMPANION_S3_MEMBER_PIN_DIGITS + 1U);
    }
    if (directory == NULL || !directory->initialized || created == NULL || generated_pin == NULL) {
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (directory->storage_fault) {
        return "PERSISTENCE_FAILED";
    }
    if (!name_valid(name, name_length) || !validity_valid(forever, expires_at_unix_ms) ||
        !permissions_valid(permissions)) {
        return "INVALID_REQUEST";
    }
    if (directory->table.next_id == UINT32_MAX) {
        return "CAPACITY_REACHED";
    }
    staged = directory->table;
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        if (staged.slots[i].id == 0U) {
            free_slot = &staged.slots[i];
            break;
        }
    }
    if (free_slot == NULL) {
        clear_bytes(&staged, sizeof(staged));
        return "CAPACITY_REACHED";
    }
    if (!generate_unique_pin(directory, pin)) {
        clear_bytes(&staged, sizeof(staged));
        clear_bytes(pin, sizeof(pin));
        return "CREDENTIAL_UNAVAILABLE";
    }
    *free_slot = (companion_s3_member_slot_t){
        .id = staged.next_id,
        .credential_epoch = 1U,
        .expires_at_unix_ms = forever ? 0 : expires_at_unix_ms,
        .permissions = permissions,
        .forever = forever ? 1U : 0U,
        .name_length = (uint8_t)name_length,
    };
    memcpy(free_slot->name, name, name_length);
    if (!directory->config.random_bytes(directory->config.context, free_slot->salt,
                                        sizeof(free_slot->salt)) ||
        !directory->config.derive_pin(directory->config.context, pin, free_slot->salt,
                                      free_slot->verifier)) {
        clear_bytes(&staged, sizeof(staged));
        clear_bytes(pin, sizeof(pin));
        return "CREDENTIAL_UNAVAILABLE";
    }
    staged.next_id += 1U;
    staged.global_epoch += 1U;
    if (!commit_table(directory, &staged)) {
        clear_bytes(&staged, sizeof(staged));
        clear_bytes(pin, sizeof(pin));
        return "PERSISTENCE_FAILED";
    }
    slot_to_view(free_slot, created);
    memcpy(generated_pin, pin, sizeof(pin));
    clear_bytes(&staged, sizeof(staged));
    clear_bytes(pin, sizeof(pin));
    return "OK";
}

const char *companion_s3_member_directory_update(companion_s3_member_directory_t *directory,
                                                 uint32_t member_id, const uint8_t *name,
                                                 size_t name_length, bool forever,
                                                 int64_t expires_at_unix_ms, uint16_t permissions,
                                                 companion_s3_member_view_t *updated) {
    companion_s3_member_table_t staged;
    companion_s3_member_slot_t *slot;

    if (updated != NULL) {
        *updated = (companion_s3_member_view_t){0};
    }
    if (directory == NULL || !directory->initialized || updated == NULL) {
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (directory->storage_fault) {
        return "PERSISTENCE_FAILED";
    }
    if (member_id == 0U || !name_valid(name, name_length) ||
        !validity_valid(forever, expires_at_unix_ms) || !permissions_valid(permissions)) {
        return "INVALID_REQUEST";
    }
    staged = directory->table;
    slot = find_slot(&staged, member_id);
    if (slot == NULL) {
        clear_bytes(&staged, sizeof(staged));
        return "NOT_FOUND";
    }
    memset(slot->name, 0, sizeof(slot->name));
    memcpy(slot->name, name, name_length);
    slot->name_length = (uint8_t)name_length;
    slot->forever = forever ? 1U : 0U;
    slot->expires_at_unix_ms = forever ? 0 : expires_at_unix_ms;
    slot->permissions = permissions;
    slot->credential_epoch =
        slot->credential_epoch == UINT32_MAX ? 1U : slot->credential_epoch + 1U;
    staged.global_epoch += 1U;
    if (!commit_table(directory, &staged)) {
        clear_bytes(&staged, sizeof(staged));
        return "PERSISTENCE_FAILED";
    }
    slot_to_view(slot, updated);
    clear_bytes(&staged, sizeof(staged));
    return "OK";
}

const char *companion_s3_member_directory_reset_pin(
    companion_s3_member_directory_t *directory, uint32_t member_id,
    char generated_pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U], uint32_t *new_epoch) {
    companion_s3_member_table_t staged;
    companion_s3_member_slot_t *slot;
    char pin[COMPANION_S3_MEMBER_PIN_DIGITS + 1U] = {0};

    if (generated_pin != NULL) {
        clear_bytes(generated_pin, COMPANION_S3_MEMBER_PIN_DIGITS + 1U);
    }
    if (new_epoch != NULL) {
        *new_epoch = 0U;
    }
    if (directory == NULL || !directory->initialized || generated_pin == NULL) {
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (directory->storage_fault) {
        return "PERSISTENCE_FAILED";
    }
    if (member_id == 0U) {
        return "INVALID_REQUEST";
    }
    staged = directory->table;
    slot = find_slot(&staged, member_id);
    if (slot == NULL) {
        clear_bytes(&staged, sizeof(staged));
        return "NOT_FOUND";
    }
    if (!generate_unique_pin(directory, pin)) {
        clear_bytes(&staged, sizeof(staged));
        clear_bytes(pin, sizeof(pin));
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (!directory->config.random_bytes(directory->config.context, slot->salt,
                                        sizeof(slot->salt)) ||
        !directory->config.derive_pin(directory->config.context, pin, slot->salt, slot->verifier)) {
        clear_bytes(&staged, sizeof(staged));
        clear_bytes(pin, sizeof(pin));
        return "CREDENTIAL_UNAVAILABLE";
    }
    slot->credential_epoch =
        slot->credential_epoch == UINT32_MAX ? 1U : slot->credential_epoch + 1U;
    staged.global_epoch += 1U;
    if (!commit_table(directory, &staged)) {
        clear_bytes(&staged, sizeof(staged));
        clear_bytes(pin, sizeof(pin));
        return "PERSISTENCE_FAILED";
    }
    memcpy(generated_pin, pin, sizeof(pin));
    if (new_epoch != NULL) {
        *new_epoch = slot->credential_epoch;
    }
    clear_bytes(&staged, sizeof(staged));
    clear_bytes(pin, sizeof(pin));
    return "OK";
}

const char *companion_s3_member_directory_delete(companion_s3_member_directory_t *directory,
                                                 uint32_t member_id) {
    companion_s3_member_table_t staged;
    companion_s3_member_slot_t *slot;

    if (directory == NULL || !directory->initialized) {
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (directory->storage_fault) {
        return "PERSISTENCE_FAILED";
    }
    if (member_id == 0U) {
        return "INVALID_REQUEST";
    }
    staged = directory->table;
    slot = find_slot(&staged, member_id);
    if (slot == NULL) {
        clear_bytes(&staged, sizeof(staged));
        return "NOT_FOUND";
    }
    clear_bytes(slot, sizeof(*slot));
    staged.global_epoch += 1U;
    if (!commit_table(directory, &staged)) {
        clear_bytes(&staged, sizeof(staged));
        return "PERSISTENCE_FAILED";
    }
    clear_bytes(&staged, sizeof(staged));
    return "OK";
}

const char *companion_s3_member_directory_authenticate(
    const companion_s3_member_directory_t *directory, const char *pin, size_t pin_length,
    bool wall_clock_ready, int64_t now_unix_ms, uint32_t now_ms,
    companion_s3_session_grant_t *grant, companion_s3_member_view_t *matched) {
    const companion_s3_member_slot_t *found = NULL;
    uint32_t session_id = 0U;

    if (grant != NULL) {
        *grant = (companion_s3_session_grant_t){0};
    }
    if (matched != NULL) {
        *matched = (companion_s3_member_view_t){0};
    }
    if (grant == NULL || matched == NULL) {
        return "INVALID_REQUEST";
    }
    if (directory == NULL || !directory->initialized) {
        return "CREDENTIAL_UNAVAILABLE";
    }
    if (directory->storage_fault) {
        return "PERSISTENCE_FAILED";
    }
    if (!pin_valid(pin, pin_length)) {
        return "INVALID_REQUEST";
    }
    for (size_t i = 0U; i < COMPANION_S3_MEMBER_MAX_COUNT; ++i) {
        const companion_s3_member_slot_t *slot = &directory->table.slots[i];
        bool pin_match = false;
        if (slot->id == 0U) {
            continue;
        }
        if (!slot_matches_pin(&directory->config, slot, pin, &pin_match)) {
            return "CREDENTIAL_UNAVAILABLE";
        }
        if (pin_match && found == NULL) {
            found = slot;
        }
    }
    if (found == NULL) {
        return "AUTH_REQUIRED";
    }
    if (found->forever == 0U) {
        if (!wall_clock_ready) {
            return "TIME_NOT_READY";
        }
        if (now_unix_ms >= found->expires_at_unix_ms) {
            return "CREDENTIAL_EXPIRED";
        }
    }
    if (!directory->config.next_session_id(directory->config.context, &session_id) ||
        session_id == 0U) {
        return "SESSION_UNAVAILABLE";
    }
    *grant = (companion_s3_session_grant_t){
        .role = COMPANION_ROLE_MEMBER,
        .session_id = session_id,
        .started_ms = now_ms,
        .temporary_photo_granted = false,
    };
    slot_to_view(found, matched);
    return "OK";
}

bool companion_s3_member_directory_session_active(const companion_s3_member_directory_t *directory,
                                                  uint32_t member_id, uint32_t credential_epoch,
                                                  bool wall_clock_ready, int64_t now_unix_ms) {
    const companion_s3_member_slot_t *slot;
    if (directory == NULL || !directory->initialized || directory->storage_fault ||
        member_id == 0U || credential_epoch == 0U) {
        return false;
    }
    slot = find_slot_const(&directory->table, member_id);
    if (slot == NULL || slot->credential_epoch != credential_epoch) {
        return false;
    }
    if (slot->forever == 0U) {
        return wall_clock_ready && now_unix_ms < slot->expires_at_unix_ms;
    }
    return true;
}

bool companion_s3_member_perm_from_name(const char *name, uint16_t *bit) {
    if (name == NULL || bit == NULL) {
        return false;
    }
    for (uint8_t i = 0U; i < COMPANION_S3_MEMBER_PERM_COUNT; ++i) {
        if (strcmp(name, PERMISSION_NAMES[i]) == 0) {
            *bit = (uint16_t)(1U << i);
            return true;
        }
    }
    return false;
}

const char *companion_s3_member_perm_name(uint8_t bit_index) {
    return bit_index < COMPANION_S3_MEMBER_PERM_COUNT ? PERMISSION_NAMES[bit_index] : NULL;
}

bool companion_s3_member_parse_id(const char *text, uint32_t *member_id) {
    uint64_t value = 0U;
    if (text == NULL || member_id == NULL || text[0] != 'm' || text[1] < '1' || text[1] > '9') {
        return false;
    }
    for (size_t i = 1U; text[i] != '\0'; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        value = value * 10U + (uint64_t)(text[i] - '0');
        if (value > UINT32_MAX) {
            return false;
        }
    }
    *member_id = (uint32_t)value;
    return true;
}
