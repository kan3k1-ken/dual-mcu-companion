#include "s3_cota_install_request.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned cases;
static uint32_t fixture_epoch = 1U;

static companion_s3_cota_install_facts_t good_facts(void) {
    companion_s3_cota_install_facts_t facts = {
        .identity = {.transaction_id = 7U,
                     .admission_generation = 2U,
                     .policy_epoch = fixture_epoch,
                     .package_bytes = 9000U},
        .stage = COMPANION_JOINT_OTA_VERIFIED,
        .admission_current = true,
        .administrator = COMPANION_S3_SESSION_CHECK_CURRENT,
        .session_established = true,
    };
    memset(facts.identity.package_sha256, 1, 32U);
    memset(facts.identity.manifest_sha256, 2, 32U);
    memset(facts.identity.admission_sha256, 3, 32U);
    memset(facts.identity.policy_sha256, 4, 32U);
    return facts;
}

static companion_s3_cota_install_request_t
good_request(const companion_s3_cota_install_facts_t *facts, uint32_t submitted) {
    companion_s3_cota_install_request_t request = {
        .administrator = {.role = COMPANION_ROLE_ADMINISTRATOR,
                          .session_id = 9U,
                          .started_ms = 10U},
        .package_bytes = facts->identity.package_bytes,
        .submitted_at_ms = submitted,
    };
    memcpy(request.package_sha256, facts->identity.package_sha256, 32U);
    return request;
}

static void no_revival(companion_s3_cota_install_owner_t *owner,
                       const companion_s3_cota_install_facts_t *good,
                       const companion_s3_cota_install_facts_t *bad) {
    const companion_s3_cota_install_owner_t empty = {0};
    assert(!companion_s3_cota_install_current(owner, bad, 100U));
    assert(memcmp(owner, &empty, sizeof(empty)) == 0);
    assert(!companion_s3_cota_install_current(owner, good, 101U));
    ++cases;
}

static void identity_changes_cancel(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    for (unsigned i = 0U; i < 8U; ++i) {
        companion_s3_cota_install_owner_t owner = {0};
        companion_s3_cota_install_facts_t altered = facts;
        assert(companion_s3_cota_install_bind(&owner, &request, &facts, 80U));
        switch (i) {
        case 0U:
            ++altered.identity.transaction_id;
            break;
        case 1U:
            ++altered.identity.admission_generation;
            break;
        case 2U:
            ++altered.identity.policy_epoch;
            break;
        case 3U:
            ++altered.identity.package_bytes;
            break;
        case 4U:
            altered.identity.package_sha256[0] ^= 1U;
            break;
        case 5U:
            altered.identity.manifest_sha256[0] ^= 1U;
            break;
        case 6U:
            altered.identity.admission_sha256[0] ^= 1U;
            break;
        default:
            altered.identity.policy_sha256[0] ^= 1U;
            break;
        }
        no_revival(&owner, &facts, &altered);
    }
}

static void invalid_facts_fail_closed(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    for (unsigned i = 0U; i < 11U; ++i) {
        companion_s3_cota_install_owner_t owner = {0};
        companion_s3_cota_install_facts_t altered = facts;
        switch (i) {
        case 0U:
            altered.admission_current = false;
            break;
        case 1U:
            altered.administrator = COMPANION_S3_SESSION_CHECK_DENIED;
            break;
        case 2U:
            altered.session_established = false;
            break;
        case 3U:
            altered.identity.transaction_id = 0U;
            break;
        case 4U:
            altered.identity.admission_generation = 0U;
            break;
        case 5U:
            altered.identity.package_bytes = 8192U;
            break;
        case 6U:
            altered.identity.package_bytes = COMPANION_COTA_MAX_PACKAGE_BYTES + 1U;
            break;
        case 7U:
            memset(altered.identity.package_sha256, 0, 32U);
            break;
        case 8U:
            memset(altered.identity.manifest_sha256, 0, 32U);
            break;
        case 9U:
            memset(altered.identity.admission_sha256, 0, 32U);
            break;
        default:
            memset(altered.identity.policy_sha256, 0, 32U);
            break;
        }
        assert(!companion_s3_cota_install_bind(&owner, &request, &altered, 80U));
        assert(!owner.active);
        assert(companion_s3_cota_install_bind(&owner, &request, &facts, 80U));
        no_revival(&owner, &facts, &altered);
    }
    companion_s3_cota_install_facts_t too_short = facts;
    companion_s3_cota_install_owner_t owner = {0};
    too_short.identity.package_bytes = 8192U;
    assert(!companion_s3_cota_install_bind(&owner, &request, &too_short, 80U));
    ++cases;
}

