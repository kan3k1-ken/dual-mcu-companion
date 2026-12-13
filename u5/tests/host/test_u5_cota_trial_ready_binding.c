#include "u5_cota_trial_ready_binding.h"

#include <stdio.h>
#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

static companion_u5_cota_trial_boot_state_t g_trial_state;
static uint8_t g_stored_decision[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
static companion_u5_ota_decision_read_t g_read_result;
static int failures;
static void fail(const char *message);

static void put_u32(uint8_t *bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8U);
    bytes[2] = (uint8_t)(value >> 16U);
    bytes[3] = (uint8_t)(value >> 24U);
}

static companion_u5_ota_decision_read_t read_decision(void *context, uint8_t *body) {
    (void)context;
    if (g_read_result == COMPANION_U5_OTA_DECISION_PRESENT) {
        memcpy(body, g_stored_decision, sizeof(g_stored_decision));
    }
    return g_read_result;
}

static companion_u5_ota_boot_control_t
decided_control(const u5_cota_session_owner_t *session,
                companion_u5_cota_install_owner_t *install) {
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    static const size_t hashes[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
    companion_u5_ota_boot_control_t control = {.state = COMPANION_U5_OTA_CONFIRM_DECIDED};
    struct tc_sha256_state_struct sha;

    memcpy(control.session, session->hello.session, sizeof(control.session));
    memcpy(control.decision, "CJD1", 4U);
    put_u32(control.decision + 4U, install->admitted_transaction);
    put_u32(control.decision + 8U, 10000U);
    put_u32(control.decision + 76U, 1U);
    for (size_t index = 0U; index < sizeof(hashes) / sizeof(hashes[0]); ++index) {
        memset(control.decision + hashes[index], (int)(index + 1U), 32U);
    }
    memcpy(control.decision + 44U, install->admitted_identity.manifest_sha256, 32U);
    memcpy(control.decision + 176U, install->admitted_identity.image_sha256, 32U);
    put_u32(control.decision + 240U, 1U);
    put_u32(control.decision + 244U, 1U);
    put_u32(control.decision + 248U, 1U);
    put_u32(control.decision + 252U, 1U);
    put_u32(control.decision + 256U, install->admitted_identity.security_counter);
    put_u32(control.decision + 260U, 2U);
    if (tc_sha256_init(&sha) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, domain, sizeof(domain)) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&sha, control.decision, sizeof(control.decision)) !=
            TC_CRYPTO_SUCCESS ||
        tc_sha256_final(install->admitted_identity.admission_sha256, &sha) !=
            TC_CRYPTO_SUCCESS) {
        fail("test decision binding hash failed\n");
    }
    memcpy(g_stored_decision, control.decision, sizeof(g_stored_decision));
    g_read_result = COMPANION_U5_OTA_DECISION_PRESENT;
    control.io.read_decision = read_decision;
    return control;
}

static companion_u5_cota_trial_boot_state_t
trial_state(void *context, const companion_u5_cota_image_identity_t *identity) {
    (void)context;
    return identity == NULL ? COMPANION_U5_COTA_TRIAL_BOOT_INVALID : g_trial_state;
}

static u5_cota_session_owner_t session_owner(void) {
    u5_cota_session_owner_t owner = {0};
    owner.state = U5_COTA_OWNER_ACTIVE;
    owner.hello.established = true;
    for (size_t index = 0U; index < U5_COTA_SESSION_BYTES; ++index) {
        owner.hello.session[index] = (uint8_t)(index + 1U);
    }
    return owner;
}

static companion_u5_cota_install_owner_t install_owner(void) {
    companion_u5_cota_install_owner_t owner = {0};
    owner.initialized = true;
    owner.admission_bound = true;
    owner.admitted_transaction = 42U;
    owner.state = COMPANION_U5_COTA_INSTALL_TRIAL_ARMED;
    owner.config.trial_boot_state = trial_state;
    owner.admitted_identity.image_bytes = 1000U;
    owner.admitted_identity.security_counter = 4U;
    memset(owner.admitted_identity.manifest_sha256, 0x5a,
           sizeof(owner.admitted_identity.manifest_sha256));
    memset(owner.admitted_identity.image_sha256, 0xa5,
           sizeof(owner.admitted_identity.image_sha256));
    return owner;
}

