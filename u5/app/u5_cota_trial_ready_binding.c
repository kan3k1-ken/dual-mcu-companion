#include "u5_cota_trial_ready_binding.h"

#include <string.h>

#include <tinycrypt/constants.h>
#include <tinycrypt/sha256.h>

_Static_assert(U5_COTA_SESSION_BYTES == COMPANION_U5_OTA_LINK_SESSION_BYTES,
               "COTA and confirmation session sizes must agree");

static uint32_t read_u32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) | ((uint32_t)bytes[2] << 16U) |
           ((uint32_t)bytes[3] << 24U);
}

static bool nonzero(const uint8_t *bytes, size_t length) {
    uint8_t value = 0U;
    if (bytes == NULL) {
        return false;
    }
    for (size_t index = 0U; index < length; ++index) {
        value |= bytes[index];
    }
    return value != 0U;
}

static bool active_session(const u5_cota_session_owner_t *owner) {
    return owner != NULL && owner->state == U5_COTA_OWNER_ACTIVE && owner->hello.established &&
           (!owner->pair_record_bound || owner->pair_authenticated) &&
           nonzero(owner->pair_authenticated ? owner->authenticated_session : owner->hello.session,
                   U5_COTA_SESSION_BYTES);
}

static bool candidate_running(const companion_u5_cota_install_owner_t *owner) {
    return owner != NULL && owner->initialized && owner->admission_bound &&
           owner->state == COMPANION_U5_COTA_INSTALL_TRIAL_ARMED &&
           owner->config.trial_boot_state != NULL &&
           owner->config.trial_boot_state(owner->config.context, &owner->admitted_identity) ==
               COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
}

static bool common(const u5_cota_session_owner_t *session_owner,
                   const companion_u5_cota_install_owner_t *install_owner,
                   const companion_u5_cota_trial_ready_facts_t *facts) {
    return active_session(session_owner) && candidate_running(install_owner) && facts != NULL &&
           facts->transaction != 0U && facts->transaction == install_owner->admitted_transaction &&
           facts->stable_power && facts->safety_ok && facts->link_healthy &&
           facts->runtime_healthy && facts->pair_compatible;
}

static bool fresh(uint32_t now_ms, uint32_t observed_at_ms) {
    const uint32_t age = now_ms - observed_at_ms;
    return observed_at_ms != 0U && age <= COMPANION_U5_COTA_TRIAL_READY_MAX_GAP_MS &&
           (int32_t)age >= 0;
}

bool companion_u5_cota_u5_ready_allowed(const u5_cota_session_owner_t *session_owner,
                                        const companion_u5_cota_install_owner_t *install_owner,
                                        const companion_u5_cota_trial_ready_facts_t *facts) {
    return common(session_owner, install_owner, facts);
}

bool companion_u5_cota_health_sample_allowed(const u5_cota_session_owner_t *session_owner,
                                             const companion_u5_cota_install_owner_t *install_owner,
                                             const companion_u5_cota_trial_ready_facts_t *facts) {
    return common(session_owner, install_owner, facts) &&
           fresh(facts->now_ms, facts->local_observed_at_ms) &&
           fresh(facts->now_ms, facts->peer_observed_at_ms);
}

bool companion_u5_cota_confirm_ack_allowed(const u5_cota_session_owner_t *session_owner,
                                           const companion_u5_cota_install_owner_t *install_owner,
                                           const companion_u5_ota_boot_control_t *boot_control,
                                           const companion_u5_cota_trial_ready_facts_t *facts) {
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    struct tc_sha256_state_struct hash;
    uint8_t binding[COMPANION_U5_COTA_IMAGE_HASH_BYTES];
    uint8_t stored[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
    const companion_u5_cota_image_identity_t *identity;

    if (!companion_u5_cota_health_sample_allowed(session_owner, install_owner, facts) ||
        boot_control == NULL || boot_control->state != COMPANION_U5_OTA_CONFIRM_DECIDED ||
        boot_control->io.read_decision == NULL ||
        memcmp(boot_control->session,
               session_owner->pair_authenticated ? session_owner->authenticated_session
                                                 : session_owner->hello.session,
               sizeof(boot_control->session)) != 0) {
        return false;
    }
    identity = &install_owner->admitted_identity;
    if (memcmp(boot_control->decision, "CJD1", 4U) != 0 ||
        read_u32(boot_control->decision + 4U) != install_owner->admitted_transaction ||
        read_u32(boot_control->decision + 256U) != identity->security_counter ||
        identity->image_bytes == 0U || identity->security_counter == 0U ||
        !nonzero(identity->manifest_sha256, sizeof(identity->manifest_sha256)) ||
        !nonzero(identity->admission_sha256, sizeof(identity->admission_sha256)) ||
        !nonzero(identity->image_sha256, sizeof(identity->image_sha256)) ||
        memcmp(boot_control->decision + 44U, identity->manifest_sha256,
               sizeof(identity->manifest_sha256)) != 0 ||
        memcmp(boot_control->decision + 176U, identity->image_sha256,
               sizeof(identity->image_sha256)) != 0 ||
        tc_sha256_init(&hash) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&hash, domain, sizeof(domain)) != TC_CRYPTO_SUCCESS ||
        tc_sha256_update(&hash, boot_control->decision, sizeof(boot_control->decision)) !=
            TC_CRYPTO_SUCCESS ||
        tc_sha256_final(binding, &hash) != TC_CRYPTO_SUCCESS ||
        memcmp(binding, identity->admission_sha256, sizeof(binding)) != 0) {
        return false;
    }
    return boot_control->io.read_decision(boot_control->io.context, stored) ==
               COMPANION_U5_OTA_DECISION_PRESENT &&
           memcmp(stored, boot_control->decision, sizeof(stored)) == 0;
}
