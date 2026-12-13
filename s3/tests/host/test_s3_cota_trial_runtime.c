#include "s3_cota_trial_runtime.h"
#include "s3_cota_runtime_health.h"
#include "s3_cota_snapshot.h"
#include "s3_cota_u5_health_owner.h"
#include "s3_cota_u5_rollback_owner.h"
#include "s3_cota_admit_owner.h"
#include "s3_cota_image_sender.h"
#include "s3_cota_u5_trial_owner.h"
#include "camera_target_backend.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, failures;
#define CHECK(value)                                                                               \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(value)) {                                                                            \
            ++failures;                                                                            \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value);                                    \
        }                                                                                          \
    } while (0)

static bool save_ok = true;
static unsigned saves;
static bool save(void *context, const companion_joint_ota_record_t *record) {
    (void)context;
    (void)record;
    ++saves;
    return save_ok;
}
static companion_joint_ota_t coordinator(companion_joint_ota_stage_t stage) {
    companion_joint_ota_t owner = {.initialized = true, .save = save};
    owner.record.transaction_id = 7U;
    owner.record.stage = stage;
    memset(owner.record.manifest_sha256, 0x33, 32U);
    return owner;
}
static companion_s3_cota_trial_facts_t positive(uint32_t now_ms) {
    return (companion_s3_cota_trial_facts_t){
        .now_ms = now_ms,
        .admission_revalidated = true,
        .baseline_bound = true,
        .decision_checked = true,
        .rollback_floor_verified = true,
        .running_source = true,
        .selected_candidate_verified = true,
        .security_verified = true,
        .physical_binding_verified = true,
        .peer_source_verified = true,
        .link_healthy = true,
        .stable_power = true,
        .u5_safe = true,
        .local_healthy = true,
        .peer_healthy = true,
    };
}
static void pure_tests(void) {
    companion_joint_ota_t owner = coordinator(COMPANION_JOINT_OTA_S3_TRIAL);
    companion_s3_cota_trial_facts_t facts = positive(1000U);
    companion_s3_cota_trial_runtime_t runtime = {0};
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_RESTART_SELECTED);
    CHECK(owner.record.s3_boots == 0U);
    /* Missing each independent prerequisite prevents restart. */
    for (unsigned gate = 0U; gate < 12U; ++gate) {
        runtime = (companion_s3_cota_trial_runtime_t){0};
        facts = positive(1000U);
        switch (gate) {
        case 0:
            facts.admission_revalidated = false;
            break;
        case 1:
            facts.baseline_bound = false;
            break;
        case 2:
            facts.decision_checked = false;
            break;
        case 3:
            facts.decision_present = true;
            break;
        case 4:
            facts.selected_candidate_verified = false;
            break;
        case 5:
            facts.security_verified = false;
            break;
        case 6:
            facts.physical_binding_verified = false;
            break;
        case 7:
            facts.peer_source_verified = false;
            break;
        case 8:
            facts.link_healthy = false;
            break;
        case 9:
            facts.stable_power = false;
            break;
        case 10:
            facts.u5_safe = false;
            break;
        default:
            facts.local_healthy = false;
            break;
        }
        CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
              COMPANION_S3_COTA_TRIAL_NO_ACTION);
    }
    runtime = (companion_s3_cota_trial_runtime_t){0};
    facts = positive(1000U);
    (void)companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts);
    companion_s3_cota_trial_runtime_mark_attempted(&runtime);
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    runtime = (companion_s3_cota_trial_runtime_t){0};
    facts.running_source = false;
    facts.running_candidate = true;
    facts.boot_is_running = true;
    facts.measured_boots = 1U;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_RECORD_BOOT);
    companion_joint_ota_event_t event = {
        .transaction_id = 7U, .sequence = 1U, .now_ms = 1000U, .kind = COMPANION_JOINT_OTA_S3_BOOT};
    CHECK(companion_joint_ota_step(&owner, &event));
    CHECK(owner.record.s3_boots == 1U);
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    /* Fresh owner after process restart must not count the same durable boot twice. */
    runtime = (companion_s3_cota_trial_runtime_t){0};
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.measured_boots = 2U;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_RECORD_BOOT);
    facts.measured_boots = 4U;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_RECORD_FAILURE);
    facts.measured_boots = 1U;
    facts.now_ms = 1000U + COMPANION_S3_COTA_TRIAL_STAGE_TIMEOUT_MS;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_RECORD_FAILURE);
    event.sequence = 2U;
    event.kind = COMPANION_JOINT_OTA_FAIL;
    CHECK(companion_joint_ota_step(&owner, &event));
    CHECK(owner.record.stage == COMPANION_JOINT_OTA_ROLLBACK);
    facts.rollback_possible = true;
    facts.rollback_source_verified = true;
    facts.peer_healthy = false;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.peer_healthy = true;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_ROLLBACK_LOCAL);
    facts.peer_source_verified = false;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.peer_candidate_verified = true;
    facts.peer_healthy = false;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_ROLLBACK_PEER);
    facts.peer_healthy = true;
    facts.decision_present = true;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.decision_present = false;
    facts.rollback_floor_verified = false;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.rollback_floor_verified = true;
    facts.running_candidate = false;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.running_candidate = true;
    facts.peer_candidate_verified = false;
    facts.peer_source_verified = true;
    facts.decision_present = true;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    facts.decision_present = false;
    facts.running_candidate = false;
    facts.running_source = true;
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_OLD_PAIR_READY);
    /* Failed journal write faults the coordinator; the selector cannot actuate. */
    owner = coordinator(COMPANION_JOINT_OTA_S3_TRIAL);
    event.sequence = 1U;
    save_ok = false;
    CHECK(!companion_joint_ota_step(&owner, &event));
    CHECK(owner.faulted);
    runtime = (companion_s3_cota_trial_runtime_t){0};
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_NO_ACTION);
    save_ok = true;
    for (companion_joint_ota_stage_t stage = COMPANION_JOINT_OTA_U5_TRANSFER;
         stage <= COMPANION_JOINT_OTA_HEALTH; ++stage) {
        owner = coordinator(stage);
        owner.record.s3_boots = 1U;
        owner.health_active = true;
        facts = positive(1000U);
        facts.running_source = false;
        facts.running_candidate = facts.boot_is_running = true;
        facts.measured_boots = 2U;
        runtime = (companion_s3_cota_trial_runtime_t){0};
        CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
              COMPANION_S3_COTA_TRIAL_RECORD_BOOT);
        event = (companion_joint_ota_event_t){.transaction_id = 7U,
                                              .sequence = 1U,
                                              .now_ms = 1000U,
                                              .kind = COMPANION_JOINT_OTA_S3_BOOT};
        CHECK(companion_joint_ota_step(&owner, &event));
        CHECK(owner.record.stage == stage && owner.record.s3_boots == 2U);
        CHECK(!owner.health_active);
        CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
              COMPANION_S3_COTA_TRIAL_NO_ACTION);
        facts.measured_boots = 3U;
        facts.decision_present = true;
        CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
              COMPANION_S3_COTA_TRIAL_NO_ACTION);
        facts.decision_present = false;
        facts.measured_boots = 4U;
        CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
              COMPANION_S3_COTA_TRIAL_RECORD_FAILURE);
    }
    owner = coordinator(COMPANION_JOINT_OTA_HEALTH);
    facts.measured_boots = 2U;
    runtime = (companion_s3_cota_trial_runtime_t){0};
    CHECK(companion_s3_cota_trial_runtime_poll(&runtime, &owner, &facts) ==
          COMPANION_S3_COTA_TRIAL_RECORD_FAILURE);
}

/* SDK/NVS/peer inputs below are boundary doubles. The actual target partition
 * matcher, poll/reset/rollback callback and collector are extracted at test
 * execution time; no mirrored target control flow is maintained here. */