static companion_u5_cota_trial_ready_facts_t facts(void) {
    return (companion_u5_cota_trial_ready_facts_t){
        .transaction = 42U,
        .now_ms = 1000U,
        .local_observed_at_ms = 999U,
        .peer_observed_at_ms = 998U,
        .stable_power = true,
        .safety_ok = true,
        .link_healthy = true,
        .runtime_healthy = true,
        .pair_compatible = true,
    };
}

static void test_ready_requires_active_session_and_candidate(void) {
    u5_cota_session_owner_t session = session_owner();
    companion_u5_cota_install_owner_t install = install_owner();
    companion_u5_cota_trial_ready_facts_t trusted = facts();

    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    if (!companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("U5_READY trusted path rejected\n");
        return;
    }
    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_PENDING_RESET;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("pending reset was reported READY\n");
        return;
    }
    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    session.state = U5_COTA_OWNER_RECOVERY;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("recovery session was reported READY\n");
    }
    session = session_owner();
    session.hello.established = false;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("unestablished session was reported READY\n");
    }
    session = session_owner();
    session.hello.session[0] = 0U;
    for (size_t index = 1U; index < U5_COTA_SESSION_BYTES; ++index) {
        session.hello.session[index] = 0U;
    }
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("zero session was reported READY\n");
    }
    session = session_owner();
    install.state = COMPANION_U5_COTA_INSTALL_READY;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("unarmed install was reported READY\n");
    }
    install = install_owner();
    install.config.trial_boot_state = NULL;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("missing boot-state provider was reported READY\n");
    }
    install = install_owner();
    install.admission_bound = false;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("unbound install was reported READY\n");
    }
}

static void test_ready_rejects_wrong_transaction_and_missing_trusted_facts(void) {
    u5_cota_session_owner_t session = session_owner();
    companion_u5_cota_install_owner_t install = install_owner();
    companion_u5_cota_trial_ready_facts_t trusted = facts();
    bool *gates[] = {&trusted.stable_power, &trusted.safety_ok, &trusted.link_healthy,
                     &trusted.runtime_healthy, &trusted.pair_compatible};
    const char *gate_names[] = {"power", "safety", "link", "runtime", "pair"};

    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    trusted.transaction = 0U;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("zero transaction was reported READY\n");
    }
    trusted.transaction = install.admitted_transaction + 1U;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
        fail("wrong transaction was reported READY\n");
    }
    trusted.transaction = install.admitted_transaction;
    for (size_t index = 0U; index < sizeof(gates) / sizeof(gates[0]); ++index) {
        *gates[index] = false;
        if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted)) {
            fprintf(stderr, "missing %s fact was reported READY\n", gate_names[index]);
            ++failures;
        }
        *gates[index] = true;
    }
}

static void test_health_and_confirm_require_fresh_facts(void) {
    u5_cota_session_owner_t session = session_owner();
    companion_u5_cota_install_owner_t install = install_owner();
    companion_u5_cota_trial_ready_facts_t trusted = facts();
    companion_u5_ota_boot_control_t control = decided_control(&session, &install);

    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    if (!companion_u5_cota_health_sample_allowed(&session, &install, &trusted) ||
        !companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("trusted health/confirm path rejected\n");
        return;
    }
    trusted.peer_observed_at_ms = 997U - COMPANION_U5_COTA_TRIAL_READY_MAX_GAP_MS;
    if (companion_u5_cota_health_sample_allowed(&session, &install, &trusted)) {
        fail("stale peer observation was accepted\n");
    }
    trusted = facts();
    trusted.local_observed_at_ms = 997U - COMPANION_U5_COTA_TRIAL_READY_MAX_GAP_MS;
    if (companion_u5_cota_health_sample_allowed(&session, &install, &trusted)) {
        fail("stale local observation was accepted\n");
    }
    trusted = facts();
    trusted.local_observed_at_ms = 0U;
    if (companion_u5_cota_health_sample_allowed(&session, &install, &trusted)) {
        fail("uninitialized local observation was accepted\n");
    }
    trusted = facts();
    trusted.peer_observed_at_ms = trusted.now_ms + 1U;
    if (companion_u5_cota_health_sample_allowed(&session, &install, &trusted)) {
        fail("future peer observation was accepted\n");
    }
    trusted = facts();
    trusted.now_ms = 10U;
    trusted.local_observed_at_ms = UINT32_MAX - 9U;
    trusted.peer_observed_at_ms = UINT32_MAX - 8U;
    if (!companion_u5_cota_health_sample_allowed(&session, &install, &trusted)) {
        fail("fresh observations across clock wrap were rejected\n");
    }
    control.state = COMPANION_U5_OTA_CONFIRM_WAITING;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("unprepared decision was acknowledged\n");
    }
    control.state = COMPANION_U5_OTA_CONFIRM_DECIDED;
    if (!companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("fresh decided transaction was not acknowledged\n");
    }
}

