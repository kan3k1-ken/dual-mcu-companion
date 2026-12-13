#include "ota_target_backend.h"
#include "s3_cota_coordinator_phase_binding.h"
#include "s3_cota_install_request.h"
#include "s3_cota_u5_health_owner.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ESP_FLASH_ENC_MODE_RELEASE 2

static companion_s3_ota_target_backend_t s3_ota_backend;
static companion_s3_cota_install_owner_t cota_install_owner;
static companion_s3_cota_u5_health_owner_t cota_u5_health_owner;
static companion_joint_ota_t joint_ota;
static bool s3_ota_backend_ready;
static companion_s3_ota_target_facts_t deployment;
static bool deployment_available, candidates_available, s3_verified, u5_verified;
static bool authorized, candidate_staged, health_available, stable_power, u5_safe, u5_healthy;
static uint32_t clock_ms, health_valid_until_ms, owner_check_delay_ms;
static unsigned health_reads, deployment_reads, authorization_reads;
static bool old_pair_verified, save_allowed, joint_ota_write_window;
static unsigned coordinator_saves;
static bool cota_u5_health_owner_ready;
static bool source_health_matches, source_health_expected, health_response_ready;
static companion_s3_cota_u5_snapshot_phase_t source_phase;
static unsigned source_reports;
static char warning[320];
static char source_report[200];

#define TAG "test"
#define ESP_LOGW(tag, ...) capture_warning(__VA_ARGS__)
#define ESP_LOGI(tag, ...) capture_source_report(__VA_ARGS__)

static void capture_warning(const char *format, ...) {
    va_list args;
    va_start(args, format);
    (void)vsnprintf(warning, sizeof(warning), format, args);
    va_end(args);
}

static void capture_source_report(const char *format, ...) {
    va_list args;
    va_start(args, format);
    (void)vsnprintf(source_report, sizeof(source_report), format, args);
    va_end(args);
    ++source_reports;
}

static int64_t esp_timer_get_time(void) { return (int64_t)clock_ms * 1000; }

static bool companion_cota_deployment_read_facts(companion_s3_ota_target_facts_t *facts) {
    *facts = (companion_s3_ota_target_facts_t){0};
    if (!deployment_available) {
        return false;
    }
    *facts = deployment;
    return true;
}

static bool sdk_deployment_read(void *context, companion_s3_ota_target_facts_t *facts) {
    (void)context;
    ++deployment_reads;
    *facts = deployment;
    return deployment_available;
}

static bool cota_install_candidate_verification_facts(bool *s3, bool *u5) {
    *s3 = candidates_available && s3_verified;
    *u5 = candidates_available && u5_verified;
    clock_ms += owner_check_delay_ms;
    return candidates_available;
}

static bool cota_install_authorized(uint32_t now_ms) {
    assert(now_ms == clock_ms);
    ++authorization_reads;
    clock_ms += owner_check_delay_ms;
    return authorized;
}

static bool cota_s3_candidate_staged(void) { return candidate_staged; }

static bool cota_u5_health_facts(uint32_t now_ms, bool *power, bool *safe, bool *healthy) {
    assert(now_ms == clock_ms);
    ++health_reads;
    const bool fresh = health_available && now_ms < health_valid_until_ms;
    *power = fresh && stable_power;
    *safe = fresh && u5_safe;
    *healthy = fresh && u5_healthy;
    return fresh;
}

static bool cota_u5_health_expected(companion_s3_cota_u5_health_expected_t *expected) {
    *expected = (companion_s3_cota_u5_health_expected_t){
        .phase = source_phase, .transaction = joint_ota.record.transaction_id};
    return source_health_expected;
}

bool companion_s3_cota_u5_health_owner_poll(companion_s3_cota_u5_health_owner_t *owner,
                                            const companion_s3_cota_u5_health_expected_t *expected,
                                            uint32_t now_ms) {
    assert(now_ms == clock_ms);
    if (expected != NULL && health_response_ready) {
        owner->pending = false;
    }
    return true;
}

