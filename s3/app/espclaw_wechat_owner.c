#include "espclaw_wechat_owner.h"

#include <string.h>

static bool callbacks_valid(const companion_s3_espclaw_wechat_owner_config_t *config) {
    return config != NULL && config->qr_start != NULL && config->qr_status != NULL &&
           config->poll != NULL && config->authenticated != NULL && config->send_text != NULL;
}

bool companion_s3_espclaw_wechat_owner_init(
    companion_s3_espclaw_wechat_owner_t *owner,
    const companion_s3_espclaw_wechat_owner_config_t *config) {
    if (owner == NULL || !callbacks_valid(config)) {
        return false;
    }
    (void)memset(owner, 0, sizeof(*owner));
    owner->callbacks = *config;
    owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_IDLE;
    owner->initialized = true;
    return true;
}

bool companion_s3_espclaw_wechat_owner_request_qr(companion_s3_espclaw_wechat_owner_t *owner) {
    if (owner == NULL || !owner->initialized ||
        owner->state != COMPANION_S3_ESPCLAW_WECHAT_OWNER_IDLE) {
        return false;
    }
    owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_QR_START_PENDING;
    return true;
}

bool companion_s3_espclaw_wechat_owner_step(companion_s3_espclaw_wechat_owner_t *owner,
                                            uint32_t now_ms, bool network_online) {
    if (owner == NULL || !owner->initialized || now_ms == 0U) {
        return false;
    }
    owner->last_step_ms = now_ms;
    switch (owner->state) {
    case COMPANION_S3_ESPCLAW_WECHAT_OWNER_IDLE:
        return true;
    case COMPANION_S3_ESPCLAW_WECHAT_OWNER_QR_START_PENDING:
        if (!network_online || !owner->callbacks.qr_start(owner->callbacks.context, &owner->qr)) {
            owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT;
            return false;
        }
        owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_QR_WAITING;
        return true;
    case COMPANION_S3_ESPCLAW_WECHAT_OWNER_QR_WAITING:
        if (!network_online || !owner->callbacks.qr_status(owner->callbacks.context, &owner->qr)) {
            owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT;
            return false;
        }
        if (owner->qr.status == COMPANION_S3_ESPCLAW_WECHAT_QR_EXPIRED ||
            owner->qr.status == COMPANION_S3_ESPCLAW_WECHAT_QR_ERROR) {
            owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT;
            return false;
        }
        if (owner->qr.status == COMPANION_S3_ESPCLAW_WECHAT_QR_CONFIRMED &&
            owner->callbacks.authenticated(owner->callbacks.context)) {
            owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_AUTHENTICATED;
        }
        return true;
    case COMPANION_S3_ESPCLAW_WECHAT_OWNER_AUTHENTICATED:
        if (!owner->callbacks.authenticated(owner->callbacks.context)) {
            owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT;
            return false;
        }
        if (!network_online) {
            return true;
        }
        if (!owner->callbacks.poll(owner->callbacks.context)) {
            owner->state = COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT;
            return false;
        }
        return true;
    case COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT:
    default:
        return false;
    }
}

bool companion_s3_espclaw_wechat_owner_send_text(companion_s3_espclaw_wechat_owner_t *owner,
                                                 const char *chat_id, const char *context_token,
                                                 const char *text) {
    if (owner == NULL || !owner->initialized ||
        owner->state != COMPANION_S3_ESPCLAW_WECHAT_OWNER_AUTHENTICATED || chat_id == NULL ||
        context_token == NULL || text == NULL) {
        return false;
    }
    return owner->callbacks.send_text(owner->callbacks.context, chat_id, context_token, text);
}

companion_s3_espclaw_wechat_owner_state_t
companion_s3_espclaw_wechat_owner_state(const companion_s3_espclaw_wechat_owner_t *owner) {
    return owner == NULL ? COMPANION_S3_ESPCLAW_WECHAT_OWNER_FAULT : owner->state;
}

const companion_s3_espclaw_wechat_qr_t *
companion_s3_espclaw_wechat_owner_qr(const companion_s3_espclaw_wechat_owner_t *owner) {
    return owner == NULL ? NULL : &owner->qr;
}
