#ifndef COMPANION_S3_XIAOZHI_TRANSPORT_MAILBOX_H
#define COMPANION_S3_XIAOZHI_TRANSPORT_MAILBOX_H

#include "xiaozhi_mcp_catalog.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    XIAOZHI_TX_OPEN,
    XIAOZHI_TX_HELLO,
    XIAOZHI_TX_OPUS,
    XIAOZHI_TX_DETECT,
    XIAOZHI_TX_LISTEN,
    XIAOZHI_TX_MCP,
    XIAOZHI_TX_MCP_IMMEDIATE,
} xiaozhi_tx_kind_t;

enum { XIAOZHI_TX_IDLE, XIAOZHI_TX_PENDING, XIAOZHI_TX_DONE };

typedef enum {
    XIAOZHI_TX_WAIT,
    XIAOZHI_TX_SUCCESS,
    XIAOZHI_TX_STALE,
    XIAOZHI_TX_FAILED,
    XIAOZHI_TX_EXPIRED,
} xiaozhi_tx_result_t;

/* Single producer (service loop), single consumer (transport worker).
 * Neither side may touch the job storage while the other side owns it. */
typedef struct {
    atomic_uint state;
    atomic_uint desired_epoch;
    uint32_t epoch;
    uint32_t started_ms;
    xiaozhi_tx_kind_t kind;
    size_t bytes;
    bool ok;
    uint8_t data[COMPANION_S3_XIAOZHI_MCP_JSON_MAX];
} xiaozhi_transport_mailbox_t;

static inline bool xiaozhi_tx_ready(const xiaozhi_transport_mailbox_t *mailbox) {
    return atomic_load_explicit(&mailbox->state, memory_order_acquire) == XIAOZHI_TX_IDLE;
}

static inline bool xiaozhi_tx_pending(const xiaozhi_transport_mailbox_t *mailbox) {
    return atomic_load_explicit(&mailbox->state, memory_order_acquire) == XIAOZHI_TX_PENDING;
}

static inline void xiaozhi_tx_publish(xiaozhi_transport_mailbox_t *mailbox) {
    atomic_store_explicit(&mailbox->state, XIAOZHI_TX_PENDING, memory_order_release);
}

static inline void xiaozhi_tx_finish(xiaozhi_transport_mailbox_t *mailbox, bool ok) {
    mailbox->ok = ok;
    atomic_store_explicit(&mailbox->state, XIAOZHI_TX_DONE, memory_order_release);
}

static inline bool xiaozhi_tx_done(const xiaozhi_transport_mailbox_t *mailbox) {
    return atomic_load_explicit(&mailbox->state, memory_order_acquire) == XIAOZHI_TX_DONE;
}

static inline void xiaozhi_tx_release(xiaozhi_transport_mailbox_t *mailbox) {
    atomic_store_explicit(&mailbox->state, XIAOZHI_TX_IDLE, memory_order_release);
}

static inline uint32_t xiaozhi_tx_desired_epoch(const xiaozhi_transport_mailbox_t *mailbox) {
    return atomic_load_explicit(&mailbox->desired_epoch, memory_order_acquire);
}

static inline void xiaozhi_tx_set_epoch(xiaozhi_transport_mailbox_t *mailbox, uint32_t epoch) {
    atomic_store_explicit(&mailbox->desired_epoch, epoch, memory_order_release);
}

static inline bool xiaozhi_tx_is_current(const xiaozhi_transport_mailbox_t *mailbox,
                                         uint32_t epoch) {
    return epoch != 0U && epoch == xiaozhi_tx_desired_epoch(mailbox);
}

static inline xiaozhi_tx_result_t xiaozhi_tx_result(const xiaozhi_transport_mailbox_t *mailbox,
                                                    uint32_t now_ms, uint32_t write_deadline_ms) {
    const unsigned state = atomic_load_explicit(&mailbox->state, memory_order_acquire);
    if (state == XIAOZHI_TX_IDLE) {
        return XIAOZHI_TX_WAIT;
    }
    if (!xiaozhi_tx_is_current(mailbox, mailbox->epoch)) {
        return state == XIAOZHI_TX_DONE ? XIAOZHI_TX_STALE : XIAOZHI_TX_WAIT;
    }
    if (mailbox->kind != XIAOZHI_TX_OPEN &&
        (int32_t)(now_ms - mailbox->started_ms) >= (int32_t)write_deadline_ms) {
        return XIAOZHI_TX_EXPIRED;
    }
    if (state == XIAOZHI_TX_DONE) {
        return mailbox->ok ? XIAOZHI_TX_SUCCESS : XIAOZHI_TX_FAILED;
    }
    return XIAOZHI_TX_WAIT;
}

#endif