static bool cota_u5_source_health_fresh(uint32_t now_ms, companion_s3_cota_u5_health_t *health) {
    assert(now_ms == clock_ms);
    *health = cota_u5_health_owner.health;
    return source_health_matches;
}

static bool cota_old_pair_verified(uint32_t now_ms) {
    assert(now_ms <= clock_ms);
    return old_pair_verified;
}

static bool save_coordinator(void *context, const companion_joint_ota_record_t *record) {
    (void)context;
    assert(joint_ota_write_window && record->transaction_id == joint_ota.record.transaction_id);
    ++coordinator_saves;
    return save_allowed;
}

/* The gate's deployment boundary is mocked here. The actual target callback
 * below must delegate to the separately verified read-only provider. */
#define s3_ota_target_read_facts sdk_deployment_read
#include "sdk-gate.inc"
#undef s3_ota_target_read_facts
#include "deployment-reader.inc"
#include "peer-health-poll.inc"
#include "power-ready.inc"

static bool gate_allows(bool activating) {
    return s3_ota_target_gate(NULL, activating) == COMPANION_S3_OTA_GATE_ALLOWED;
}

static void reset(bool activating) {
    memset(&s3_ota_backend, 0, sizeof(s3_ota_backend));
    memset(&joint_ota, 0, sizeof(joint_ota));
    joint_ota.initialized = true;
    joint_ota.save = save_coordinator;
    joint_ota.record.transaction_id = 9U;
    joint_ota.record.sequence = 4U;
    joint_ota.record.stage =
        activating ? COMPANION_JOINT_OTA_S3_TRIAL : COMPANION_JOINT_OTA_WAIT_POWER;
    s3_ota_backend.state =
        activating ? COMPANION_S3_OTA_TARGET_READY : COMPANION_S3_OTA_TARGET_IDLE;
    s3_ota_backend_ready = true;
    deployment = (companion_s3_ota_target_facts_t){true, true, true};
    deployment_available = candidates_available = s3_verified = u5_verified = true;
    authorized = candidate_staged = health_available = stable_power = u5_safe = u5_healthy = true;
    cota_install_owner.active = false;
    clock_ms = 1000U;
    health_valid_until_ms = 2000U;
    owner_check_delay_ms = 0U;
    health_reads = deployment_reads = authorization_reads = 0U;
    old_pair_verified = save_allowed = true;
    joint_ota_write_window = false;
    coordinator_saves = 0U;
    warning[0] = '\0';
}

static void test_source_and_activation(void) {
    reset(false);
    assert(gate_allows(false));
    s3_ota_backend.active = true;
    assert(gate_allows(false));
    assert(health_reads == 2U && deployment_reads == 2U && authorization_reads == 2U);
    authorized = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED);
    cota_install_owner.active = true;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_WAIT_AUTHORIZATION);
    assert(health_reads == 2U);
    authorized = true;
    assert(gate_allows(false));

    reset(false);
    stable_power = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    reset(false);
    u5_safe = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    reset(false);
    u5_healthy = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    reset(false);
    health_available = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_WAIT_PEER);

    reset(true);
    authorized = false;
    assert(gate_allows(true));
    assert(authorization_reads == 0U && health_reads == 1U && deployment_reads == 1U);
    candidate_staged = false;
    assert(!gate_allows(true));
    candidate_staged = true;
    s3_ota_backend.active = true;
    assert(!gate_allows(true));
}

