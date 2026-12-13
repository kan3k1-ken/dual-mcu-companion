#include "xiaozhi_interaction_target_adapter.h"

#include "xiaozhi_provisioning.h"

#include <string.h>

typedef struct {
    companion_s3_xiaozhi_interaction_target_adapter_t *adapter;
    bool (*authorize)(void *context, const companion_s3_session_grant_t *grant,
                      bool require_administrator);
    void *authorization_context;
} companion_s3_xiaozhi_interaction_target_callbacks_t;

/* This context has static target lifetime because the interaction service also
 * has static target lifetime in main.c. */
static companion_s3_xiaozhi_interaction_target_callbacks_t target_callbacks;

static bool ready(const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks) {
    return callbacks != NULL && callbacks->adapter != NULL && callbacks->adapter->initialized &&
           callbacks->adapter->target != NULL;
}

static bool authorize(void *context, const companion_s3_session_grant_t *grant,
                      bool require_administrator) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;

    return ready(callbacks) && callbacks->authorize != NULL &&
           callbacks->authorize(callbacks->authorization_context, grant, require_administrator);
}

static bool restore(void *context) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;

    return ready(callbacks) && companion_s3_xiaozhi_provisioning_load(callbacks->adapter->target);
}

static bool store(void *context, const companion_s3_xiaozhi_session_config_t *config) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;

    return ready(callbacks) && companion_s3_xiaozhi_provisioning_store(config);
}

static bool clear(void *context) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;
    if (!ready(callbacks))
        return false;
    companion_s3_xiaozhi_target_close(callbacks->adapter->target);
    companion_s3_xiaozhi_session_init(&callbacks->adapter->target->session);
    (void)memset(&callbacks->adapter->target->endpoint, 0,
                 sizeof(callbacks->adapter->target->endpoint));
    (void)memset(callbacks->adapter->target->headers, 0,
                 sizeof(callbacks->adapter->target->headers));
    callbacks->adapter->target->configured = false;
    callbacks->adapter->target->listening = false;
    return companion_s3_xiaozhi_provisioning_clear();
}

static bool configure(void *context, const companion_s3_xiaozhi_session_config_t *session) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;
    companion_s3_xiaozhi_target_config_t config;

    if (!ready(callbacks) || session == NULL) {
        return false;
    }
    config = (companion_s3_xiaozhi_target_config_t){
        .session = *session,
        .use_esp_idf_certificate_bundle = true,
    };
    return companion_s3_xiaozhi_target_configure(callbacks->adapter->target, &config);
}

static bool connect(void *context, uint32_t now_ms) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;

    return ready(callbacks) &&
           companion_s3_xiaozhi_target_connect(callbacks->adapter->target, now_ms);
}

static bool poll(void *context, uint32_t now_ms) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;

    return ready(callbacks) && companion_s3_xiaozhi_target_poll(callbacks->adapter->target, now_ms);
}

static void close(void *context) {
    const companion_s3_xiaozhi_interaction_target_callbacks_t *callbacks = context;

    if (ready(callbacks)) {
        companion_s3_xiaozhi_target_close(callbacks->adapter->target);
    }
}

bool companion_s3_xiaozhi_interaction_target_adapter_init(
    companion_s3_xiaozhi_interaction_target_adapter_t *adapter,
    companion_s3_xiaozhi_target_t *target) {
    if (adapter == NULL || target == NULL || !target->initialized ||
        !companion_s3_xiaozhi_provisioning_init()) {
        return false;
    }
    *adapter = (companion_s3_xiaozhi_interaction_target_adapter_t){
        .target = target,
        .initialized = true,
    };
    return true;
}

companion_s3_xiaozhi_interaction_callbacks_t
companion_s3_xiaozhi_interaction_target_adapter_callbacks(
    companion_s3_xiaozhi_interaction_target_adapter_t *adapter,
    bool (*authorize_callback)(void *context, const companion_s3_session_grant_t *grant,
                               bool require_administrator),
    void *authorization_context) {
    target_callbacks = (companion_s3_xiaozhi_interaction_target_callbacks_t){
        .adapter = adapter,
        .authorize = authorize_callback,
        .authorization_context = authorization_context,
    };
    return (companion_s3_xiaozhi_interaction_callbacks_t){
        .context = &target_callbacks,
        .authorize = authorize,
        .restore = restore,
        .store = store,
        .clear = clear,
        .configure = configure,
        .connect = connect,
        .poll = poll,
        .close = close,
    };
}