static void phase_changes_cancel(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    for (unsigned stage = 0U; stage <= COMPANION_JOINT_OTA_CONFIRM_RECOVERY; ++stage) {
        companion_s3_cota_install_owner_t owner = {0};
        companion_s3_cota_install_facts_t altered = facts;
        altered.stage = (companion_joint_ota_stage_t)stage;
        assert(companion_s3_cota_install_bind(&owner, &request, &facts, 80U));
        if (stage == COMPANION_JOINT_OTA_VERIFIED || stage == COMPANION_JOINT_OTA_WAIT_POWER) {
            assert(companion_s3_cota_install_current(&owner, &altered, 100U));
            ++cases;
        } else {
            no_revival(&owner, &facts, &altered);
        }
    }
    const companion_joint_ota_stage_t invalid_stages[] = {
        (companion_joint_ota_stage_t)-1,
        (companion_joint_ota_stage_t)99,
    };
    for (size_t i = 0U; i < sizeof(invalid_stages) / sizeof(invalid_stages[0]); ++i) {
        companion_s3_cota_install_owner_t owner = {0};
        companion_s3_cota_install_facts_t altered = facts;
        altered.stage = invalid_stages[i];
        assert(!companion_s3_cota_install_bind(&owner, &request, &altered, 80U));
        assert(!owner.active);
        assert(companion_s3_cota_install_bind(&owner, &request, &facts, 80U));
        no_revival(&owner, &facts, &altered);
    }
}

static void deadline_and_wrap(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    companion_s3_cota_install_owner_t owner = {0};
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 80U));
    assert(companion_s3_cota_install_current(
        &owner, &facts, request.submitted_at_ms + COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS - 1U));
    assert(!companion_s3_cota_install_current(
        &owner, &facts, request.submitted_at_ms + COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS));
    assert(!companion_s3_cota_install_current(&owner, &facts, 100U));
    assert(!companion_s3_cota_install_bind(&owner, &request, &facts,
                                           request.submitted_at_ms +
                                               COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS));
    ++cases;
    assert(!companion_s3_cota_install_bind(&owner, &request, &facts, 49U));
    ++cases;
    const companion_s3_cota_install_request_t wrapping = good_request(&facts, UINT32_MAX - 49U);
    assert(companion_s3_cota_install_bind(&owner, &wrapping, &facts, 25U));
    assert(companion_s3_cota_install_current(&owner, &facts, 50U));
    assert(!companion_s3_cota_install_current(
        &owner, &facts, wrapping.submitted_at_ms + COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS));
    ++cases;
}

static void staging_deadline(void) {
    companion_s3_cota_install_facts_t facts = good_facts();
    facts.identity.package_bytes = 5539840U;
    const uint32_t submitted = UINT32_MAX - 1000U;
    const companion_s3_cota_install_request_t request = good_request(&facts, submitted);
    companion_s3_cota_install_owner_t owner = {0};
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, submitted));
    facts.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    const uint32_t start_limit = submitted + COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS;
    assert(!companion_s3_cota_install_current(&owner, &facts, start_limit));
    facts.same_staging_backend = true;
    assert(!companion_s3_cota_install_current(&owner, &facts, start_limit + 1U));
    assert(!companion_s3_cota_install_bind(&owner, &request, &facts, start_limit));

    assert(companion_s3_cota_install_bind(&owner, &request, &facts, submitted));
    /* Tx8 needs 1353 verifier, 1233 write, 1233 readback and two SDK turns. */
    for (uint32_t turn = 0U; turn < 3821U; ++turn) {
        assert(companion_s3_cota_install_current(&owner, &facts, submitted + 34U * turn));
    }
    const uint32_t work_limit = submitted + COMPANION_S3_COTA_INSTALL_WORK_TTL_MS;
    assert(companion_s3_cota_install_current(&owner, &facts, work_limit - 1U));
    assert(!companion_s3_cota_install_current(&owner, &facts, work_limit));
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, submitted));
    facts.administrator = COMPANION_S3_SESSION_CHECK_DENIED;
    assert(!companion_s3_cota_install_current(&owner, &facts, start_limit));
    facts.administrator = COMPANION_S3_SESSION_CHECK_CURRENT;
    assert(!companion_s3_cota_install_current(&owner, &facts, start_limit + 1U));
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, submitted));
    facts.stage = COMPANION_JOINT_OTA_VERIFIED;
    assert(!companion_s3_cota_install_current(&owner, &facts, start_limit));
    ++cases;
}

static void explicit_request_only(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    companion_s3_cota_install_owner_t owner = {0};
    assert(!companion_s3_cota_install_current(&owner, &facts, 100U));
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 100U));
    companion_s3_cota_install_request_t replacement = request;
    replacement.submitted_at_ms = 200U;
    const companion_s3_cota_install_owner_t before = owner;
    assert(!companion_s3_cota_install_bind(&owner, &replacement, &facts, 200U));
    assert(memcmp(&owner, &before, sizeof(owner)) == 0);
    assert(owner.request.submitted_at_ms == 50U);
    ++cases;
    companion_s3_cota_install_owner_t rebooted = {0};
    assert(!companion_s3_cota_install_current(&rebooted, &facts, 200U));
    ++cases;
    companion_s3_cota_install_invalidate(&owner);
    assert(!companion_s3_cota_install_current(&owner, &facts, 200U));
    companion_s3_cota_install_invalidate(NULL);
    ++cases;
}