static void test_independent_refusals(void) {
    bool *required[] = {&s3_ota_backend_ready,
                        &joint_ota.initialized,
                        &deployment_available,
                        &candidates_available,
                        &s3_verified,
                        &u5_verified,
                        &deployment.physical_binding_released,
                        &deployment.secure_boot_facts_verified,
                        &deployment.flash_encryption_facts_verified,
                        &health_available,
                        &stable_power,
                        &u5_safe,
                        &u5_healthy};
    for (unsigned mode = 0U; mode < 2U; ++mode) {
        const bool activating = mode != 0U;
        for (size_t i = 0U; i < sizeof(required) / sizeof(required[0]); ++i) {
            reset(activating);
            *required[i] = false;
            assert(!gate_allows(activating));
        }
        reset(activating);
        joint_ota.faulted = true;
        assert(!gate_allows(activating));
        reset(activating);
        joint_ota.record.transaction_id = 0U;
        assert(!gate_allows(activating));
        reset(activating);
        joint_ota.record.sequence = UINT32_MAX;
        assert(!gate_allows(activating));

        for (int stage = COMPANION_JOINT_OTA_VERIFIED;
             stage <= COMPANION_JOINT_OTA_CONFIRM_RECOVERY; ++stage) {
            reset(activating);
            if (joint_ota.record.stage == (companion_joint_ota_stage_t)stage) {
                continue;
            }
            joint_ota.record.stage = (companion_joint_ota_stage_t)stage;
            assert(!gate_allows(activating));
        }
        for (int state = COMPANION_S3_OTA_TARGET_IDLE; state <= COMPANION_S3_OTA_TARGET_FAULT;
             ++state) {
            reset(activating);
            if (s3_ota_backend.state == (companion_s3_ota_target_state_t)state ||
                (!activating && state >= COMPANION_S3_OTA_TARGET_VERIFYING &&
                 state <= COMPANION_S3_OTA_TARGET_READING_BACK)) {
                continue;
            }
            s3_ota_backend.state = (companion_s3_ota_target_state_t)state;
            assert(!gate_allows(activating));
        }
    }
    for (int state = COMPANION_S3_OTA_TARGET_VERIFYING;
         state <= COMPANION_S3_OTA_TARGET_READING_BACK; ++state) {
        reset(false);
        s3_ota_backend.state = (companion_s3_ota_target_state_t)state;
        s3_ota_backend.active = state == COMPANION_S3_OTA_TARGET_WRITING;
        assert(gate_allows(false));
        authorized = false;
        assert(!gate_allows(false));
    }
}

static void test_freshness_after_owner_checks(void) {
    reset(false);
    owner_check_delay_ms = 500U;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_WAIT_PEER);
    assert(clock_ms == health_valid_until_ms && health_reads == 1U);

    reset(true);
    owner_check_delay_ms = 1000U;
    assert(s3_ota_target_gate(NULL, true) == COMPANION_S3_OTA_GATE_WAIT_PEER);
    assert(clock_ms == health_valid_until_ms && health_reads == 1U);

    reset(false);
    assert(gate_allows(false));
    clock_ms = health_valid_until_ms;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_WAIT_PEER);
    assert(health_reads == 2U);
    health_valid_until_ms = clock_ms + 1000U;
    u5_healthy = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    u5_healthy = true;
    assert(gate_allows(false));

    health_available = false;
    u5_verified = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_CANDIDATE_REJECTED);
    u5_verified = true;
    deployment_available = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_DEPLOYMENT_REJECTED);
    deployment_available = true;
    authorized = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED);
}

static void test_unsafe_in_progress_reports_exact_sample(void) {
    const uint32_t required = COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
    char expected_masks[80];
    reset(false);
    s3_ota_backend.state = COMPANION_S3_OTA_TARGET_VERIFYING;
    cota_u5_health_owner.health = (companion_s3_cota_u5_health_t){
        .valid_mask = required, .healthy_mask = required & ~UINT32_C(0x20), .observed_at_ms = 431U};
    cota_u5_health_owner.received_at_ms = 980U;
    u5_healthy = false;
    stable_power = u5_safe = !COMPANION_COTA_USB_BOARD_ONLY;

    health_available = false;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_WAIT_PEER);
    assert(warning[0] == '\0');
    health_available = true;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    (void)snprintf(expected_masks, sizeof(expected_masks),
                   "valid_mask=0x%02lx healthy_mask=0x%02lx missing_mask=0x20",
                   (unsigned long)required, (unsigned long)(required & ~UINT32_C(0x20)));
    assert(strstr(warning, expected_masks) != NULL);
    assert(strstr(warning, "transaction=9") != NULL);
    assert(strstr(warning, "u5_observed_ms=431 sample_age_ms=20") != NULL);
    assert(strstr(warning, COMPANION_COTA_USB_BOARD_ONLY
                               ? "usb_only=1 power_permitted=0 "
                                 "safe_permitted=0 u5_healthy=0"
                               : "usb_only=0 power_permitted=1 "
                                 "safe_permitted=1 u5_healthy=0") != NULL);
    warning[0] = '\0';
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    assert(warning[0] == '\0');
    ++cota_u5_health_owner.received_at_ms;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    assert(strstr(warning, "sample_age_ms=19") != NULL);
    warning[0] = '\0';
    s3_ota_backend.state = COMPANION_S3_OTA_TARGET_WRITING;
    assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
    assert(strstr(warning, "missing_mask=0x20") != NULL);
}

