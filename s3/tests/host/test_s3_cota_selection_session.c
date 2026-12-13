#include "s3_cota_session_owner.h"
#include <stdio.h>
#include <string.h>
static companion_s3_cota_session_owner_t cota_session_owner;
static uint32_t now_ms, cota_first_started_ms;
static uint32_t cota_successor_health_started_ms, cota_successor_install_ready_ms;
static bool cota_successor_health_active, cota_successor_install_ready;
static unsigned cancelled, advanced, failures, checks;
static void cota_first_selection_cancel(const char *reason) {
    (void)reason;
    ++cancelled;
}
#include "selection-session.inc"
static void check(const char *name, companion_s3_cota_session_state_t state, bool initialized,
                  bool authenticated, bool session_present, uint32_t elapsed,
                  unsigned expected_cancel, unsigned expected_advance) {
    memset(&cota_session_owner, 0, sizeof(cota_session_owner));
    cota_session_owner.initialized = initialized;
    cota_session_owner.authenticated = authenticated;
    cota_session_owner.state = state;
    cota_session_owner.session[0] = session_present ? 1U : 0U;
    cota_first_started_ms = UINT32_MAX - 10U;
    now_ms = cota_first_started_ms + elapsed;
    cancelled = advanced = 0U;
    production_selection_session_guard();
    ++checks;
    if (cancelled != expected_cancel || advanced != expected_advance) {
        ++failures;
        printf("FAIL %s: cancel=%u advance=%u\n", name, cancelled, advanced);
    }
}

static void check_probe(const char *name, bool busy, bool persisted, bool revalidated, bool joint,
                        bool admit, bool successor, bool expected) {
    ++checks;
    if (cota_idle_probe_allowed(busy, persisted, revalidated, joint, admit, successor) !=
        expected) {
        ++failures;
        printf("FAIL %s: incorrect idle probe scheduling\n", name);
    }
}

static void check_fact(const char *name, bool actual, bool expected) {
    ++checks;
    if (actual != expected) {
        ++failures;
        printf("FAIL %s: incorrect successor time gate\n", name);
    }
}

int main(void) {
    check("idle ready", COMPANION_S3_COTA_SESSION_ESTABLISHED, true, true, true, 100U, 0U, 1U);
    check("normal pending SNAPSHOT", COMPANION_S3_COTA_SESSION_WAIT_OPERATION, true, true, true,
          100U, 0U, 0U);
    check("normal unconsumed HEALTH reply", COMPANION_S3_COTA_SESSION_RESPONSE_READY, true, true,
          true, 100U, 0U, 0U);
    check("session idle lost", COMPANION_S3_COTA_SESSION_IDLE, true, true, true, 100U, 1U, 0U);
    check("new handshake", COMPANION_S3_COTA_SESSION_WAIT_RESPONSE, true, true, true, 100U, 1U, 0U);
    check("recovery", COMPANION_S3_COTA_SESSION_RECOVERY, true, true, true, 100U, 1U, 0U);
    check("uninitialized", COMPANION_S3_COTA_SESSION_ESTABLISHED, false, true, true, 100U, 1U, 0U);
    check("unauthenticated", COMPANION_S3_COTA_SESSION_ESTABLISHED, true, false, true, 100U, 1U,
          0U);
    check("unauthenticated pending", COMPANION_S3_COTA_SESSION_WAIT_OPERATION, true, false, true,
          100U, 1U, 0U);
    check("missing session", COMPANION_S3_COTA_SESSION_ESTABLISHED, true, true, false, 100U, 1U,
          0U);
    check("deadline boundary idle", COMPANION_S3_COTA_SESSION_ESTABLISHED, true, true, true,
          120000U, 0U, 1U);
    check("deadline boundary pending", COMPANION_S3_COTA_SESSION_WAIT_OPERATION, true, true, true,
          120000U, 0U, 0U);
    check("idle timeout", COMPANION_S3_COTA_SESSION_ESTABLISHED, true, true, true, 120001U, 1U, 0U);
    check("pending timeout", COMPANION_S3_COTA_SESSION_WAIT_OPERATION, true, true, true, 120001U,
          1U, 0U);
    check("reply timeout", COMPANION_S3_COTA_SESSION_RESPONSE_READY, true, true, true, 120001U, 1U,
          0U);
    check_probe("idle", false, false, false, false, false, false, true);
    check_probe("queued or checking", true, false, false, false, false, false, false);
    check_probe("immutable read grant checking", true, true, true, false, false, false, false);
    check_probe("persisted selection lost its grant", true, true, false, false, false, false, true);
    check_probe("joint admission complete", true, true, true, true, false, false, true);
    check_probe("active ADMIT", false, false, false, true, true, false, false);
    check_probe("successor owns UART despite terminal predecessor", true, true, true, true, false,
                true, false);
    cota_successor_health_started_ms = UINT32_MAX - 100U;
    cota_successor_health_active = true;
    check_fact("first HEALTH before cutoff across tick wrap",
               cota_successor_first_health_expired(9898U), false);
    check_fact("first HEALTH at cutoff across tick wrap",
               cota_successor_first_health_expired(9899U), true);
    check_fact("INSTALL without successful HEALTH", cota_successor_install_request_is_new(2U, 5U),
               false);
    cota_successor_install_ready = true;
    cota_successor_install_ready_ms = UINT32_MAX - 2U;
    check_fact("completed HEALTH disables first-sample timeout",
               cota_successor_first_health_expired(11000U), false);
    check_fact("INSTALL submitted before HEALTH",
               cota_successor_install_request_is_new(UINT32_MAX - 3U, 5U), false);
    check_fact("INSTALL submitted in same tick as HEALTH",
               cota_successor_install_request_is_new(UINT32_MAX - 2U, 5U), false);
    check_fact("INSTALL submitted after HEALTH across tick wrap",
               cota_successor_install_request_is_new(2U, 5U), true);
    printf("Production selection/session getter: %u checks, %u failures\n", checks, failures);
    return failures == 0U ? 0 : 1;
}