enum {
    ESP_OK = 0,
    ESP_ERR_FAIL = -1,
    ESP_PARTITION_TYPE_APP = 0,
    ESP_PARTITION_SUBTYPE_APP_OTA_0 = 16,
    ESP_PARTITION_SUBTYPE_APP_OTA_1 = 17,
    COMPANION_COTA_ADMISSION_BOUND = 1,
    COMPANION_COTA_READ_READY = 3
};
typedef int esp_err_t;
typedef enum {
    ESP_OTA_IMG_NEW,
    ESP_OTA_IMG_PENDING_VERIFY,
    ESP_OTA_IMG_VALID,
    ESP_OTA_IMG_INVALID
} esp_ota_img_states_t;
typedef struct {
    uint32_t address;
    uint8_t type, subtype;
} esp_partition_t;
typedef struct {
    uint32_t secure_version;
    char version[32];
} esp_app_desc_t;
typedef struct {
    char from_version[65], to_version[65];
    uint32_t bytes, security_counter, offset;
    uint8_t sha256[32];
} companion_cota_image_t;
typedef struct {
    uint32_t transaction_id, phase, source_counter[2], rollback_floor[2];
    uint8_t source_sha256[2][32];
    struct {
        uint32_t bytes;
    } package;
    struct {
        companion_cota_image_t images[2];
        uint8_t manifest_sha256[32];
    } manifest;
} companion_cota_admission_record_t;
typedef struct {
    bool present;
} companion_s3_cota_decision_snapshot_t;
typedef struct {
    bool physical_binding_released, secure_boot_facts_verified, flash_encryption_facts_verified;
} companion_s3_ota_target_facts_t;
typedef enum { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA } wifi_mode_t;
typedef struct {
    unsigned ignored;
} wifi_ap_record_t;
typedef struct {
    unsigned ignored;
} wifi_sta_list_t;
typedef struct {
    bool physical_binding_released;
} companion_s3_ov2640_target_config_t;

static companion_joint_ota_t joint_ota;
static companion_s3_cota_trial_runtime_t cota_trial_runtime;
static companion_s3_cota_session_owner_t cota_session_owner;
static companion_s3_cota_u5_rollback_owner_t cota_u5_rollback_owner;
static companion_s3_cota_u5_snapshot_owner_t cota_u5_snapshot_owner;
static companion_s3_cota_u5_health_owner_t cota_u5_health_owner;
static companion_s3_cota_admit_owner_t cota_admit_owner;
static companion_s3_cota_image_sender_t cota_image_sender;
static companion_s3_cota_u5_trial_owner_t cota_u5_trial_owner;
static bool cota_session_owner_ready, cota_file_store_ready;
static bool cota_image_sender_ready, cota_u5_trial_owner_ready;
static struct {
    bool mounted;
} sd_storage_backend;
static bool cota_u5_rollback_owner_ready, cota_rollback_candidate_phase;
static bool cota_rollback_phase_started;
static uint32_t cota_rollback_phase_started_ms;
static uint8_t cota_admission_binding[32];
static companion_s3_cota_snapshot_t cota_local_snapshot;
static struct {
    companion_s3_cota_runtime_health_t owner;
} cota_health_nvs;
static struct {
    struct {
        int backend;
        bool faulted;
    } journal;
} cota_decision_nvs;
static int cota_admission;
static bool cota_admission_revalidated, cota_decision_nvs_ready, cota_health_nvs_ready;
static bool joint_ota_write_window;
static bool cota_joint_storage_ready(void);
static companion_cota_admission_record_t admitted;
static uint32_t mock_now = 10000U;
static uint32_t mock_peer_at, mock_snapshot_at;
static unsigned restarts, rollbacks;
static bool mock_native_ok, mock_peer_ok, mock_local_ok, mock_security_ok, mock_binding_ok;
static bool mock_decision_present, mock_decision_read_ok, mock_bound, mock_power_ok;
static bool mock_admission_ok, mock_rollback_possible;
static bool mock_peer_candidate, mock_floor_ok, mock_peer_peripherals_healthy;
static unsigned peer_requests;
static uint8_t expected_operation = COMPANION_S3_COTA_OP_ROLLBACK;
static uint8_t last_payload[COMPANION_S3_COTA_PAYLOAD_BYTES];
static size_t last_payload_length;
typedef struct {
    struct {
        uint32_t floor;
    } record;
} companion_s3_cota_floor_snapshot_t;
static int cota_floor_nvs;
static bool cota_floor_ready;
static uint8_t mock_boots;
static uint32_t native_delay;
static uint32_t peer_native_delay;
static unsigned peer_identity_calls;
static const esp_partition_t partitions[2] = {{0x410000U, 0U, 16U}, {0x910000U, 0U, 17U}};
static const esp_partition_t *mock_running, *mock_boot;
static esp_ota_img_states_t states[2];
static esp_app_desc_t descriptions[2];
static uint8_t hashes[2][32];
static const char *const TAG = "test";
#define ESP_LOGI(tag, ...) ((void)(tag))
#define ESP_LOGW(tag, ...) ((void)(tag))
#define ESP_LOGE(tag, format, result) ((void)(tag), (void)(result))

static int64_t esp_timer_get_time(void) { return (int64_t)mock_now * 1000; }
static const esp_partition_t *esp_ota_get_running_partition(void) { return mock_running; }
static const esp_partition_t *esp_ota_get_boot_partition(void) { return mock_boot; }
static int esp_ota_get_partition_description(const esp_partition_t *part, esp_app_desc_t *desc) {
    *desc = descriptions[part->subtype - 16U];
    return ESP_OK;
}
static int esp_ota_get_state_partition(const esp_partition_t *part, esp_ota_img_states_t *state) {
    *state = states[part->subtype - 16U];
    return ESP_OK;
}
static bool companion_s3_cota_partition_identity(const esp_partition_t *part, uint32_t bytes,
                                                 uint8_t hash[32], uint32_t *actual) {
    (void)actual;
    CHECK(bytes == 0U || bytes == admitted.manifest.images[1].bytes);
    mock_now += native_delay;
    if (part != mock_running) {
        ++peer_identity_calls;
        mock_now += peer_native_delay;
    }
    memcpy(hash, hashes[part->subtype - 16U], 32U);
    return mock_native_ok;
}
static const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label) {
    (void)type;
    (void)label;
    return &partitions[subtype - 16];
}
static bool esp_ota_check_rollback_is_possible(void) { return mock_rollback_possible; }
static void esp_restart(void) { ++restarts; }
static int esp_ota_mark_app_invalid_rollback_and_reboot(void) {
    ++rollbacks;
    return ESP_ERR_FAIL;
}
static bool companion_cota_admission_status(const void *unused,
                                            companion_cota_admission_record_t *out) {
    (void)unused;
    *out = admitted;
    return mock_admission_ok;
}
static bool cota_health_identity(companion_s3_cota_health_identity_t *out) {
    memset(out, 0, sizeof(*out));
    out->transaction = 7U;
    memset(out->source_sha256, 0x11, 32U);
    memset(out->package_sha256, 0x22, 32U);
    memset(out->manifest_sha256, 0x33, 32U);
    return mock_admission_ok;
}
static bool mock_runtime_health_bound(const void *unused, const void *id) {
    (void)unused;
    (void)id;
    return mock_bound;
}
static bool companion_s3_cota_decision_journal_load(const void *unused,
                                                    companion_s3_cota_decision_snapshot_t *out) {
    (void)unused;
    out->present = mock_decision_present;
    return mock_decision_read_ok;
}
static bool cota_local_candidate_matches(uint32_t now) {
    (void)now;
    cota_local_snapshot.trial_attempts = mock_boots;
    return mock_running == &partitions[1] && mock_native_ok;
}
static bool cota_u5_source_health_fresh(uint32_t now, companion_s3_cota_u5_health_t *health) {
    health->healthy_mask = COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
    return !mock_peer_candidate && mock_peer_ok && (uint32_t)(now - mock_peer_at) <= 2000U &&
           (uint32_t)(now - mock_snapshot_at) <= 2000U;
}
static bool cota_u5_health_facts(uint32_t now, bool *power, bool *safe, bool *healthy) {
    const bool fresh = mock_peer_ok && (uint32_t)(now - mock_peer_at) <= 2000U &&
                       (uint32_t)(now - mock_snapshot_at) <= 2000U;
    *healthy = mock_peer_peripherals_healthy && fresh;
    *power = mock_power_ok && fresh;
    *safe = *power;
    return *healthy;
}
static bool s3_ota_target_read_facts(void *context, companion_s3_ota_target_facts_t *out) {
    (void)context;
    *out = (companion_s3_ota_target_facts_t){mock_binding_ok, mock_security_ok, mock_security_ok};
    return true;
}
static bool cota_local_healthy(uint32_t now) {
    (void)now;
    return mock_local_ok;
}
static bool companion_s3_cota_floor_nvs_snapshot(const void *unused,
                                                 companion_s3_cota_floor_snapshot_t *out) {
    (void)unused;
    out->record.floor = mock_floor_ok ? 1U : 2U;
    return mock_floor_ok;
}
static bool target_clock(void *unused, uint32_t *now) {
    (void)unused;
    *now = mock_now;
    return true;
}
static bool target_send(void *unused, const uint8_t *wire, size_t length) {
    (void)unused;
    companion_s3_cota_frame_t frame = {0};
    if (cota_session_owner.authenticated) {
        s3_cota_auth_frame_t authenticated = {0};
        CHECK(s3_cota_auth_decode(wire, length, cota_session_owner.auth_tx_key,
                                  S3_COTA_AUTH_S3_TO_U5, cota_session_owner.session,
                                  &authenticated));
        frame.operation = authenticated.operation;
        frame.payload = authenticated.payload;
        frame.payload_length = authenticated.payload_length;
    } else {
        CHECK(companion_s3_cota_decode(wire, length, &frame));
    }
    CHECK(frame.operation == expected_operation);
    last_payload_length = frame.payload_length;
    memcpy(last_payload, frame.payload, frame.payload_length);
    ++peer_requests;
    return true;
}
static bool cota_u5_candidate_health_fresh(uint32_t now, companion_s3_cota_u5_health_t *health) {
    health->healthy_mask = COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
    return mock_peer_candidate && mock_peer_ok && (uint32_t)(now - mock_peer_at) <= 2000U &&
           (uint32_t)(now - mock_snapshot_at) <= 2000U;
}
#define companion_s3_cota_runtime_health_bound mock_runtime_health_bound
#include "trial-partition.inc"
#include "trial-poll.inc"
#include "rollback-phase.inc"
#include "snapshot-stage.inc"
#undef companion_s3_cota_runtime_health_bound

