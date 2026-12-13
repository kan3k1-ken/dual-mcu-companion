#ifndef COMPANION_U5_COTA_READER_H
#define COMPANION_U5_COTA_READER_H

#include "u5_cota_link.h"
#include "u5_cota_package.h"

typedef enum {
    U5_COTA_READER_IDLE = 0,
    U5_COTA_READER_WAIT,
    U5_COTA_READER_READY,
    U5_COTA_READER_ERROR,
    U5_COTA_READER_FAILED
} u5_cota_reader_state_t;

typedef struct {
    u5_cota_tx_window_t *tx;
    uint8_t session[16], package_hash[32];
    uint32_t transaction, package_bytes;
    uint8_t response[U5_COTA_MAX_FRAME_BYTES];
    size_t response_length, count;
    uint8_t error;
    u5_cota_reader_state_t state;
} u5_cota_reader_t;

/* Initialize a NEW reader on the existing established outbound window. Never
 * resets its sequence. Local owner supplies the exact selected package/tx after
 * HELLO/reconciliation; no peer field is trusted as installation authority.
 * Caller must invalidate a pending old reader before replacing it. Single owner,
 * no alias/reentrancy; tx cannot serve other requests during an active read. */
bool u5_cota_reader_init(u5_cota_reader_t *reader, u5_cota_tx_window_t *tx, uint32_t transaction,
                         const uint8_t hash[32], uint32_t bytes);
void u5_cota_reader_invalidate(u5_cota_reader_t *reader);
bool u5_cota_reader_start(u5_cota_reader_t *reader, uint32_t offset, size_t count,
                          uint32_t timeout_ms);
u5_cota_tx_result_t u5_cota_reader_next(u5_cota_reader_t *reader, uint32_t now_ms,
                                        const uint8_t **wire, size_t *length);
/* Only response frames belong here; reverse requests go to independent inbound
 * owner. Exact last duplicates are ignored. Invalid/mismatched replies revoke
 * the window; typed errors complete without supplying data. */
bool u5_cota_reader_receive(u5_cota_reader_t *reader, const uint8_t *wire, size_t length,
                            uint32_t now_ms);
bool u5_cota_reader_take(u5_cota_reader_t *reader, uint8_t *out, size_t capacity);

/* Bounded synchronous bridge for the existing verifier. Pump must return within
 * its local budget, service the SAME UART owner and required health/safety work,
 * route replies to reader_receive and report parser/session loss as false.
 * Never wait for this calling task in another callback or start a second reader.
 * No callback may reenter read/verify or change tx ownership/package selection.
 * A false/partial send invalidates the session. max_pumps bounds even a stopped
 * clock; timeout_ms uses local monotonic time and existing four-send policy. */
typedef struct {
    u5_cota_reader_t *reader;
    bool (*clock)(void *context, uint32_t *now_ms);
    bool (*send)(void *context, const uint8_t *wire, size_t length);
    bool (*pump)(void *context, u5_cota_reader_t *reader);
    void *context;
    uint32_t timeout_ms, max_pumps;
    bool active;
} u5_cota_reader_adapter_t;

/* False leaves destination unspecified; caller must discard all bytes. */
bool u5_cota_reader_read(void *context, uint32_t offset, uint8_t *out, size_t bytes);
/* First independently checks exact outer hash, then signed COTA/both image
 * hashes with trusted local policy. Does not verify boot image signatures,
 * persist admission, stage Flash, activate or confirm either board. */
companion_u5_cota_result_t u5_cota_reader_verify(u5_cota_reader_adapter_t *adapter,
                                                 const companion_u5_cota_policy_t *policy,
                                                 companion_u5_cota_workspace_t *workspace,
                                                 companion_u5_cota_manifest_t *manifest);

#endif