static void test_usb_scheduler_only_waits_during_staging(void) {
    const uint32_t required = COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
    const uint32_t scheduler = COMPANION_S3_COTA_U5_HEALTH_SCHEDULER_MASK;
    for (int state = COMPANION_S3_OTA_TARGET_IDLE; state <= COMPANION_S3_OTA_TARGET_READING_BACK;
         ++state) {
        reset(false);
        s3_ota_backend.state = (companion_s3_ota_target_state_t)state;
        cota_u5_health_owner.health = (companion_s3_cota_u5_health_t){
            .valid_mask = required, .healthy_mask = required & ~scheduler};
        u5_healthy = false;
        if (COMPANION_COTA_USB_BOARD_ONLY && state >= COMPANION_S3_OTA_TARGET_WRITING) {
            assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_WAIT_PEER_SCHEDULER);
            cota_u5_health_owner.health.healthy_mask &= ~COMPANION_S3_COTA_U5_HEALTH_LINK_MASK;
            assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
            cota_u5_health_owner.health.healthy_mask = required & ~scheduler;
            cota_u5_health_owner.health.valid_mask &= ~scheduler;
            assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
            cota_u5_health_owner.health.valid_mask = required;
            authorized = false;
            assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_AUTHORIZATION_REJECTED);
            authorized = true;
            cota_u5_health_owner.health.healthy_mask = required;
            u5_healthy = true;
            assert(gate_allows(false));
        } else {
            assert(s3_ota_target_gate(NULL, false) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
        }
    }
    reset(true);
    cota_u5_health_owner.health = (companion_s3_cota_u5_health_t){
        .valid_mask = required, .healthy_mask = required & ~scheduler};
    u5_healthy = false;
    assert(s3_ota_target_gate(NULL, true) == COMPANION_S3_OTA_GATE_PEER_UNSAFE);
}

static void test_source_health_report_uses_only_new_matched_samples(void) {
    reset(false);
    cota_u5_health_owner_ready = true;
    source_health_expected = true;
    source_phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
    const uint32_t required = COMPANION_S3_COTA_U5_HEALTH_FACT_MASK;
    cota_u5_health_owner.health = (companion_s3_cota_u5_health_t){
        .valid_mask = required, .healthy_mask = required & ~UINT32_C(0x80), .observed_at_ms = 532U};

    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 0U);
    health_response_ready = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 1U);
    assert(strstr(source_report, "source unavailable transaction=9") != NULL);

    source_health_matches = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 1U);
    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 2U);
    assert(strstr(source_report, "source transaction=9") != NULL);
    assert(strstr(source_report, "missing_mask=0x80 u5_observed_ms=532") != NULL);

    clock_ms += COMPANION_S3_COTA_U5_HEALTH_PERIOD_MS;
    cota_u5_health_owner.health.observed_at_ms = 1532U;
    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 3U);
    assert(strstr(source_report, "missing_mask=0x80 u5_observed_ms=1532") != NULL);
    cota_u5_health_owner.health.healthy_mask = required;
    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 4U);
    assert(strstr(source_report, "missing_mask=0x00") != NULL);

    source_phase = COMPANION_S3_COTA_U5_EXPECT_CANDIDATE;
    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 4U);
    source_phase = COMPANION_S3_COTA_U5_EXPECT_SOURCE;
    joint_ota.record.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 4U);
    joint_ota.record.stage = COMPANION_JOINT_OTA_VERIFIED;
    cota_u5_health_owner.pending = true;
    cota_u5_health_try_poll(clock_ms);
    assert(source_reports == 5U);
}