static void target_reset(void) {
    memset(&admitted, 0, sizeof(admitted));
    cota_session_owner_ready = cota_file_store_ready = sd_storage_backend.mounted = true;
    expected_operation = COMPANION_S3_COTA_OP_ROLLBACK;
    mock_peer_at = mock_snapshot_at = mock_now;
    joint_ota = coordinator(COMPANION_JOINT_OTA_S3_TRIAL);
    cota_trial_runtime = (companion_s3_cota_trial_runtime_t){0};
    cota_admission_revalidated = cota_decision_nvs_ready = cota_health_nvs_ready = true;
    mock_native_ok = mock_peer_ok = mock_local_ok = mock_security_ok = mock_binding_ok = true;
    mock_admission_ok = mock_decision_read_ok = mock_bound = mock_power_ok = true;
    mock_decision_present = false;
    mock_rollback_possible = true;
    mock_peer_candidate = false;
    mock_peer_peripherals_healthy = true;
    mock_floor_ok = cota_floor_ready = cota_u5_rollback_owner_ready = true;
    cota_decision_nvs.journal.faulted = false;
    cota_rollback_phase_started = cota_rollback_candidate_phase = false;
    cota_session_owner =
        (companion_s3_cota_session_owner_t){.initialized = true,
                                            .state = COMPANION_S3_COTA_SESSION_ESTABLISHED,
                                            .legacy_session = true,
                                            .next_sequence = 2U,
                                            .config = {.clock = target_clock, .send = target_send}};
    memset(cota_session_owner.session, 0x44, 16U);
    CHECK(companion_s3_cota_u5_rollback_owner_init(&cota_u5_rollback_owner, &cota_session_owner,
                                                   1000U));
    CHECK(companion_s3_cota_u5_snapshot_owner_init(&cota_u5_snapshot_owner, &cota_session_owner,
                                                   1000U));
    CHECK(
        companion_s3_cota_u5_health_owner_init(&cota_u5_health_owner, &cota_session_owner, 1000U));
    cota_u5_snapshot_owner.sequence = 10U;
    cota_u5_health_owner.sequence = 11U;
    mock_boots = 1U;
    mock_running = &partitions[0];
    mock_boot = &partitions[1];
    native_delay = 0U;
    peer_native_delay = 0U;
    peer_identity_calls = 0U;
    states[0] = ESP_OTA_IMG_VALID;
    states[1] = ESP_OTA_IMG_NEW;
    descriptions[0] = (esp_app_desc_t){.secure_version = 1U, .version = "source"};
    descriptions[1] = (esp_app_desc_t){.secure_version = 2U, .version = "candidate"};
    admitted.transaction_id = 7U;
    admitted.phase = COMPANION_COTA_ADMISSION_BOUND;
    admitted.package.bytes = 16384U;
    admitted.manifest.images[0].offset = 8192U;
    admitted.source_counter[1] = 1U;
    admitted.rollback_floor[1] = 1U;
    admitted.manifest.images[0].bytes = 4096U;
    admitted.manifest.images[0].security_counter = 21U;
    memset(admitted.manifest.manifest_sha256, 0x33, 32U);
    memset(admitted.manifest.images[0].sha256, 0x55, 32U);
    memset(cota_admission_binding, 0x66, 32U);
    strcpy(admitted.manifest.images[1].from_version, "source");
    strcpy(admitted.manifest.images[1].to_version, "candidate");
    admitted.manifest.images[1].bytes = 4096U;
    admitted.manifest.images[1].security_counter = 2U;
    memset(admitted.source_sha256[1], 0x11, 32U);
    memset(admitted.manifest.images[1].sha256, 0x22, 32U);
    memset(hashes[0], 0x11, 32U);
    memset(hashes[1], 0x22, 32U);
    /* Snapshot/HEALTH doubles expose freshness against this test's current epoch. */
}

