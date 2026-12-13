#include "u5_cota_admit.h"

#include <string.h>
#include <tinycrypt/sha256.h>

static uint32_t read32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8U | (uint32_t)p[2] << 16U | (uint32_t)p[3] << 24U;
}
static void write32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0U; i < 4U; ++i)
        p[i] = (uint8_t)(value >> (8U * i));
}
static bool nonzero(const uint8_t *p, size_t n) {
    uint8_t bits = 0U;
    for (size_t i = 0U; i < n; ++i)
        bits |= p[i];
    return bits != 0U;
}
static bool live(const u5_cota_admit_t *a) {
    uint8_t session[U5_COTA_SESSION_BYTES];
    return a != NULL && a->initialized && a->owner != NULL &&
           a->owner->state == U5_COTA_OWNER_ACTIVE && a->owner->outgoing.initialized &&
           a->owner->uart != NULL && a->owner->uart->cota_delivery_enabled &&
           !a->owner->uart->cota_quarantined &&
           (uint32_t)atomic_load_explicit(&a->owner->uart->rx_discontinuity_sequence,
                                          memory_order_acquire) == a->owner->generation &&
           u5_cota_session_owner_session(a->owner, session) &&
           (!a->selected_valid || memcmp(a->session, session, sizeof(session)) == 0);
}
bool u5_cota_admit_init(u5_cota_admit_t *a, u5_cota_session_owner_t *owner,
                        const u5_cota_admit_config_t *config) {
    if (a == NULL || a->initialized || owner == NULL || config == NULL ||
        config->eligible == NULL || config->step == NULL || config->publish == NULL ||
        config->abort == NULL || config->deadline_ms == 0U || config->deadline_ms > INT32_MAX)
        return false;
    memset(a, 0, sizeof(*a));
    a->config = *config;
    a->owner = owner;
    a->initialized = true;
    return true;
}
void u5_cota_admit_invalidate(u5_cota_admit_t *a) {
    if (a != NULL && a->initialized) {
        if (a->selected_valid)
            a->config.abort(a->config.context);
        u5_cota_session_owner_invalidate(a->owner);
        a->selected_valid = false;
        a->clock_started = false;
        memset(&a->progress, 0, sizeof(a->progress));
        memset(a->manifest, 0, sizeof(a->manifest));
        memset(a->binding, 0, sizeof(a->binding));
    }
}
static bool selection(const u5_cota_frame_t *f, u5_cota_admit_selection_t *s) {
    const uint8_t *p = f->payload;
    if (f->operation != 3U || f->flags != 0U || f->transaction == 0U || p == NULL ||
        f->payload_length != U5_COTA_ADMIT_REQUEST_BYTES || memcmp(p, "CAD1", 4U) != 0 ||
        (p[4] != 1U && p[4] != 2U) || nonzero(p + 5U, 3U) || !nonzero(p + 8U, 32U) ||
        !nonzero(p + 48U, 32U) || read32(p + 40U) <= 8192U ||
        read32(p + 40U) > COMPANION_U5_COTA_MAX_PACKAGE_BYTES)
        return false;
    memcpy(s->package, p + 8U, 32U);
    memcpy(s->policy, p + 48U, 32U);
    s->bytes = read32(p + 40U);
    s->epoch = read32(p + 44U);
    s->transaction = f->transaction;
    return true;
}
static bool same(const u5_cota_admit_selection_t *a, const u5_cota_admit_selection_t *b) {
    return a->transaction == b->transaction && a->bytes == b->bytes && a->epoch == b->epoch &&
           memcmp(a->package, b->package, 32U) == 0 && memcmp(a->policy, b->policy, 32U) == 0;
}
static bool respond(u5_cota_admit_t *a, size_t n, uint8_t error, uint8_t action) {
    memset(a->response, 0, sizeof(a->response));
    if (error != 0U) {
        a->response[0] = error;
        return u5_cota_session_owner_respond(a->owner, a->request, n, 3U, a->response, 2U);
    }
    uint8_t *p = a->response;
    memcpy(p, "CAR1", 4U);
    p[4] = action;
    p[5] = (uint8_t)a->progress.state;
    p[6] = (uint8_t)a->progress.reason;
    memcpy(p + 8U, a->selected.package, 32U);
    write32(p + 40U, a->selected.bytes);
    write32(p + 44U, a->selected.epoch);
    memcpy(p + 48U, a->selected.policy, 32U);
    write32(p + 80U, a->progress.checked);
    memcpy(p + 88U, a->manifest, 32U);
    memcpy(p + 120U, a->binding, 32U);
    return u5_cota_session_owner_respond(a->owner, a->request, n, 1U, p, sizeof(a->response));
}
static bool handle(u5_cota_admit_t *a, size_t n, uint32_t now) {
    u5_cota_frame_t frame;
    u5_cota_admit_selection_t selected;
    if (!u5_cota_session_owner_decode(a->owner, a->request, n, &frame) || frame.operation != 3U)
        return false;
    if (!selection(&frame, &selected))
        return respond(a, n, 1U, 0U);
    if (a->selected_valid)
        return respond(a, n, same(&a->selected, &selected) ? 0U : 2U, frame.payload[4]);
    if (frame.payload[4] == 2U || !a->config.eligible(a->config.context, &selected))
        return live(a) && respond(a, n, 3U, 0U);
    if (!live(a) || !u5_cota_session_owner_select_read(a->owner, selected.transaction,
                                                       selected.package, selected.bytes)) {
        a->config.abort(a->config.context);
        return false;
    }
    a->selected = selected;
    a->selected_valid = true;
    memcpy(a->session, frame.session, sizeof(a->session));
    a->progress.state = U5_COTA_ADMIT_CHECKING;
    a->started_ms = now;
    return respond(a, n, 0U, frame.payload[4]);
}
static void reject(u5_cota_admit_t *a, uint16_t reason) {
    a->config.abort(a->config.context);
    a->progress.state = U5_COTA_ADMIT_REJECTED;
    a->progress.reason = reason;
    memset(a->progress.body, 0, sizeof(a->progress.body));
    memset(a->manifest, 0, sizeof(a->manifest));
    memset(a->binding, 0, sizeof(a->binding));
}
static bool valid_body(const u5_cota_admit_t *a) {
    const uint8_t *p = a->progress.body;
    if (memcmp(p, "CJD1", 4U) != 0 || read32(p + 4U) != a->selected.transaction ||
        read32(p + 8U) != a->selected.bytes || memcmp(p + 12U, a->selected.package, 32U) != 0 ||
        read32(p + 76U) != a->selected.epoch || memcmp(p + 80U, a->selected.policy, 32U) != 0)
        return false;
    const size_t hashes[] = {44U, 112U, 144U, 176U, 208U};
    for (size_t i = 0U; i < sizeof(hashes) / sizeof(hashes[0]); ++i)
        if (!nonzero(p + hashes[i], 32U))
            return false;
    for (unsigned i = 0U; i < 2U; ++i)
        if (read32(p + 240U + i * 4U) > read32(p + 248U + i * 4U) ||
            read32(p + 248U + i * 4U) >= read32(p + 256U + i * 4U))
            return false;
    return true;
}
static bool advance(u5_cota_admit_t *a, uint32_t now) {
    if (!a->selected_valid || a->progress.state != U5_COTA_ADMIT_CHECKING)
        return true;
    if (now - a->started_ms >= a->config.deadline_ms) {
        reject(a, 7U);
        return live(a);
    }
    uint32_t checked = a->progress.checked;
    if (!a->config.step(a->config.context, &a->selected, &a->progress)) {
        a->progress.checked = checked;
        reject(a, 5U);
        return live(a);
    }
    if (!live(a))
        return false;
    if (a->progress.checked < checked || a->progress.checked > a->selected.bytes ||
        a->progress.state < U5_COTA_ADMIT_CHECKING || a->progress.state > U5_COTA_ADMIT_REJECTED)
        return false;
    if (a->progress.state == U5_COTA_ADMIT_REJECTED) {
        if (a->progress.reason < 1U || a->progress.reason > 7U)
            return false;
        reject(a, a->progress.reason);
        return live(a);
    }
    if (a->progress.reason != 0U)
        return false;
    if (a->progress.state == U5_COTA_ADMIT_CHECKING)
        return !nonzero(a->progress.body, sizeof(a->progress.body));
    if (a->progress.checked != a->selected.bytes || !valid_body(a))
        return false;
    struct tc_sha256_state_struct sha;
    static const uint8_t domain[] = "COTA-ADMISSION-V1";
    if (tc_sha256_init(&sha) != 1 || tc_sha256_update(&sha, domain, sizeof(domain)) != 1 ||
        tc_sha256_update(&sha, a->progress.body, sizeof(a->progress.body)) != 1 ||
        tc_sha256_final(a->binding, &sha) != 1)
        return false;
    if (!a->config.publish(a->config.context, &a->selected, a->progress.body,
                           sizeof(a->progress.body))) {
        reject(a, 6U);
        return live(a);
    }
    if (!live(a))
        return false;
    memcpy(a->manifest, a->progress.body + 44U, sizeof(a->manifest));
    return true;
}
bool u5_cota_admit_poll(u5_cota_admit_t *a, uint32_t now_ms) {
    if (a == NULL || !a->initialized)
        return false;
    if (!live(a)) {
        u5_cota_admit_invalidate(a);
        return false;
    }
    if (a->clock_started && now_ms - a->observed_ms > INT32_MAX) {
        u5_cota_admit_invalidate(a);
        return false;
    }
    a->observed_ms = now_ms;
    a->clock_started = true;
    size_t length = 0U;
    bool selected_before = a->selected_valid;
    bool ok = true;
    if (u5_cota_session_owner_take(a->owner, a->request, sizeof(a->request), &length))
        ok = handle(a, length, now_ms);
    if (ok && selected_before)
        ok = advance(a, now_ms);
    if (!ok || !live(a)) {
        u5_cota_admit_invalidate(a);
        return false;
    }
    return true;
}