static void test_confirm_ack_binds_exact_decision_and_durable_readback(void) {
    u5_cota_session_owner_t session = session_owner();
    companion_u5_cota_install_owner_t install = install_owner();
    companion_u5_cota_trial_ready_facts_t trusted = facts();
    companion_u5_ota_boot_control_t control = decided_control(&session, &install);

    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    if (!companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("exact durable decision was not acknowledged\n");
    }
    control.session[0] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("decision from another session was acknowledged\n");
    }
    control = decided_control(&session, &install);
    control.decision[4U] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("decision for another transaction was acknowledged\n");
    }
    control = decided_control(&session, &install);
    control.decision[12U] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("different admitted package was acknowledged\n");
    }
    control = decided_control(&session, &install);
    control.decision[44U] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("different manifest was acknowledged\n");
    }
    control = decided_control(&session, &install);
    control.decision[176U] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("different candidate image was acknowledged\n");
    }
    control = decided_control(&session, &install);
    control.decision[256U] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("different candidate counter was acknowledged\n");
    }
    control = decided_control(&session, &install);
    g_stored_decision[80U] ^= 1U;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("mismatched durable decision was acknowledged\n");
    }
    control = decided_control(&session, &install);
    g_read_result = COMPANION_U5_OTA_DECISION_EMPTY;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("missing durable decision was acknowledged\n");
    }
    control = decided_control(&session, &install);
    g_read_result = COMPANION_U5_OTA_DECISION_ERROR;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("unreadable durable decision was acknowledged\n");
    }
    control = decided_control(&session, &install);
    control.io.read_decision = NULL;
    if (companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted)) {
        fail("missing durable reader was acknowledged\n");
    }
}

static void fail(const char *message) {
    fputs(message, stderr);
    ++failures;
}

static void test_paired_confirmation_uses_authenticated_session(void) {
    u5_cota_session_owner_t session = session_owner();
    companion_u5_cota_install_owner_t install = install_owner();
    companion_u5_cota_trial_ready_facts_t trusted = facts();
    companion_u5_ota_boot_control_t control = decided_control(&session, &install);
    g_trial_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    session.pair_record_bound = true;
    if (companion_u5_cota_u5_ready_allowed(&session, &install, &trusted) ||
        companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted))
        fail("HELLO before pair authentication granted readiness or confirmation\n");
    session.pair_authenticated = true;
    memset(session.authenticated_session, 0x71, sizeof(session.authenticated_session));
    if (!companion_u5_cota_u5_ready_allowed(&session, &install, &trusted) ||
        companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted))
        fail("paired confirmation used the previous HELLO session\n");
    memcpy(control.session, session.authenticated_session, sizeof(control.session));
    if (!companion_u5_cota_confirm_ack_allowed(&session, &install, &control, &trusted))
        fail("current authenticated session could not confirm exact durable decision\n");
}

int main(void) {
    test_paired_confirmation_uses_authenticated_session();
    test_ready_requires_active_session_and_candidate();
    test_ready_rejects_wrong_transaction_and_missing_trusted_facts();
    test_health_and_confirm_require_fresh_facts();
    test_confirm_ack_binds_exact_decision_and_durable_readback();
    printf("U5 COTA trial/ready binding: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures;
}