static void target_tests(void) {
    target_reset();
    const unsigned saves_before = saves;
    cota_trial_try_poll();
    CHECK(restarts == 1U);
    CHECK(joint_ota.record.s3_boots == 0U && saves == saves_before);
    mock_now += 1000U;
    cota_trial_try_poll();
    CHECK(restarts == 1U);
    for (unsigned fault = 0U; fault < 11U; ++fault) {
        target_reset();
        mock_now += 1000U;
        if (fault == 0U) {
            mock_decision_present = true;
        }
        if (fault == 1U) {
            mock_bound = false;
        }
        if (fault == 2U) {
            mock_decision_read_ok = false;
        }
        if (fault == 3U) {
            mock_native_ok = false;
        }
        if (fault == 4U) {
            hashes[1][0] ^= 1U;
        }
        if (fault == 5U) {
            ++descriptions[1].secure_version;
        }
        if (fault == 6U) {
            strcpy(descriptions[1].version, "wrong");
        }
        if (fault == 7U) {
            mock_binding_ok = false;
        }
        if (fault == 8U) {
            mock_power_ok = false;
        }
        if (fault == 9U) {
            mock_local_ok = false;
        }
        if (fault == 10U) {
            native_delay = 3000U;
        }
        cota_trial_try_poll();
        CHECK(restarts == 1U);
    }
    target_reset();
    mock_now += 1000U;
    mock_running = mock_boot = &partitions[1];
    states[1] = ESP_OTA_IMG_PENDING_VERIFY;
    cota_trial_try_poll();
    CHECK(joint_ota.record.s3_boots == 1U);
    mock_now += 1000U;
    cota_trial_try_poll();
    CHECK(joint_ota.record.s3_boots == 1U);
    target_reset();
    mock_now += 1000U;
    mock_running = mock_boot = &partitions[1];
    states[1] = ESP_OTA_IMG_PENDING_VERIFY;
    save_ok = false;
    cota_trial_try_poll();
    CHECK(joint_ota.faulted);
    save_ok = true;
    CHECK(restarts == 1U && rollbacks == 0U);
    target_reset();
    mock_now += 1000U;
    mock_peer_at = mock_now;
    cota_trial_try_poll();
    CHECK(restarts == 2U);
    target_reset();
    mock_now += 1000U;
    mock_peer_at = mock_now;
    joint_ota.record.stage = COMPANION_JOINT_OTA_ROLLBACK;
    mock_running = mock_boot = &partitions[1];
    states[1] = ESP_OTA_IMG_PENDING_VERIFY;
    cota_trial_try_poll();
    CHECK(rollbacks == 1U);
    mock_now += 1000U;
    mock_peer_at = mock_now;
    cota_trial_try_poll();
    CHECK(rollbacks == 1U);
    target_reset();
    mock_now += 1000U;
    mock_peer_at = mock_now;
    joint_ota.record.stage = COMPANION_JOINT_OTA_ROLLBACK;
    mock_running = mock_boot = &partitions[1];
    states[1] = ESP_OTA_IMG_PENDING_VERIFY;
    mock_decision_present = true;
    cota_trial_try_poll();
    CHECK(rollbacks == 1U);
    target_reset();
    mock_now += 1000U;
    mock_running = mock_boot = &partitions[1];
    states[1] = ESP_OTA_IMG_PENDING_VERIFY;
    joint_ota.record.stage = COMPANION_JOINT_OTA_HEALTH;
    joint_ota.record.s3_boots = 1U;
    joint_ota.health_active = true;
    mock_boots = 2U;
    cota_trial_try_poll();
    CHECK(joint_ota.record.stage == COMPANION_JOINT_OTA_HEALTH);
    CHECK(joint_ota.record.s3_boots == 2U && !joint_ota.health_active);
    mock_now += 1000U;
    mock_boots = 4U;
    cota_trial_try_poll();
    CHECK(joint_ota.record.stage == COMPANION_JOINT_OTA_ROLLBACK);
    CHECK(rollbacks == 1U && restarts == 2U);
    /* Non-running candidate verification (~1.5 s on hardware) must defer while a
     * UART operation is in flight, record last_poll_ms after scanning, and reuse
     * the immutable slot hash on the follow-up poll once health refreshes. */
    target_reset();
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now - 600U;
    peer_native_delay = 1550U;
    cota_session_owner.state = COMPANION_S3_COTA_SESSION_WAIT_OPERATION;
    cota_trial_try_poll();
    CHECK(peer_identity_calls == 0U && restarts == 2U);
    cota_session_owner.state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
    cota_trial_try_poll();
    CHECK(peer_identity_calls == 1U && restarts == 2U);
    /* Still within 1000 ms after scan completion: throttled so health can refresh. */
    mock_now += 500U;
    mock_peer_at = mock_snapshot_at = mock_now;
    cota_trial_try_poll();
    CHECK(peer_identity_calls == 1U && restarts == 2U);
    /* Live OTA state invalidation still rejects even after cache hit. */
    mock_now += 500U;
    mock_peer_at = mock_snapshot_at = mock_now;
    states[1] = ESP_OTA_IMG_INVALID;
    cota_trial_try_poll();
    CHECK(peer_identity_calls == 1U && restarts == 2U);
    /* Restore valid NEW state -> re-verifies once, then follow-up hits cache and restarts. */
    states[1] = ESP_OTA_IMG_NEW;
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now - 600U;
    cota_trial_try_poll();
    CHECK(peer_identity_calls == 2U && restarts == 2U);
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    cota_trial_try_poll();
    CHECK(peer_identity_calls == 2U && restarts == 3U);
}

static void paired_target_tests(void) {
    const unsigned prior_rollbacks = rollbacks, prior_restarts = restarts;
    const unsigned prior_requests = peer_requests;
    for (unsigned fault = 0U; fault < 13U; ++fault) {
        target_reset();
        mock_now += 1000U;
        mock_peer_at = mock_snapshot_at = mock_now;
        mock_running = mock_boot = &partitions[1];
        states[1] = ESP_OTA_IMG_PENDING_VERIFY;
        mock_peer_candidate = true;
        joint_ota.record.stage = COMPANION_JOINT_OTA_ROLLBACK;
        switch (fault) {
        case 0U:
            mock_decision_present = true;
            break;
        case 1U:
            cota_decision_nvs.journal.faulted = true;
            break;
        case 2U:
            mock_floor_ok = false;
            break;
        case 3U:
            mock_rollback_possible = false;
            break;
        case 4U:
            hashes[0][0] ^= 1U;
            break;
        case 5U:
            mock_security_ok = false;
            break;
        case 6U:
            mock_binding_ok = false;
            break;
        case 7U:
            mock_power_ok = false;
            break;
        case 8U:
            mock_peer_at -= 2001U;
            break;
        case 9U:
            mock_snapshot_at -= 2001U;
            break;
        case 10U:
            states[1] = ESP_OTA_IMG_VALID;
            break;
        case 11U:
            joint_ota.record.stage = COMPANION_JOINT_OTA_HEALTH;
            break;
        case 12U:
            states[1] = ESP_OTA_IMG_NEW;
            break;
        }
        cota_trial_try_poll();
        CHECK(peer_requests == prior_requests && rollbacks == prior_rollbacks);
    }
    target_reset();
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    mock_running = mock_boot = &partitions[1];
    states[1] = ESP_OTA_IMG_PENDING_VERIFY;
    mock_peer_candidate = true;
    mock_peer_peripherals_healthy = false;
    joint_ota.record.stage = COMPANION_JOINT_OTA_ROLLBACK;
    cota_trial_try_poll();
    CHECK(peer_requests == prior_requests + 1U && cota_u5_rollback_owner.pending);
    CHECK(rollbacks == prior_rollbacks && restarts == prior_restarts);
    CHECK(memcmp(cota_u5_rollback_owner.identity.admission_sha256, cota_admission_binding, 32U) ==
          0);
    cota_u5_rollback_owner.pending = false;
    cota_u5_rollback_owner.response_state = 1U;
    cota_u5_rollback_owner.acknowledged_at_ms = mock_now;
    memcpy(cota_u5_rollback_owner.reset_session, cota_session_owner.session, 16U);
    cota_session_owner.state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
    cota_session_owner.legacy_session = true;
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    mock_peer_candidate = false;
    mock_peer_peripherals_healthy = true;
    cota_trial_try_poll();
    CHECK(rollbacks == prior_rollbacks);
    cota_rollback_peer_phase_poll(mock_now + 4000U);
    CHECK(companion_s3_cota_session_owner_needs_recovery(&cota_session_owner));
    companion_s3_cota_u5_rollback_owner_invalidate(&cota_u5_rollback_owner);
    cota_session_owner.state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
    cota_session_owner.legacy_session = true;
    cota_session_owner.session[0] ^= 1U;
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    mock_peer_peripherals_healthy = false;
    cota_trial_try_poll();
    CHECK(rollbacks == prior_rollbacks);
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    mock_peer_peripherals_healthy = true;
    cota_trial_try_poll();
    CHECK(rollbacks == prior_rollbacks + 1U);
    mock_now += 1000U;
    cota_trial_try_poll();
    CHECK(rollbacks == prior_rollbacks + 1U);
    target_reset();
    mock_now += 1000U;
    mock_running = mock_boot = &partitions[0];
    joint_ota.record.stage = COMPANION_JOINT_OTA_ROLLBACK;
    cota_trial_try_poll();
    CHECK(joint_ota.record.stage == COMPANION_JOINT_OTA_REVERTED);
    CHECK(rollbacks == prior_rollbacks + 1U && restarts == prior_restarts);
    target_reset();
    joint_ota.record.stage = COMPANION_JOINT_OTA_ROLLBACK;
    cota_u5_snapshot_owner.requested = true;
    cota_rollback_peer_phase_poll(mock_now);
    cota_rollback_peer_phase_poll(mock_now + 2999U);
    CHECK(!cota_rollback_candidate_phase);
    cota_u5_snapshot_owner.pending = true;
    cota_rollback_peer_phase_poll(mock_now + 3000U);
    CHECK(!cota_rollback_candidate_phase);
    cota_u5_snapshot_owner.pending = false;
    cota_rollback_peer_phase_poll(mock_now + 3000U);
    CHECK(cota_rollback_candidate_phase && !cota_u5_snapshot_owner.requested);
    cota_u5_snapshot_owner.requested = true;
    cota_u5_snapshot_owner.valid = true;
    cota_rollback_peer_phase_poll(mock_now + 6000U);
    CHECK(cota_rollback_candidate_phase);
    cota_u5_snapshot_owner.valid = false;
    cota_rollback_peer_phase_poll(mock_now + 6000U);
    CHECK(!cota_rollback_candidate_phase);
    joint_ota.record.stage = COMPANION_JOINT_OTA_HEALTH;
    cota_rollback_peer_phase_poll(mock_now + 6001U);
    CHECK(!cota_rollback_phase_started && !cota_rollback_candidate_phase);
}

