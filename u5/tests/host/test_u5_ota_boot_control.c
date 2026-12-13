#include "u5_ota_boot_control.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (0)

typedef struct {
    uint32_t now;
    uint32_t local_age;
    uint32_t peer_age;
    uint32_t read_delay;
    uint32_t write_delay;
    uint32_t confirm_delay;
    unsigned reads;
    unsigned writes;
    unsigned confirms;
    unsigned fail_read_number;
    int corrupt_write_at;
    bool snapshot_ok;
    bool write_ok;
    bool confirm_ok;
    bool confirm_visible;
    bool ordering_error;
    companion_u5_ota_decision_read_t record_state;
    uint8_t record[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
    uint8_t admitted[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
    companion_u5_ota_joint_snapshot_t snapshot;
} fixture_t;

/* Public COTA-LINK-V1 vector, independently consumed by the C implementation. */
static const char decision_hex[] = "434a44310700000010270000"
                                   "bc4a71180870f7945155fbb0"
                                   "2f4b0a2e3faa2a62d6d31b70"
                                   "39013055ed19869a05b3abf2"
                                   "579a5eb66403cd78be557fd8"
                                   "60633a1fe2103c7642030def"
                                   "e32c657f02000000823412d1"
                                   "eacb67956220e532959f0104"
                                   "603057c88704863ca38e7cd1"
                                   "88fda812a957c06bbdb04d26"
                                   "31de9cfe6bb193930d134576"
                                   "4a39478d0568dcc10b75a6ae"
                                   "8a3756e922a1106c1af7cdd4"
                                   "a9523a7d5f980407d18f8030"
                                   "c53fcaa5a0c0e7092db2f7d3"
                                   "589bc90ac0f92199742df5f5"
                                   "d6c96eb2707523e72396ddc3"
                                   "e6f09c35ec5efa51fa8bb08a"
                                   "795e1346e003ff15aaa82acf"
                                   "41a9ca4c9bc4aedfb93b64b1"
                                   "070000000900000007000000"
                                   "09000000080000000a000000";

static uint8_t hex_digit(char ch) { return (uint8_t)(ch <= '9' ? ch - '0' : ch - 'a' + 10); }

static bool get_snapshot(void *context, companion_u5_ota_joint_snapshot_t *snapshot) {
    fixture_t *f = context;
    *snapshot = f->snapshot;
    snapshot->observed_at_ms = f->now - f->local_age;
    snapshot->peer_observed_at_ms = f->now - f->peer_age;
    return f->snapshot_ok;
}

static uint32_t get_time(void *context) { return ((fixture_t *)context)->now; }

static companion_u5_ota_decision_read_t read_decision(void *context, uint8_t *body) {
    fixture_t *f = context;
    ++f->reads;
    f->now += f->read_delay;
    if (f->reads == f->fail_read_number) {
        return COMPANION_U5_OTA_DECISION_ERROR;
    }
    if (f->record_state == COMPANION_U5_OTA_DECISION_PRESENT) {
        memcpy(body, f->record, sizeof(f->record));
    }
    return f->record_state;
}

static bool write_decision(void *context, const uint8_t *body) {
    fixture_t *f = context;
    ++f->writes;
    f->ordering_error |= f->snapshot.peer_confirmed || f->snapshot.local_confirmed ||
                         !f->snapshot.peer_decision_durable ||
                         f->record_state != COMPANION_U5_OTA_DECISION_EMPTY;
    f->now += f->write_delay;
    if (!f->write_ok) {
        return false;
    }
    memcpy(f->record, body, sizeof(f->record));
    if (f->corrupt_write_at >= 0) {
        f->record[f->corrupt_write_at] ^= 1U;
    }
    f->record_state = COMPANION_U5_OTA_DECISION_PRESENT;
    return true;
}

static bool confirm_image(void *context) {
    fixture_t *f = context;
    ++f->confirms;
    f->ordering_error |= f->record_state != COMPANION_U5_OTA_DECISION_PRESENT ||
                         memcmp(f->record, f->admitted, sizeof(f->record)) != 0 ||
                         !f->snapshot.peer_confirmed;
    f->now += f->confirm_delay;
    if (!f->confirm_ok) {
        return false;
    }
    if (f->confirm_visible) {
        f->snapshot.local_confirmed = true;
        f->snapshot.local_candidate = false;
    }
    return true;
}

static companion_u5_ota_joint_io_t io_for(fixture_t *f) {
    return (companion_u5_ota_joint_io_t){
        .snapshot = get_snapshot,
        .now_ms = get_time,
        .read_decision = read_decision,
        .write_decision = write_decision,
        .confirm_image = confirm_image,
        .context = f,
    };
}

static bool setup(fixture_t *f, companion_u5_ota_boot_control_t *control) {
    *f = (fixture_t){
        .snapshot_ok = true,
        .write_ok = true,
        .confirm_ok = true,
        .confirm_visible = true,
        .corrupt_write_at = -1,
        .record_state = COMPANION_U5_OTA_DECISION_EMPTY,
    };
    for (size_t i = 0U; i < sizeof(f->admitted); ++i) {
        f->admitted[i] = (uint8_t)((hex_digit(decision_hex[i * 2U]) << 4U) |
                                   hex_digit(decision_hex[i * 2U + 1U]));
    }
    f->snapshot.health = (companion_u5_ota_boot_health_t){true, true, true, true};
    f->snapshot.local_candidate = true;
    f->snapshot.peer_decision_durable = true;
    memcpy(f->snapshot.peer_decision, f->admitted, sizeof(f->admitted));
    memcpy(f->snapshot.running_hashes, f->admitted + 176U, 64U);
    f->snapshot.running_counters[0] = 8U;
    f->snapshot.running_counters[1] = 10U;
    memset(f->snapshot.session, 0x3a, sizeof(f->snapshot.session));
    companion_u5_ota_joint_io_t io = io_for(f);
    return companion_u5_ota_boot_control_init(control, f->admitted, f->snapshot.session, &io);
}

static bool healthy_window(fixture_t *f, companion_u5_ota_boot_control_t *control) {
    CHECK(!companion_u5_ota_boot_control_poll(control));
    for (unsigned i = 1U; i <= 60U; ++i) {
        f->now += 1000U;
        CHECK(companion_u5_ota_boot_control_poll(control) == (i == 60U));
    }
    return true;
}

static bool prepare_fixture(fixture_t *f, companion_u5_ota_boot_control_t *control) {
    CHECK(setup(f, control));
    CHECK(healthy_window(f, control));
    CHECK(companion_u5_ota_boot_control_prepare(control, f->admitted));
    CHECK(f->writes == 1U && f->confirms == 0U && !f->ordering_error);
    return true;
}

static bool test_health_cannot_confirm(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(setup(&f, &control));
    f.now = 60000U;
    CHECK(healthy_window(&f, &control));
    for (unsigned i = 0U; i < 600U; ++i) {
        f.now += 1000U;
        CHECK(companion_u5_ota_boot_control_poll(&control));
        CHECK(!companion_u5_ota_boot_control_confirm(&control));
    }
    CHECK(f.writes == 0U && f.confirms == 0U && f.reads == 0U);
    return true;
}

static bool test_gap_wrap_backward_and_boundary(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(setup(&f, &control));
    f.now = UINT32_MAX - 30000U;
    CHECK(healthy_window(&f, &control));
    f.now += 2000U;
    CHECK(companion_u5_ota_boot_control_poll(&control));
    f.now += 2001U;
    CHECK(healthy_window(&f, &control));
    --f.now;
    CHECK(healthy_window(&f, &control));
    f.now += UINT32_C(0x80000000);
    CHECK(healthy_window(&f, &control));
    CHECK(f.confirms == 0U && f.writes == 0U);
    return true;
}

static bool test_bad_samples_reset_health(void) {
    for (unsigned mode = 0U; mode < 16U; ++mode) {
        fixture_t f;
        companion_u5_ota_boot_control_t control;
        CHECK(setup(&f, &control));
        CHECK(healthy_window(&f, &control));
        const companion_u5_ota_joint_snapshot_t saved = f.snapshot;
        switch (mode) {
        case 0U:
            f.snapshot.health.stable_power = false;
            break;
        case 1U:
            f.snapshot.health.runtime_healthy = false;
            break;
        case 2U:
            f.snapshot.health.link_healthy = false;
            break;
        case 3U:
            f.snapshot.health.pair_compatible = false;
            break;
        case 4U:
            f.snapshot.session[0] ^= 1U;
            break;
        case 5U:
            f.snapshot.running_hashes[0][31] ^= 1U;
            break;
        case 6U:
            f.snapshot.running_hashes[1][0] ^= 1U;
            break;
        case 7U:
            ++f.snapshot.running_counters[0];
            break;
        case 8U:
            ++f.snapshot.running_counters[1];
            break;
        case 9U:
            f.snapshot.local_candidate = false;
            break;
        case 10U:
            f.snapshot.local_confirmed = true;
            break;
        case 11U:
            f.local_age = 2001U;
            break;
        case 12U:
            f.peer_age = 2001U;
            break;
        case 13U:
            f.local_age = UINT32_MAX;
            break;
        case 14U:
            f.peer_age = UINT32_MAX;
            break;
        default:
            f.snapshot_ok = false;
            break;
        }
        CHECK(!companion_u5_ota_boot_control_poll(&control));
        CHECK(!control.healthy_window_active);
        f.snapshot = saved;
        f.local_age = 0U;
        f.peer_age = 0U;
        f.snapshot_ok = true;
        CHECK(healthy_window(&f, &control));
        CHECK(f.writes == 0U && f.confirms == 0U);
    }
    return true;
}

static bool test_decision_and_peer_exactness(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(setup(&f, &control));
    CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(f.writes == 0U);
    CHECK(healthy_window(&f, &control));
    for (size_t i = 0U; i < sizeof(f.admitted); ++i) {
        uint8_t wrong[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
        memcpy(wrong, f.admitted, sizeof(wrong));
        wrong[i] ^= 1U;
        CHECK(!companion_u5_ota_boot_control_prepare(&control, wrong));
        f.snapshot.peer_decision[i] ^= 1U;
        CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
        f.snapshot.peer_decision[i] ^= 1U;
    }
    f.snapshot.peer_decision_durable = false;
    CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(f.writes == 0U && f.confirms == 0U && f.reads == 0U);
    f.snapshot.peer_decision_durable = true;
    CHECK(companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(f.writes == 1U);
    CHECK(!companion_u5_ota_boot_control_confirm(&control));
    f.snapshot.peer_confirmed = true;
    CHECK(companion_u5_ota_boot_control_confirm(&control));
    CHECK(companion_u5_ota_boot_control_confirm(&control));
    CHECK(companion_u5_ota_boot_control_poll(&control));
    CHECK(f.confirms == 1U && !f.ordering_error);
    return true;
}

static bool test_storage_failures_latch(void) {
    for (unsigned mode = 0U; mode < 5U; ++mode) {
        fixture_t f;
        companion_u5_ota_boot_control_t control;
        CHECK(setup(&f, &control));
        CHECK(healthy_window(&f, &control));
        switch (mode) {
        case 0U:
            f.fail_read_number = 1U;
            break;
        case 1U:
            f.fail_read_number = 2U;
            break;
        case 2U:
            f.write_ok = false;
            break;
        case 3U:
            f.record_state = COMPANION_U5_OTA_DECISION_PRESENT;
            memset(f.record, 0xaa, sizeof(f.record));
            break;
        default:
            f.snapshot.peer_confirmed = true;
            break;
        }
        CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
        CHECK(control.state == COMPANION_U5_OTA_CONFIRM_FAULT);
        const unsigned writes = f.writes;
        f.fail_read_number = 0U;
        f.write_ok = true;
        CHECK(!companion_u5_ota_boot_control_poll(&control));
        CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
        CHECK(!companion_u5_ota_boot_control_confirm(&control));
        CHECK(f.writes == writes && f.confirms == 0U && !f.ordering_error);
    }
    for (size_t i = 0U; i < COMPANION_U5_OTA_JOINT_DECISION_BYTES; ++i) {
        fixture_t f;
        companion_u5_ota_boot_control_t control;
        CHECK(setup(&f, &control));
        CHECK(healthy_window(&f, &control));
        f.corrupt_write_at = (int)i;
        CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
        CHECK(control.state == COMPANION_U5_OTA_CONFIRM_FAULT && f.confirms == 0U);
    }
    return true;
}

static bool test_restart_and_lost_ack(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(prepare_fixture(&f, &control));
    companion_u5_ota_joint_io_t io = io_for(&f);
    f.snapshot.peer_confirmed = true;
    CHECK(companion_u5_ota_boot_control_init(&control, f.admitted, f.snapshot.session, &io));
    CHECK(!companion_u5_ota_boot_control_confirm(&control));
    CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(healthy_window(&f, &control));
    CHECK(companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(f.writes == 1U);
    CHECK(companion_u5_ota_boot_control_confirm(&control));
    CHECK(f.confirms == 1U && !f.ordering_error);
    return true;
}

static bool test_late_storage_restarts_health(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(setup(&f, &control));
    CHECK(healthy_window(&f, &control));
    f.read_delay = 2001U;
    CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(f.writes == 0U && f.confirms == 0U);
    f.read_delay = 0U;
    CHECK(healthy_window(&f, &control));
    f.write_delay = 2001U;
    CHECK(!companion_u5_ota_boot_control_prepare(&control, f.admitted));
    CHECK(f.writes == 1U && f.confirms == 0U);
    CHECK(control.state == COMPANION_U5_OTA_CONFIRM_DECIDED);
    f.write_delay = 0U;
    CHECK(healthy_window(&f, &control));
    CHECK(companion_u5_ota_boot_control_prepare(&control, f.admitted));
    f.snapshot.peer_confirmed = true;
    f.read_delay = 2001U;
    CHECK(!companion_u5_ota_boot_control_confirm(&control));
    CHECK(f.confirms == 0U);
    f.read_delay = 0U;
    CHECK(healthy_window(&f, &control));
    CHECK(companion_u5_ota_boot_control_confirm(&control));
    CHECK(f.writes == 1U && f.confirms == 1U);
    return true;
}

static bool test_final_confirmation_faults(void) {
    for (unsigned mode = 0U; mode < 7U; ++mode) {
        fixture_t f;
        companion_u5_ota_boot_control_t control;
        CHECK(prepare_fixture(&f, &control));
        f.snapshot.peer_confirmed = true;
        switch (mode) {
        case 0U:
            f.record_state = COMPANION_U5_OTA_DECISION_EMPTY;
            break;
        case 1U:
            f.record[100] ^= 1U;
            break;
        case 2U:
            f.fail_read_number = f.reads + 1U;
            break;
        case 3U:
            f.confirm_ok = false;
            break;
        case 4U:
            f.confirm_visible = false;
            break;
        case 5U:
            f.confirm_delay = 2001U;
            break;
        default:
            f.snapshot.local_candidate = false;
            f.snapshot.local_confirmed = true;
            break;
        }
        CHECK(!companion_u5_ota_boot_control_confirm(&control));
        CHECK(control.state == COMPANION_U5_OTA_CONFIRM_FAULT);
        const unsigned calls = f.confirms;
        CHECK(!companion_u5_ota_boot_control_confirm(&control));
        CHECK(calls == f.confirms && calls <= 1U && !f.ordering_error);
    }
    return true;
}

static bool test_peer_replay_after_prepare(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(prepare_fixture(&f, &control));
    f.snapshot.peer_confirmed = true;
    for (size_t i = 0U; i < sizeof(f.snapshot.peer_decision); ++i) {
        f.snapshot.peer_decision[i] ^= 1U;
        CHECK(!companion_u5_ota_boot_control_confirm(&control));
        f.snapshot.peer_decision[i] ^= 1U;
    }
    f.snapshot.session[0] ^= 1U;
    CHECK(!companion_u5_ota_boot_control_confirm(&control));
    f.snapshot.session[0] ^= 1U;
    CHECK(!companion_u5_ota_boot_control_confirm(&control));
    CHECK(f.confirms == 0U);
    CHECK(healthy_window(&f, &control));
    CHECK(companion_u5_ota_boot_control_confirm(&control));
    return true;
}

static bool test_bad_initialization(void) {
    fixture_t f;
    companion_u5_ota_boot_control_t control;
    CHECK(setup(&f, &control));
    companion_u5_ota_joint_io_t io = io_for(&f);
    CHECK(!companion_u5_ota_boot_control_init(NULL, f.admitted, f.snapshot.session, &io));
    CHECK(!companion_u5_ota_boot_control_init(&control, NULL, f.snapshot.session, &io));
    CHECK(!companion_u5_ota_boot_control_init(&control, f.admitted, NULL, &io));
    CHECK(!companion_u5_ota_boot_control_init(&control, f.admitted, f.snapshot.session, NULL));
    for (unsigned mode = 0U; mode < 5U; ++mode) {
        companion_u5_ota_joint_io_t bad = io;
        switch (mode) {
        case 0U:
            bad.snapshot = NULL;
            break;
        case 1U:
            bad.now_ms = NULL;
            break;
        case 2U:
            bad.read_decision = NULL;
            break;
        case 3U:
            bad.write_decision = NULL;
            break;
        default:
            bad.confirm_image = NULL;
            break;
        }
        CHECK(!companion_u5_ota_boot_control_init(&control, f.admitted, f.snapshot.session, &bad));
    }
    for (unsigned mode = 0U; mode < 16U; ++mode) {
        uint8_t bad[COMPANION_U5_OTA_JOINT_DECISION_BYTES];
        memcpy(bad, f.admitted, sizeof(bad));
        if (mode == 0U) {
            bad[0] = 0U;
        } else if (mode == 1U) {
            memset(bad + 4U, 0, 4U);
        } else if (mode == 2U) {
            memset(bad + 8U, 0xff, 4U);
        } else if (mode == 3U) {
            memset(bad + 8U, 0, 4U);
        } else if (mode < 11U) {
            static const size_t offsets[] = {12U, 44U, 80U, 112U, 144U, 176U, 208U};
            memset(bad + offsets[mode - 4U], 0, 32U);
        } else if (mode == 11U) {
            memcpy(bad + 176U, bad + 112U, 32U);
        } else if (mode == 12U) {
            memcpy(bad + 208U, bad + 144U, 32U);
        } else if (mode == 13U) {
            bad[248] = 6U;
        } else if (mode == 14U) {
            bad[256] = 7U;
        } else {
            bad[260] = 9U;
        }
        CHECK(!companion_u5_ota_boot_control_init(&control, bad, f.snapshot.session, &io));
        CHECK(!companion_u5_ota_boot_control_poll(&control));
    }
    memset(f.snapshot.session, 0, sizeof(f.snapshot.session));
    CHECK(!companion_u5_ota_boot_control_init(&control, f.admitted, f.snapshot.session, &io));
    CHECK(!companion_u5_ota_boot_control_poll(NULL));
    CHECK(!companion_u5_ota_boot_control_prepare(NULL, NULL));
    CHECK(!companion_u5_ota_boot_control_confirm(NULL));
    return true;
}

static bool test_actual_sample_gaps(void) {
    for (unsigned peer = 0U; peer < 2U; ++peer) {
        fixture_t f;
        companion_u5_ota_boot_control_t control;
        CHECK(setup(&f, &control));
        CHECK(healthy_window(&f, &control));
        uint32_t *age = peer == 0U ? &f.local_age : &f.peer_age;
        for (unsigned i = 0U; i < 2U; ++i) {
            f.now += 1000U;
            *age += 1000U;
            CHECK(companion_u5_ota_boot_control_poll(&control));
        }
        /* Polling never stopped, but the producer skipped three seconds. */
        f.now += 1000U;
        *age = 0U;
        CHECK(healthy_window(&f, &control));
        /* A fresh-looking timestamp may still move backwards. */
        *age = 1U;
        CHECK(!companion_u5_ota_boot_control_poll(&control));
        *age = 0U;
        CHECK(healthy_window(&f, &control));
        CHECK(f.writes == 0U && f.confirms == 0U);
    }
    return true;
}

int main(void) {
    if (!test_health_cannot_confirm() || !test_gap_wrap_backward_and_boundary() ||
        !test_bad_samples_reset_health() || !test_decision_and_peer_exactness() ||
        !test_storage_failures_latch() || !test_restart_and_lost_ack() ||
        !test_late_storage_restarts_health() || !test_final_confirmation_faults() ||
        !test_peer_replay_after_prepare() || !test_bad_initialization() ||
        !test_actual_sample_gaps()) {
        return 1;
    }
    printf("U5 joint confirmation: 11 fault groups PASS; owner=%zu snapshot=%zu bytes\n",
           sizeof(companion_u5_ota_boot_control_t), sizeof(companion_u5_ota_joint_snapshot_t));
    return 0;
}
