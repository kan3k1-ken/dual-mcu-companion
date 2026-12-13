#ifndef COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_LOGIN_H
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_LOGIN_H

#include "espclaw_provider_provisioning_request.h"
#include "session_bootstrap.h"

#include <stdatomic.h>
#include <stdbool.h>

#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_SESSION_KEY_CAPACITY (64U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_STATUS_CAPACITY (32U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_MESSAGE_CAPACITY (160U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_QR_DATA_CAPACITY (256U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_ACCOUNT_CAPACITY (64U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_USER_CAPACITY (96U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_TOKEN_CAPACITY (256U)
#define COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_BASE_URL_CAPACITY (160U)

typedef struct {
    bool active;
    bool configured;
    bool completed;
    bool persisted;
    char session_key[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_SESSION_KEY_CAPACITY];
    char status[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_STATUS_CAPACITY];
    char message[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_MESSAGE_CAPACITY];
    char qr_data_url[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_QR_DATA_CAPACITY];
    char account_id[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_ACCOUNT_CAPACITY];
    char user_id[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_USER_CAPACITY];
    char token[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_TOKEN_CAPACITY];
    char base_url[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_BASE_URL_CAPACITY];
} companion_s3_espclaw_official_wechat_raw_status_t;

/* This public view deliberately has no token member. */
typedef struct {
    bool active;
    bool configured;
    bool completed;
    bool persisted;
    char session_key[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_SESSION_KEY_CAPACITY];
    char status[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_STATUS_CAPACITY];
    char message[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_MESSAGE_CAPACITY];
    char qr_data_url[COMPANION_S3_ESPCLAW_OFFICIAL_WECHAT_QR_DATA_CAPACITY];
} companion_s3_espclaw_official_wechat_public_status_t;

typedef enum {
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_IDLE = 0,
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_WAITING,
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_QUEUE_RESERVED,
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_STORE_PENDING,
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_MARK_PENDING,
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_PERSISTED,
    COMPANION_S3_ESPCLAW_WECHAT_LOGIN_FAULT
} companion_s3_espclaw_official_wechat_login_state_t;

typedef enum {
    COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_NO_STORE = 0,
    COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_STORE_READY,
    COMPANION_S3_ESPCLAW_WECHAT_OBSERVE_REJECTED
} companion_s3_espclaw_official_wechat_observe_result_t;

typedef struct {
    companion_s3_session_grant_t administrator;
    companion_s3_espclaw_official_wechat_public_status_t public_status;
    atomic_uint state;
    atomic_flag gate;
    bool initialized;
} companion_s3_espclaw_official_wechat_login_t;

bool companion_s3_espclaw_official_wechat_login_init(
    companion_s3_espclaw_official_wechat_login_t *login);
bool companion_s3_espclaw_official_wechat_login_begin(
    companion_s3_espclaw_official_wechat_login_t *login,
    const companion_s3_session_grant_t *administrator, bool force);
void companion_s3_espclaw_official_wechat_login_cancel(
    companion_s3_espclaw_official_wechat_login_t *login);

companion_s3_espclaw_official_wechat_observe_result_t
companion_s3_espclaw_official_wechat_login_observe(
    companion_s3_espclaw_official_wechat_login_t *login,
    const companion_s3_espclaw_official_wechat_raw_status_t *raw_status,
    companion_s3_espclaw_provider_request_t *store_request,
    companion_s3_session_grant_t *administrator);

bool companion_s3_espclaw_official_wechat_login_queue_result(
    companion_s3_espclaw_official_wechat_login_t *login, bool queued);
bool companion_s3_espclaw_official_wechat_login_provider_store_result(
    companion_s3_espclaw_official_wechat_login_t *login, bool stored);
bool companion_s3_espclaw_official_wechat_login_needs_mark_persisted(
    const companion_s3_espclaw_official_wechat_login_t *login);
bool companion_s3_espclaw_official_wechat_login_mark_result(
    companion_s3_espclaw_official_wechat_login_t *login, bool marked);

companion_s3_espclaw_official_wechat_login_state_t companion_s3_espclaw_official_wechat_login_state(
    const companion_s3_espclaw_official_wechat_login_t *login);
bool companion_s3_espclaw_official_wechat_login_status(
    companion_s3_espclaw_official_wechat_login_t *login,
    companion_s3_espclaw_official_wechat_public_status_t *status);

#endif