static uint32_t cota_local_health_last_sample_ms, cota_runtime_step_observed_ms;
static bool cota_local_health_sampled, cota_runtime_step_observed;
static struct {
    int state, reader;
    uint32_t transaction;
    uint8_t session[COMPANION_S3_COTA_SESSION_BYTES];
} cota_read_service;
static bool cota_admit_selection_ready, cota_u5_durable_state_session_known;
static uint32_t cota_u5_durable_preinstall_transaction;
static uint8_t cota_u5_durable_state_session[COMPANION_S3_COTA_SESSION_BYTES];
static bool mock_journals_match;
static bool cota_u5_durable_state_matches_journal(void) { return mock_journals_match; }
#include "bytes-nonzero.inc"
#include "joint-storage.inc"
#include "install-session.inc"
#include "durable-admission.inc"
#include "trial-admission.inc"
#include "image-start.inc"
#include "trial-requery.inc"

static unsigned image_reads;
static uint32_t image_read_offset;
static bool recovery_image_read(void *unused, uint32_t offset, uint8_t *out, size_t length) {
    (void)unused;
    ++image_reads;
    image_read_offset = offset;
    CHECK(offset >= admitted.manifest.images[0].offset);
    CHECK(offset <= admitted.package.bytes && length <= admitted.package.bytes - offset);
    memset(out, 0x5a, length);
    return true;
}

static void recovery_reset(companion_joint_ota_stage_t stage) {
    target_reset();
    joint_ota.record.stage = stage;
    cota_session_owner.authenticated = true;
    cota_session_owner.legacy_session = false;
    memset(cota_session_owner.auth_tx_key, 0x71, 32U);
    memset(cota_session_owner.auth_rx_key, 0x72, 32U);
    cota_admit_owner = (companion_s3_cota_admit_owner_t){.initialized = true,
                                                         .state = COMPANION_S3_COTA_ADMIT_RECOVERY};
    cota_read_service.state = COMPANION_COTA_READ_READY;
    cota_read_service.transaction = joint_ota.record.transaction_id;
    memcpy(cota_read_service.session, cota_session_owner.session, 16U);
    memcpy(cota_u5_durable_state_session, cota_session_owner.session, 16U);
    cota_u5_durable_preinstall_transaction = 0U;
    mock_journals_match = cota_admit_selection_ready = true;
    cota_u5_durable_state_session_known = true;
    const companion_s3_cota_image_sender_config_t image_config = {
        .session = &cota_session_owner, .read = recovery_image_read, .timeout_ms = 1000U};
    cota_image_sender_ready =
        companion_s3_cota_image_sender_init(&cota_image_sender, &image_config);
    CHECK(cota_image_sender_ready);
    const companion_s3_cota_u5_trial_config_t trial_config = {.session = &cota_session_owner,
                                                              .timeout_ms = 1000U};
    cota_u5_trial_owner_ready =
        companion_s3_cota_u5_trial_owner_init(&cota_u5_trial_owner, &trial_config);
    CHECK(cota_u5_trial_owner_ready);
    expected_operation = stage == COMPANION_JOINT_OTA_U5_TRANSFER ? COMPANION_S3_COTA_OP_IMAGE_BEGIN
                                                                  : COMPANION_S3_COTA_OP_TRIAL;
    peer_requests = image_reads = 0U;
    last_payload_length = 0U;
}

static void recovery_response(uint8_t flags, const uint8_t *payload, size_t payload_length) {
    companion_s3_cota_frame_t request = {0};
    CHECK(companion_s3_cota_decode(cota_session_owner.request, cota_session_owner.request_length,
                                   &request));
    s3_cota_auth_frame_t response = {.operation = request.operation,
                                     .flags = flags,
                                     .transaction = request.transaction,
                                     .sequence = request.sequence,
                                     .payload = payload,
                                     .payload_length = payload_length};
    memcpy(response.session, request.session, 16U);
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    const size_t length = s3_cota_auth_encode(&response, cota_session_owner.auth_rx_key,
                                              S3_COTA_AUTH_U5_TO_S3, wire, sizeof(wire));
    CHECK(length != 0U);
    CHECK(companion_s3_cota_session_owner_receive(&cota_session_owner, wire, length));
}

static void image_recovery_tests(void) {
    for (unsigned recovering = 0U; recovering < 2U; ++recovering) {
        recovery_reset(COMPANION_JOINT_OTA_U5_TRANSFER);
        if (recovering != 0U) {
            companion_s3_cota_image_sender_invalidate(&cota_image_sender);
            CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY);
        }
        cota_image_sender_try_start();
        CHECK(peer_requests == 1U);
        CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING);
        CHECK(cota_image_sender.transaction == admitted.transaction_id);
        CHECK(cota_image_sender.image_offset == admitted.manifest.images[0].offset);
        cota_image_sender_try_start();
        CHECK(peer_requests == 1U);
    }

    recovery_reset(COMPANION_JOINT_OTA_U5_TRANSFER);
    cota_image_sender_try_start();
    CHECK(peer_requests == 1U);
    cota_image_sender.committed_bytes = 3072U;
    cota_image_sender.pending_offset = 3072U;
    cota_image_sender.pending_bytes = 496U;
    companion_s3_cota_image_sender_invalidate(&cota_image_sender);
    cota_session_owner.state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
    ++cota_session_owner.session[0];
    memcpy(cota_read_service.session, cota_session_owner.session, 16U);
    memcpy(cota_u5_durable_state_session, cota_session_owner.session, 16U);
    cota_image_sender_try_start();
    CHECK(peer_requests == 2U);
    CHECK(cota_image_sender.committed_bytes == 0U);
    CHECK(cota_image_sender.pending_bytes == 0U);
    if (cota_image_sender.state != COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING) {
        return;
    }
    uint8_t response[COMPANION_S3_COTA_IMAGE_RESPONSE_BYTES] = {0};
    memcpy(response, "CBR1", 4U);
    response[4] = COMPANION_S3_COTA_IMAGE_ACTION_START;
    response[5] = 2U;
    response[9] = 16U;
    response[13] = 4U;
    memcpy(response + 16U, admitted.manifest.images[0].sha256, 32U);
    recovery_response(1U, response, sizeof(response));
    expected_operation = COMPANION_S3_COTA_OP_IMAGE_WRITE;
    CHECK(companion_s3_cota_image_sender_poll(&cota_image_sender));
    CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_WRITE_PENDING);
    CHECK(cota_image_sender.committed_bytes == 1024U);
    CHECK(image_reads == 1U);
    CHECK(image_read_offset == admitted.manifest.images[0].offset + 1024U);
    CHECK(last_payload_length ==
          COMPANION_S3_COTA_IMAGE_WRITE_HEADER_BYTES + COMPANION_S3_COTA_IMAGE_WRITE_MAX_BYTES);
    CHECK(last_payload[4] == 0U && last_payload[5] == 4U);
}

