/* Reuse the existing Flash/ECC fixture. Production owner, journal and staging
 * remain separately compiled; callback events revoke actual owner authority. */
#define main existing_install_owner_tests
#include "test_u5_cota_install_owner.c"
#undef main

#include <stdlib.h>

enum event_kind {
    READ_JOURNAL,
    ERASE_JOURNAL,
    PROGRAM_JOURNAL,
    READ_IMAGE,
    ERASE_IMAGE,
    WRITE_IMAGE,
    READ_STAGING,
    VALIDATE_IMAGE,
    ARM_IMAGE,
    READ_BOOT,
    EVENT_COUNT
};

static unsigned seen[EVENT_COUNT];
static unsigned revoke_kind, revoke_ordinal, revoke_mode;
static unsigned effects_after_loss, effects, effects_at_loss;
static bool revoked;

static void event(fixture_t *f, unsigned kind, bool effect) {
    if (effect) {
        ++effects;
        if (revoked) {
            ++effects_after_loss;
        }
    }
    ++seen[kind];
    if (kind == revoke_kind && seen[kind] == revoke_ordinal) {
        if (revoke_mode == 0U) {
            f->power = false;
        } else {
            f->safe = false;
        }
        revoked = true;
        effects_at_loss = effects;
    }
}

#define READ_CALLBACK(name, base, kind)                                                            \
    static bool name(void *context, uint32_t offset, uint8_t *bytes, size_t length) {              \
        const bool ok = base(context, offset, bytes, length);                                      \
        event(context, kind, false);                                                               \
        return ok;                                                                                 \
    }
READ_CALLBACK(observe_journal, read_journal, READ_JOURNAL)
READ_CALLBACK(observe_image, read_image, READ_IMAGE)
READ_CALLBACK(observe_staging, staging_read, READ_STAGING)

static bool observe_journal_erase(void *context, uint32_t offset) {
    const bool ok = erase_journal(context, offset);
    event(context, ERASE_JOURNAL, true);
    return ok;
}
static bool observe_journal_program(void *context, uint32_t offset, const uint8_t *bytes,
                                    size_t length) {
    const bool ok = program_journal(context, offset, bytes, length);
    event(context, PROGRAM_JOURNAL, true);
    return ok;
}
static bool observe_image_erase(void *context, uint32_t address, uint32_t bytes) {
    const bool ok = erase_image(context, address, bytes);
    event(context, ERASE_IMAGE, true);
    return ok;
}
static bool observe_image_write(void *context, uint32_t address, const uint8_t *bytes,
                                size_t length) {
    const bool ok = write_image(context, address, bytes, length);
    event(context, WRITE_IMAGE, true);
    return ok;
}
static bool observe_validate(void *context, const companion_u5_cota_image_identity_t *id) {
    const bool ok = boot_valid(context, id);
    event(context, VALIDATE_IMAGE, false);
    return ok;
}
static bool observe_arm(void *context, const companion_u5_cota_image_identity_t *id) {
    const bool ok = arm(context, id);
    event(context, ARM_IMAGE, true);
    return ok;
}
static companion_u5_cota_trial_boot_state_t
observe_boot(void *context, const companion_u5_cota_image_identity_t *id) {
    const companion_u5_cota_trial_boot_state_t result = trial_boot_state(context, id);
    event(context, READ_BOOT, false);
    return result;
}

static fixture_t flash;
static companion_u5_cota_install_owner_t installing;
static companion_u5_cota_image_identity_t image_id;
static companion_u5_cota_install_owner_config_t observed;
static uint8_t image[496];
static bool success_reply;
static unsigned current_phase;

static void fail(const char *message) {
    fprintf(stderr, "FAIL: %s; phase=%u event=%u ordinal=%u mode=%u effects_after_loss=%u\n",
            message, current_phase, revoke_kind, revoke_ordinal, revoke_mode, effects_after_loss);
    exit(1);
}

