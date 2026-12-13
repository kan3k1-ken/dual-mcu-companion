#ifndef COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_LOGIN_TARGET_H
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_LOGIN_TARGET_H

#include "esp_err.h"
#include "espclaw_official_wechat_login.h"
#include "espclaw_provider_provisioning_owner.h"

#include <stdatomic.h>
#include <stdbool.h>

typedef struct {
    companion_s3_espclaw_official_wechat_login_t login;
    companion_s3_espclaw_provider_provisioning_owner_t *provider_owner;
    atomic_flag gate;
    bool initialized;
} companion_s3_espclaw_official_wechat_login_target_t;

bool companion_s3_espclaw_official_wechat_login_target_init(
    companion_s3_espclaw_official_wechat_login_target_t *target,
    companion_s3_espclaw_provider_provisioning_owner_t *provider_owner);

esp_err_t companion_s3_espclaw_official_wechat_login_target_start(
    companion_s3_espclaw_official_wechat_login_target_t *target,
    const companion_s3_session_grant_t *administrator, const char *account_id, bool force);
esp_err_t companion_s3_espclaw_official_wechat_login_target_get_status(
    companion_s3_espclaw_official_wechat_login_target_t *target,
    companion_s3_espclaw_official_wechat_public_status_t *status);
esp_err_t companion_s3_espclaw_official_wechat_login_target_cancel(
    companion_s3_espclaw_official_wechat_login_target_t *target);

bool companion_s3_espclaw_official_wechat_login_target_store_pending(
    const companion_s3_espclaw_official_wechat_login_target_t *target);

/* Main-loop only: report the terminal result of the exact provider-owner
 * request accepted by get_status(). The official QR session is marked
 * persisted only after stored=true. */
bool companion_s3_espclaw_official_wechat_login_target_after_provider_store(
    companion_s3_espclaw_official_wechat_login_target_t *target, bool stored);

#endif