static void trial_recovery_tests(void) {
    recovery_reset(COMPANION_JOINT_OTA_U5_TRIAL);
    cota_u5_trial_try_requery();
    CHECK(peer_requests == 1U);
    CHECK(cota_u5_trial_owner.state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING);
    CHECK(cota_u5_trial_owner.transaction == admitted.transaction_id);
    CHECK(last_payload_length == COMPANION_S3_COTA_U5_TRIAL_IDENTITY_BYTES);
    CHECK(memcmp(last_payload + 16U, admitted.manifest.manifest_sha256, 32U) == 0);
    CHECK(memcmp(last_payload + 48U, cota_admission_binding, 32U) == 0);
    CHECK(memcmp(last_payload + 80U, admitted.manifest.images[0].sha256, 32U) == 0);
    cota_u5_trial_try_requery();
    CHECK(peer_requests == 1U);
    if (cota_u5_trial_owner.state != COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING) {
        return;
    }
    uint8_t response[COMPANION_S3_COTA_U5_TRIAL_RESPONSE_BYTES] = {0};
    memcpy(response, "CTR1", 4U);
    response[4] = response[5] = 1U;
    response[6] = 3U;
    response[9] = response[13] = 16U;
    memcpy(response + 16U, admitted.manifest.images[0].sha256, 32U);
    recovery_response(1U, response, sizeof(response));
    CHECK(companion_s3_cota_u5_trial_owner_poll(&cota_u5_trial_owner));
    CHECK(cota_u5_trial_owner.state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_ACKED);
    companion_s3_cota_u5_trial_owner_invalidate(&cota_u5_trial_owner);
    cota_u5_trial_try_requery();
    CHECK(peer_requests == 1U);
    CHECK(cota_u5_trial_owner.state == COMPANION_S3_COTA_U5_TRIAL_RECOVERY);
    ++cota_session_owner.session[0];
    memcpy(cota_read_service.session, cota_session_owner.session, 16U);
    memcpy(cota_u5_durable_state_session, cota_session_owner.session, 16U);
    cota_u5_trial_try_requery();
    CHECK(peer_requests == 2U);
    CHECK(cota_u5_trial_owner.state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING);
}

static void recovery_gate_tests(void) {
    const companion_joint_ota_stage_t stages[] = {COMPANION_JOINT_OTA_U5_TRANSFER,
                                                  COMPANION_JOINT_OTA_U5_TRIAL};
    for (size_t stage = 0U; stage < sizeof(stages) / sizeof(stages[0]); ++stage) {
        for (unsigned gate = 0U; gate < 28U; ++gate) {
            recovery_reset(stages[stage]);
            cota_admit_owner.state = COMPANION_S3_COTA_ADMIT_VERIFIED;
            switch (gate) {
            case 0:
                joint_ota.initialized = false;
                break;
            case 1:
                joint_ota.faulted = true;
                break;
            case 2:
                joint_ota.record.stage = COMPANION_JOINT_OTA_VERIFIED;
                break;
            case 3:
                cota_admission_revalidated = false;
                break;
            case 4:
                cota_admit_selection_ready = false;
                break;
            case 5:
                cota_file_store_ready = false;
                break;
            case 6:
                sd_storage_backend.mounted = false;
                break;
            case 7:
                cota_session_owner_ready = false;
                break;
            case 8:
                cota_session_owner.authenticated = false;
                break;
            case 9:
                cota_session_owner.legacy_session = true;
                break;
            case 10:
                cota_session_owner.state = COMPANION_S3_COTA_SESSION_WAIT_OPERATION;
                break;
            case 11:
                cota_read_service.state = 0;
                break;
            case 12:
                ++cota_read_service.transaction;
                break;
            case 13:
                ++cota_read_service.session[0];
                break;
            case 14:
                cota_u5_durable_state_session_known = false;
                break;
            case 15:
                ++cota_u5_durable_state_session[0];
                break;
            case 16:
                mock_journals_match = false;
                break;
            case 17:
                mock_admission_ok = false;
                break;
            case 18:
                admitted.phase = 0U;
                break;
            case 19:
                ++admitted.transaction_id;
                break;
            case 20:
                ++admitted.manifest.manifest_sha256[0];
                break;
            case 21:
                memset(cota_admission_binding, 0, 32U);
                break;
            case 22:
                memset(admitted.manifest.images[0].sha256, 0, 32U);
                break;
            case 23:
                admitted.manifest.images[0].bytes = 0U;
                break;
            case 24:
                admitted.manifest.images[0].security_counter = 0U;
                break;
            case 25:
                cota_image_sender_ready = cota_u5_trial_owner_ready = false;
                break;
            case 26:
                cota_image_sender.state = COMPANION_S3_COTA_IMAGE_SENDER_FAULT;
                cota_u5_trial_owner.state = COMPANION_S3_COTA_U5_TRIAL_FAULT;
                break;
            default:
                cota_image_sender.state = COMPANION_S3_COTA_IMAGE_SENDER_READY;
                cota_u5_trial_owner.state = COMPANION_S3_COTA_U5_TRIAL_ARMED;
                break;
            }
            if (stage == 0U) {
                cota_image_sender_try_start();
            } else {
                cota_u5_trial_try_requery();
            }
            CHECK(peer_requests == 0U);
        }
    }
    for (unsigned field = 0U; field < 7U; ++field) {
        recovery_reset(COMPANION_JOINT_OTA_U5_TRIAL);
        cota_admit_owner.state = COMPANION_S3_COTA_ADMIT_VERIFIED;
        const companion_s3_cota_u5_trial_identity_t identity = {
            .image_bytes = admitted.manifest.images[0].bytes,
            .security_counter = admitted.manifest.images[0].security_counter};
        cota_u5_trial_owner.identity = identity;
        memcpy(cota_u5_trial_owner.identity.manifest_sha256, admitted.manifest.manifest_sha256,
               32U);
        memcpy(cota_u5_trial_owner.identity.admission_sha256, cota_admission_binding, 32U);
        memcpy(cota_u5_trial_owner.identity.image_sha256, admitted.manifest.images[0].sha256, 32U);
        cota_u5_trial_owner.transaction = admitted.transaction_id;
        cota_u5_trial_owner.bound = true;
        cota_u5_trial_owner.state = COMPANION_S3_COTA_U5_TRIAL_RECOVERY;
        switch (field) {
        case 0:
            ++cota_u5_trial_owner.transaction;
            break;
        case 1:
            ++cota_u5_trial_owner.identity.image_bytes;
            break;
        case 2:
            ++cota_u5_trial_owner.identity.security_counter;
            break;
        case 3:
            ++cota_u5_trial_owner.identity.manifest_sha256[0];
            break;
        case 4:
            ++cota_u5_trial_owner.identity.admission_sha256[0];
            break;
        case 5:
            ++cota_u5_trial_owner.identity.image_sha256[0];
            break;
        default:
            cota_u5_trial_owner.bound = false;
            break;
        }
        cota_u5_trial_try_requery();
        CHECK(peer_requests == 0U);
    }
}

static void recovery_image_response(const char marker[4], uint8_t state, uint32_t committed) {
    uint8_t payload[COMPANION_S3_COTA_IMAGE_RESPONSE_BYTES] = {0};
    const uint32_t image_bytes = admitted.manifest.images[0].bytes;
    memcpy(payload, marker, 4U);
    payload[4] = COMPANION_S3_COTA_IMAGE_ACTION_START;
    payload[5] = state;
    for (unsigned index = 0U; index < 4U; ++index) {
        payload[8U + index] = (uint8_t)(image_bytes >> (index * 8U));
        payload[12U + index] = (uint8_t)(committed >> (index * 8U));
    }
    memcpy(payload + 16U, admitted.manifest.images[0].sha256, 32U);
    recovery_response(1U, payload, sizeof(payload));
}

static void recovery_restore_session(void) {
    CHECK(companion_s3_cota_session_owner_needs_recovery(&cota_session_owner));
    cota_session_owner.state = COMPANION_S3_COTA_SESSION_ESTABLISHED;
    cota_session_owner.authenticated = true;
    cota_session_owner.legacy_session = false;
    cota_session_owner.next_sequence = 1U;
    memset(cota_session_owner.session, 0x6b, sizeof(cota_session_owner.session));
    memset(cota_session_owner.auth_tx_key, 0x73, sizeof(cota_session_owner.auth_tx_key));
    memset(cota_session_owner.auth_rx_key, 0x74, sizeof(cota_session_owner.auth_rx_key));
    memcpy(cota_read_service.session, cota_session_owner.session, 16U);
    memcpy(cota_u5_durable_state_session, cota_session_owner.session, 16U);
}