static void successor_activation_uses_original_grant(void) {
    companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    companion_s3_cota_install_owner_t owner = {0};
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 100U));
    facts.stage = COMPANION_JOINT_OTA_S3_TRIAL;
    facts.same_staging_backend = true;
    facts.successor_activation = true;
    const uint32_t expires = 50U + COMPANION_S3_COTA_INSTALL_WORK_TTL_MS;
    assert(companion_s3_cota_install_current(&owner, &facts, expires - 1U));
    assert(!companion_s3_cota_install_current(&owner, &facts, expires));
    assert(!companion_s3_cota_install_bind(&owner, &request, &facts, 100U));
    ++cases;
}

static void busy_does_not_grant_or_extend_authority(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, UINT32_MAX - 50U);
    const uint32_t start_limit = request.submitted_at_ms + COMPANION_S3_COTA_INSTALL_REQUEST_TTL_MS;
    const uint32_t work_limit = request.submitted_at_ms + COMPANION_S3_COTA_INSTALL_WORK_TTL_MS;
    companion_s3_cota_install_facts_t busy = facts;
    busy.administrator = COMPANION_S3_SESSION_CHECK_BUSY;
    companion_s3_cota_install_owner_t owner = {0};

    assert(!companion_s3_cota_install_bind(&owner, &request, &busy, 0U));
    assert(!owner.active);
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 0U));
    assert(!companion_s3_cota_install_current(&owner, &busy, start_limit - 1U));
    assert(owner.active && owner.request.submitted_at_ms == request.submitted_at_ms);
    assert(companion_s3_cota_install_current(&owner, &facts, start_limit - 1U));
    assert(!companion_s3_cota_install_current(&owner, &busy, start_limit));
    assert(!owner.active);
    assert(!companion_s3_cota_install_current(&owner, &facts, start_limit));
    ++cases;

    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 0U));
    busy.stage = COMPANION_JOINT_OTA_WAIT_POWER;
    busy.same_staging_backend = true;
    assert(!companion_s3_cota_install_current(&owner, &busy, work_limit - 1U));
    assert(owner.active);
    assert(!companion_s3_cota_install_current(&owner, &busy, work_limit));
    assert(!owner.active);
    ++cases;

    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 0U));
    ++busy.identity.admission_generation;
    no_revival(&owner, &facts, &busy);

    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 0U));
    companion_s3_cota_install_facts_t unavailable = facts;
    unavailable.administrator = COMPANION_S3_SESSION_CHECK_UNAVAILABLE;
    no_revival(&owner, &facts, &unavailable);
}

static void invalid_requests(void) {
    const companion_s3_cota_install_facts_t facts = good_facts();
    const companion_s3_cota_install_request_t request = good_request(&facts, 50U);
    companion_s3_cota_install_owner_t owner = {0};
    assert(!companion_s3_cota_install_bind(NULL, &request, &facts, 100U));
    assert(!companion_s3_cota_install_bind(&owner, NULL, &facts, 100U));
    assert(!companion_s3_cota_install_bind(&owner, &request, NULL, 100U));
    assert(!companion_s3_cota_install_current(NULL, &facts, 100U));
    ++cases;
    for (unsigned i = 0U; i < 4U; ++i) {
        companion_s3_cota_install_request_t altered = request;
        if (i == 0U) {
            altered.administrator.role = COMPANION_ROLE_MEMBER;
        } else if (i == 1U) {
            altered.administrator.session_id = 0U;
        } else if (i == 2U) {
            ++altered.package_bytes;
        } else {
            altered.package_sha256[0] ^= 1U;
        }
        assert(!companion_s3_cota_install_bind(&owner, &altered, &facts, 100U));
        assert(!owner.active);
        ++cases;
    }
    assert(companion_s3_cota_install_bind(&owner, &request, &facts, 100U));
    no_revival(&owner, &facts, NULL);
}

int main(void) {
    const uint32_t epochs[] = {1U, 0U};
    for (unsigned index = 0U; index < 2U; ++index) {
        fixture_epoch = epochs[index];
        identity_changes_cancel();
        invalid_facts_fail_closed();
        phase_changes_cancel();
        deadline_and_wrap();
        staging_deadline();
        successor_activation_uses_original_grant();
        busy_does_not_grant_or_extend_authority();
        explicit_request_only();
        invalid_requests();
    }
    printf("PASS: %u exact install-request identity/expiry/wrap/revocation/recovery cases; no "
           "physical authority\n",
           cases);
    return 0;
}