/* Seed only the starting durable state. The action under test always uses the
 * actual owner and its actual journal/staging implementation. */
static void setup(unsigned phase) {
    current_phase = phase;
    memset(&flash, 0, sizeof(flash));
    memset(flash.journal, UINT8_MAX, sizeof(flash.journal));
    memset(flash.secondary, UINT8_MAX, sizeof(flash.secondary));
    flash.power = flash.safe = flash.boot_valid = true;
    flash.trial_boot_state = COMPANION_U5_COTA_TRIAL_BOOT_CANDIDATE_RUNNING;
    memset(image, 0x5a, sizeof(image));
    image_id =
        (companion_u5_cota_image_identity_t){.image_bytes = sizeof(image), .security_counter = 7U};
    memset(image_id.manifest_sha256, 0x11, 32U);
    memset(image_id.admission_sha256, 0x22, 32U);
    if (!digest(image, sizeof(image), image_id.image_sha256)) {
        fail("fixture image hash");
    }
    observed = (companion_u5_cota_install_owner_config_t){
        .journal_storage = {.context = &flash,
                            .read = observe_journal,
                            .erase_page = observe_journal_erase,
                            .program = observe_journal_program,
                            .read_image = observe_image},
        .staging_backend = {.context = &flash,
                            .erase = observe_image_erase,
                            .write = observe_image_write,
                            .read = observe_staging},
        .stable_power = power,
        .safety_ok = safety,
        .validate_boot_image = observe_validate,
        .arm_trial = observe_arm,
        .trial_boot_state = observe_boot,
        .request_reset = reset,
        .context = &flash};
    const companion_u5_cota_install_storage_t seed = {.context = &flash,
                                                      .read = read_journal,
                                                      .erase_page = erase_journal,
                                                      .program = program_journal,
                                                      .read_image = read_image};
    companion_u5_cota_install_journal_t journal;
    revoke_kind = EVENT_COUNT;
    revoke_ordinal = 0U;
    revoked = false;
    if (phase != 0U) {
        if (!companion_u5_cota_install_journal_begin(&seed, 17U, &image_id, &journal)) {
            fail("seed journal");
        }
        if (phase >= 2U &&
            !companion_u5_cota_install_journal_append(
                &seed, &journal, COMPANION_U5_COTA_INSTALL_RECORD_ERASE_READY, 0U, 0U)) {
            fail("seed erase ready");
        }
        if (phase >= 3U) {
            memcpy(flash.secondary, image, sizeof(image));
            memset(flash.programmed, 1, sizeof(image) / 16U * sizeof(bool));
            if (!companion_u5_cota_install_journal_commit_progress(
                    &seed, &journal, sizeof(image),
                    companion_u5_cota_install_crc32(image, sizeof(image)))) {
                fail("seed progress");
            }
        }
        if (phase >= 5U &&
            !companion_u5_cota_install_journal_append(
                &seed, &journal, COMPANION_U5_COTA_INSTALL_RECORD_FINISHED, sizeof(image), 0U)) {
            fail("seed finished");
        }
        if (phase >= 6U && !companion_u5_cota_install_journal_append(
                               &seed, &journal, COMPANION_U5_COTA_INSTALL_RECORD_TRIAL_PENDING,
                               sizeof(image), 0U)) {
            fail("seed trial");
        }
    }
    if (!companion_u5_cota_install_owner_init(&installing, &observed) ||
        !companion_u5_cota_install_owner_bind_admission(&installing, 17U, &image_id) ||
        !recover_owner(&installing, &flash)) {
        fail("recover initial state");
    }
    if (phase == 5U && (!companion_u5_cota_install_owner_poll(&installing) ||
                        installing.state != COMPANION_U5_COTA_INSTALL_FINISHED)) {
        fail("verify recovered finished image");
    }
    /* Rotation intentionally stays enabled after recovery: reads inside a
     * reused journal page must never authorize later writes after revocation. */
    memset(seen, 0, sizeof(seen));
    effects = effects_at_loss = effects_after_loss = 0U;
    success_reply = false;
}