static void transient_image_error_tests(void) {
    for (unsigned phase = 0U; phase < 3U; ++phase) {
        for (uint8_t error = 3U; error <= 6U; ++error) {
            recovery_reset(COMPANION_JOINT_OTA_U5_TRANSFER);
            cota_image_sender_try_start();
            uint32_t committed = 0U;
            if (phase != 0U) {
                committed = phase == 1U ? 1024U : admitted.manifest.images[0].bytes;
                expected_operation = phase == 1U ? COMPANION_S3_COTA_OP_IMAGE_WRITE
                                                 : COMPANION_S3_COTA_OP_IMAGE_FINISH;
                recovery_image_response("CBR1", phase == 1U ? 2U : 3U, committed);
                CHECK(companion_s3_cota_image_sender_poll(&cota_image_sender));
            }
            const unsigned requests_before_error = peer_requests;
            const uint8_t payload[2] = {error, 0U};
            recovery_response(3U, payload, sizeof(payload));
            CHECK(!companion_s3_cota_image_sender_poll(&cota_image_sender));
            CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_RECOVERY);
            CHECK(cota_image_sender.error == error);
            CHECK(cota_image_sender.committed_bytes == committed);
            CHECK(companion_s3_cota_session_owner_needs_recovery(&cota_session_owner));
            cota_image_sender_try_start();
            CHECK(peer_requests == requests_before_error);
            if (!companion_s3_cota_session_owner_needs_recovery(&cota_session_owner)) {
                continue;
            }
            recovery_restore_session();
            cota_admission_revalidated = false;
            cota_image_sender_try_start();
            CHECK(peer_requests == requests_before_error);
            cota_admission_revalidated = true;
            expected_operation = COMPANION_S3_COTA_OP_IMAGE_BEGIN;
            cota_image_sender_try_start();
            CHECK(peer_requests == requests_before_error + 1U);
            CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_BEGIN_PENDING);
            CHECK(cota_image_sender.committed_bytes == 0U);
            CHECK(cota_image_sender.error == 0U);
            expected_operation =
                phase == 2U ? COMPANION_S3_COTA_OP_IMAGE_FINISH : COMPANION_S3_COTA_OP_IMAGE_WRITE;
            const uint32_t resumed = phase == 2U ? admitted.manifest.images[0].bytes : 2048U;
            recovery_image_response("CBR1", phase == 2U ? 3U : 2U, resumed);
            CHECK(companion_s3_cota_image_sender_poll(&cota_image_sender));
            CHECK(cota_image_sender.committed_bytes == resumed);
            if (phase == 2U) {
                recovery_image_response("CFR1", 2U, resumed);
                CHECK(companion_s3_cota_image_sender_poll(&cota_image_sender));
                CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_READY);
            } else {
                CHECK(cota_image_sender.state == COMPANION_S3_COTA_IMAGE_SENDER_WRITE_PENDING);
                CHECK(image_read_offset == admitted.manifest.images[0].offset + resumed);
            }
        }
    }
}

static void trial_error_tests(void) {
    const uint8_t errors[][3] = {
        {1U, 0U, 0U}, {2U, 0U, 0U},  {3U, 0U, 0U}, {4U, 0U, 0U},  {5U, 0U, 0U},  {6U, 0U, 0U},
        {7U, 0U, 0U}, {8U, 0U, 0U},  {9U, 0U, 0U}, {10U, 0U, 0U}, {11U, 0U, 0U}, {12U, 0U, 0U},
        {0U, 0U, 0U}, {13U, 0U, 0U}, {3U, 1U, 0U}, {3U, 0U, 0U},  {3U, 0U, 0U},
    };
    for (size_t index = 0U; index < sizeof(errors) / sizeof(errors[0]); ++index) {
        recovery_reset(COMPANION_JOINT_OTA_U5_TRIAL);
        cota_u5_trial_try_requery();
        const size_t length = index == 15U ? 1U : (index == 16U ? 3U : 2U);
        recovery_response(3U, errors[index], length);
        CHECK(!companion_s3_cota_u5_trial_owner_poll(&cota_u5_trial_owner));
        const bool transient = index >= 2U && index <= 5U;
        CHECK(cota_u5_trial_owner.state ==
              (transient ? COMPANION_S3_COTA_U5_TRIAL_RECOVERY : COMPANION_S3_COTA_U5_TRIAL_FAULT));
        CHECK(cota_u5_trial_owner.error == (index < 12U ? errors[index][0] : 0U));
        CHECK(companion_s3_cota_session_owner_needs_recovery(&cota_session_owner) == transient);
        cota_u5_trial_try_requery();
        CHECK(peer_requests == 1U);
        if (!transient || !companion_s3_cota_session_owner_needs_recovery(&cota_session_owner)) {
            continue;
        }
        recovery_restore_session();
        cota_u5_trial_try_requery();
        CHECK(peer_requests == 2U);
        CHECK(cota_u5_trial_owner.state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_PENDING);
        CHECK(cota_u5_trial_owner.error == 0U);
        uint8_t payload[COMPANION_S3_COTA_U5_TRIAL_RESPONSE_BYTES] = {0};
        memcpy(payload, "CTR1", 4U);
        payload[4] = payload[5] = 1U;
        payload[6] = 3U;
        payload[9] = payload[13] = 16U;
        memcpy(payload + 16U, admitted.manifest.images[0].sha256, 32U);
        recovery_response(1U, payload, sizeof(payload));
        CHECK(companion_s3_cota_u5_trial_owner_poll(&cota_u5_trial_owner));
        CHECK(cota_u5_trial_owner.state == COMPANION_S3_COTA_U5_TRIAL_REQUERY_ACKED);
    }
}

static void trial_admission_tests(void) {
    target_reset();
    cota_session_owner.authenticated = true;
    cota_session_owner.legacy_session = false;
    cota_read_service.state = COMPANION_COTA_READ_READY;
    cota_read_service.transaction = cota_u5_durable_preinstall_transaction =
        joint_ota.record.transaction_id;
    memcpy(cota_read_service.session, cota_session_owner.session, 16U);
    memcpy(cota_u5_durable_state_session, cota_session_owner.session, 16U);
    mock_journals_match = cota_admit_selection_ready = true;
    cota_u5_durable_state_session_known = true;
    CHECK(cota_trial_admission_current());
    ++cota_read_service.transaction;
    CHECK(!cota_trial_admission_current());
    --cota_read_service.transaction;
    ++cota_u5_durable_preinstall_transaction;
    CHECK(!cota_trial_admission_current());
    --cota_u5_durable_preinstall_transaction;
    ++cota_u5_durable_state_session[0];
    CHECK(!cota_trial_admission_current());
    --cota_u5_durable_state_session[0];
    bool *const gates[] = {&mock_journals_match, &cota_session_owner.authenticated,
                           &cota_admit_selection_ready, &cota_u5_durable_state_session_known,
                           &cota_file_store_ready};
    for (size_t i = 0U; i < sizeof(gates) / sizeof(gates[0]); ++i) {
        *gates[i] = false;
        CHECK(!cota_trial_admission_current());
        *gates[i] = true;
    }
    CHECK(cota_trial_admission_current());
}
static struct {
    bool initialized;
    companion_s3_camera_target_backend_t camera;
} camera_perception_target;
static struct {
    atomic_uint_least32_t rx_health_event, tx_health_event;
} i2s_audio_backend;
static bool camera_released, audio_released, sd_read_ok, wifi_status_ok;
static bool companion_s3_cota_health_nvs_open(void *unused) {
    (void)unused;
    return true;
}
static bool companion_s3_ov2640_target_config_get(companion_s3_ov2640_target_config_t *config) {
    config->physical_binding_released = camera_released;
    return true;
}
static bool companion_s3_i2s_audio_backend_physical_binding_released(void) {
    return audio_released;
}
static bool companion_cota_file_read(void *unused, uint32_t offset, uint8_t *out, size_t bytes) {
    (void)unused;
    (void)offset;
    (void)out;
    (void)bytes;
    return sd_read_ok;
}
static int esp_wifi_get_mode(wifi_mode_t *mode) {
    *mode = WIFI_MODE_APSTA;
    return ESP_OK;
}
static int esp_wifi_sta_get_ap_info(wifi_ap_record_t *unused) {
    (void)unused;
    return wifi_status_ok ? ESP_OK : ESP_ERR_FAIL;
}
static int esp_wifi_ap_get_sta_list(wifi_sta_list_t *unused) {
    (void)unused;
    return wifi_status_ok ? ESP_OK : ESP_ERR_FAIL;
}
#include "health-event.inc"
#include "health-collector.inc"
#include "health-events-fresh.inc"
#define cota_local_healthy actual_local_healthy
#include "health-consumer.inc"
#undef cota_local_healthy