static void test_deployment_reader(void) {
    companion_s3_ota_target_facts_t facts;
    reset(false);
    assert(!s3_ota_target_read_facts(NULL, NULL));
    assert(s3_ota_target_read_facts(NULL, &facts));
    assert(facts.physical_binding_released);
    assert(facts.secure_boot_facts_verified && facts.flash_encryption_facts_verified);
    for (unsigned failure = 0U; failure < 3U; ++failure) {
        reset(false);
        facts = (companion_s3_ota_target_facts_t){true, true, true};
        deployment_available = false;
        assert(!s3_ota_target_read_facts(NULL, &facts));
        assert(!facts.physical_binding_released && !facts.secure_boot_facts_verified &&
               !facts.flash_encryption_facts_verified);
    }
}

static void test_power_ready_waits_for_staged_readback(void) {
    reset(false);
    candidate_staged = false;
    cota_power_ready_try_commit(clock_ms);
    assert(joint_ota.record.stage == COMPANION_JOINT_OTA_WAIT_POWER);
    assert(coordinator_saves == 0U && authorization_reads == 0U);

    candidate_staged = true;
    cota_power_ready_try_commit(clock_ms);
    assert(joint_ota.record.stage == COMPANION_JOINT_OTA_S3_TRIAL);
    assert(coordinator_saves == 1U && !joint_ota_write_window);
    cota_power_ready_try_commit(clock_ms);
    assert(coordinator_saves == 1U);

    bool *required[] = {
        &joint_ota.initialized, &candidate_staged, &old_pair_verified, &candidates_available,
        &s3_verified,           &u5_verified,      &authorized,        &health_available,
        &stable_power,          &u5_safe};
    for (size_t i = 0U; i < sizeof(required) / sizeof(required[0]); ++i) {
        reset(false);
        *required[i] = false;
        cota_power_ready_try_commit(clock_ms);
        assert(joint_ota.record.stage == COMPANION_JOINT_OTA_WAIT_POWER);
        assert(coordinator_saves == 0U && !joint_ota_write_window);
    }
    reset(false);
    save_allowed = false;
    cota_power_ready_try_commit(clock_ms);
    assert(joint_ota.record.stage == COMPANION_JOINT_OTA_MAINTENANCE && joint_ota.faulted);
    assert(coordinator_saves == 1U && !joint_ota_write_window);

    reset(false);
    owner_check_delay_ms = 500U;
    cota_power_ready_try_commit(1U);
    assert(clock_ms >= health_valid_until_ms && coordinator_saves == 0U);
}

int main(void) {
    test_source_and_activation();
    test_independent_refusals();
    test_freshness_after_owner_checks();
    test_unsafe_in_progress_reports_exact_sample();
    test_usb_scheduler_only_waits_during_staging();
    test_source_health_report_uses_only_new_matched_samples();
    test_deployment_reader();
    test_power_ready_waits_for_staged_readback();
    puts("PASS: actual SDK gate phase/owner/security/power/safety/freshness refusal matrix");
    puts("PASS: actual SDK gate logs the exact rejected sample, not unavailable peer evidence");
    puts("PASS: USB-only scheduler loss pauses staging but never authorizes an SDK call");
    puts("PASS: read-only preinstall HEALTH logs new matched samples and invalidates missing "
         "evidence");
    puts("PASS: actual deployment callback clears failures and delegates only to its provider");
    puts("PASS: actual POWER_READY cannot bypass staging, stale safety or durable coordinator "
         "failure");
    return 0;
}