static void action(unsigned phase) {
    uint8_t request[512], response[48], flags = 0U;
    size_t request_bytes, response_bytes;
    if (phase == 0U) {
        identity_wire("CIB1", 1U, &image_id, request);
        if (!companion_u5_cota_install_owner_handle(&installing, 5U, 17U, request, 112U, response,
                                                    sizeof(response), &response_bytes, &flags)) {
            fail("begin request");
        }
        (void)companion_u5_cota_install_owner_poll(&installing);
    } else if (phase == 1U || phase == 6U) {
        (void)companion_u5_cota_install_owner_poll(&installing);
    } else if (phase == 2U || phase == 3U) {
        write_wire(0U, sizeof(image), image, sizeof(image), request, &request_bytes);
        if (!companion_u5_cota_install_owner_handle(&installing, 6U, 17U, request, request_bytes,
                                                    response, sizeof(response), &response_bytes,
                                                    &flags)) {
            fail("write request");
        }
        success_reply = flags == 1U;
    } else if (phase == 4U) {
        identity_wire("CIF1", 1U, &image_id, request);
        if (!companion_u5_cota_install_owner_handle(&installing, 7U, 17U, request, 112U, response,
                                                    sizeof(response), &response_bytes, &flags)) {
            fail("finish request");
        }
        (void)companion_u5_cota_install_owner_poll(&installing);
    } else {
        memset(request, 0, 112U);
        identity_wire("CIT1", 1U, &image_id, request);
        if (!companion_u5_cota_install_owner_handle(&installing, 8U, 17U, request, 112U, response,
                                                    sizeof(response), &response_bytes, &flags)) {
            fail("trial request");
        }
        success_reply = flags == 1U;
    }
}

int main(void) {
    unsigned cases = 0U, controls = 0U;
    for (unsigned phase = 0U; phase < 7U; ++phase) {
        unsigned nominal[EVENT_COUNT];
        setup(phase);
        action(phase);
        memcpy(nominal, seen, sizeof(nominal));
        if (installing.state == COMPANION_U5_COTA_INSTALL_FAULT ||
            ((phase == 2U || phase == 3U || phase == 5U) && !success_reply) ||
            (phase != 3U && effects == 0U)) {
            fail("nominal control did not exercise effect path");
        }
        ++controls;
        for (unsigned kind = 0U; kind < EVENT_COUNT; ++kind) {
            for (unsigned ordinal = 1U; ordinal <= nominal[kind]; ++ordinal) {
                for (unsigned mode = 0U; mode < 2U; ++mode) {
                    setup(phase);
                    revoke_kind = kind;
                    revoke_ordinal = ordinal;
                    revoke_mode = mode;
                    action(phase);
                    if (!revoked || effects_after_loss != 0U || effects != effects_at_loss ||
                        ((phase == 2U || phase == 3U || phase == 5U) && success_reply)) {
                        fail("authority loss permitted a later Flash effect or success reply");
                    }
                    const unsigned stopped_effects = effects;
                    for (unsigned poll = 0U; poll < 3U; ++poll) {
                        (void)companion_u5_cota_install_owner_poll(&installing);
                    }
                    if (effects != stopped_effects) {
                        fail("poll resumed effects with missing authority");
                    }
                    if (installing.state == COMPANION_U5_COTA_INSTALL_FAULT) {
                        revoke_kind = EVENT_COUNT;
                        flash.power = flash.safe = true;
                        action(phase);
                        if (effects != stopped_effects ||
                            installing.state != COMPANION_U5_COTA_INSTALL_FAULT || success_reply) {
                            fail("restored authority silently cleared the latched fault");
                        }
                    }
                    ++cases;
                }
            }
        }
    }
    printf("PASS: U5 installer %u mid-callback power/safety revocations, %u nominal controls; "
           "no later effects or success replies\n",
           cases, controls);
    return 0;
}