static void collector_fresh_events(void) {
    mock_peer_ok = true;
    mock_peer_at = mock_snapshot_at = cota_runtime_step_observed_ms = mock_now;
    cota_runtime_step_observed = true;
    atomic_store(&camera_perception_target.camera.capture_health_event, mock_now | 1U);
    atomic_store(&i2s_audio_backend.rx_health_event, mock_now | 1U);
    atomic_store(&i2s_audio_backend.tx_health_event, mock_now | 1U);
}

static void collector_tests(void) {
    target_reset();
    cota_health_nvs.owner = (companion_s3_cota_runtime_health_t){.initialized = true};
    cota_local_health_sampled = false;
    cota_runtime_step_observed = true;
    cota_runtime_step_observed_ms = mock_now;
    sd_storage_backend.mounted = sd_read_ok = wifi_status_ok = true;
    cota_read_service.state = COMPANION_COTA_READ_READY;
    camera_released = audio_released = true;
    camera_perception_target.initialized = true;
    atomic_init(&camera_perception_target.camera.capture_health_event, 0U);
    atomic_init(&i2s_audio_backend.rx_health_event, 0U);
    atomic_init(&i2s_audio_backend.tx_health_event, 0U);
    cota_local_health_try_poll(mock_now);
    const uint32_t optional = COMPANION_S3_COTA_LOCAL_HEALTH_CAMERA |
                              COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_RX |
                              COMPANION_S3_COTA_LOCAL_HEALTH_AUDIO_TX;
    CHECK((cota_health_nvs.owner.available_mask & optional) == optional);
    CHECK((cota_health_nvs.owner.healthy_mask & optional) == 0U);
    CHECK(cota_health_nvs.owner.healthy_mask == COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED);
    /* Successful init flags are still insufficient; fresh actual I/O is required. */
    mock_now += 1000U;
    collector_fresh_events();
    cota_local_health_try_poll(mock_now);
    CHECK((cota_health_nvs.owner.healthy_mask & optional) == optional);
    mock_now += 3000U;
    mock_peer_at = mock_snapshot_at = cota_runtime_step_observed_ms = mock_now;
    cota_local_health_try_poll(mock_now);
    CHECK((cota_health_nvs.owner.healthy_mask & optional) == 0U);
    CHECK(cota_health_event_fresh((mock_now - 2000U) | 1U, mock_now));
    CHECK(!cota_health_event_fresh((mock_now - 2002U) | 1U, mock_now));
    CHECK(!cota_health_event_fresh(mock_now & ~1U, mock_now));
    CHECK(!cota_health_event_fresh((mock_now + 1000U) | 1U, mock_now));
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    sd_read_ok = wifi_status_ok = false;
    cota_runtime_step_observed = false;
    cota_local_health_try_poll(mock_now);
    CHECK((cota_health_nvs.owner.healthy_mask &
           (COMPANION_S3_COTA_LOCAL_HEALTH_RUNTIME | COMPANION_S3_COTA_LOCAL_HEALTH_STORAGE |
            COMPANION_S3_COTA_LOCAL_HEALTH_WIFI)) == 0U);
    /* A failed hardware callback cannot masquerade as a successful fresh event. */
    mock_now += 1000U;
    mock_peer_at = mock_snapshot_at = mock_now;
    atomic_store(&i2s_audio_backend.rx_health_event, mock_now & ~1U);
    atomic_store(&i2s_audio_backend.tx_health_event, mock_now & ~1U);
    cota_local_health_try_poll(mock_now);
    CHECK((cota_health_nvs.owner.healthy_mask & optional) == 0U);
    /* Exercise the actual consumer: polling a nearly expired observation
     * cannot give it a new two-second lifetime, including either peer owner. */
    companion_s3_cota_health_identity_t identity;
    CHECK(cota_health_identity(&identity));
    cota_health_nvs.owner.baseline = (companion_s3_cota_health_baseline_t){
        .identity = identity,
        .required_mask = optional | COMPANION_S3_COTA_LOCAL_HEALTH_REQUIRED,
        .present = true};
    sd_read_ok = wifi_status_ok = true;
    for (unsigned event = 0U; event < 6U; ++event) {
        mock_now += 1000U;
        collector_fresh_events();
        switch (event) {
        case 0:
            atomic_store(&camera_perception_target.camera.capture_health_event,
                         (mock_now - 1998U) | 1U);
            break;
        case 1:
            atomic_store(&i2s_audio_backend.rx_health_event, (mock_now - 1998U) | 1U);
            break;
        case 2:
            atomic_store(&i2s_audio_backend.tx_health_event, (mock_now - 1998U) | 1U);
            break;
        case 3:
            cota_runtime_step_observed_ms = mock_now - 1998U;
            break;
        case 4:
            mock_peer_at = mock_now - 1998U;
            break;
        default:
            mock_snapshot_at = mock_now - 1998U;
            break;
        }
        cota_local_health_try_poll(mock_now);
        CHECK(actual_local_healthy(mock_now));
        CHECK(actual_local_healthy(mock_now + 2U));
        CHECK(companion_s3_cota_runtime_health_healthy(&cota_health_nvs.owner, &identity,
                                                       mock_now + 3U));
        CHECK(actual_local_healthy(mock_now + 3U) == (event < 3U));
    }
    /* A failed operation between collector polls revokes success immediately. */
    for (unsigned event = 0U; event < 5U; ++event) {
        mock_now += 1000U;
        collector_fresh_events();
        cota_local_health_try_poll(mock_now);
        CHECK(actual_local_healthy(mock_now));
        switch (event) {
        case 0:
            atomic_store(&camera_perception_target.camera.capture_health_event, mock_now & ~1U);
            break;
        case 1:
            atomic_store(&i2s_audio_backend.rx_health_event, mock_now & ~1U);
            break;
        case 2:
            atomic_store(&i2s_audio_backend.tx_health_event, mock_now & ~1U);
            break;
        case 3:
            cota_runtime_step_observed = false;
            break;
        default:
            mock_peer_ok = false;
            break;
        }
        CHECK(
            companion_s3_cota_runtime_health_healthy(&cota_health_nvs.owner, &identity, mock_now));
        CHECK(actual_local_healthy(mock_now) == (event < 3U));
    }
}

static void snapshot_stage_tests(void) {
    const struct {
        companion_joint_ota_stage_t stage;
        bool allowed;
    } cases[] = {
        {COMPANION_JOINT_OTA_VERIFIED, false},       {COMPANION_JOINT_OTA_WAIT_POWER, false},
        {COMPANION_JOINT_OTA_S3_TRIAL, true},        {COMPANION_JOINT_OTA_U5_TRANSFER, true},
        {COMPANION_JOINT_OTA_U5_TRIAL, true},        {COMPANION_JOINT_OTA_HEALTH, true},
        {COMPANION_JOINT_OTA_CONFIRM, true},         {COMPANION_JOINT_OTA_COMPLETED, false},
        {COMPANION_JOINT_OTA_ROLLBACK, true},        {COMPANION_JOINT_OTA_REVERTED, false},
        {COMPANION_JOINT_OTA_CANCELLED, false},      {COMPANION_JOINT_OTA_MAINTENANCE, false},
        {COMPANION_JOINT_OTA_CONFIRM_RECOVERY, true}};
    for (size_t index = 0U; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        CHECK(cota_candidate_snapshot_stage_allowed(cases[index].stage) == cases[index].allowed);
    }
}

int main(void) {
    pure_tests();
    target_tests();
    paired_target_tests();
    collector_tests();
    trial_admission_tests();
    image_recovery_tests();
    trial_recovery_tests();
    recovery_gate_tests();
    transient_image_error_tests();
    trial_error_tests();
    snapshot_stage_tests();
    printf("S3 trial runtime: %u checks, %u failures; actual reset/partition callback tested\n",
           checks, failures);
    return failures == 0U ? 0 : 1;
}
