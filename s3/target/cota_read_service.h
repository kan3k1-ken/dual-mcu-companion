#ifndef COMPANION_COTA_READ_SERVICE_H
#define COMPANION_COTA_READ_SERVICE_H

#include "cota_file.h"
#include "s3_cota_session_owner.h"
#include "s3_cota_snapshot.h"

typedef bool (*companion_cota_snapshot_producer_fn)(void *context,
                                                    companion_s3_cota_snapshot_t *snapshot);
typedef companion_cota_snapshot_producer_fn companion_cota_source_snapshot_producer_fn;
typedef bool (*companion_cota_successor_snapshot_producer_fn)(
    uint32_t transaction, companion_s3_cota_snapshot_t *snapshot);

typedef enum {
    COMPANION_COTA_READ_EMPTY = 0,
    COMPANION_COTA_READ_CHECKING,
    COMPANION_COTA_READ_READY
} companion_cota_read_state_t;

typedef enum {
    COMPANION_COTA_READ_ERROR_NONE = 0,
    COMPANION_COTA_READ_ERROR_SESSION,
    COMPANION_COTA_READ_ERROR_IO,
    COMPANION_COTA_READ_ERROR_HASH_UPDATE,
    COMPANION_COTA_READ_ERROR_HASH_FINISH,
    COMPANION_COTA_READ_ERROR_HASH_MISMATCH
} companion_cota_read_error_t;

typedef struct {
    companion_cota_file_reader_t reader;
    companion_cota_file_id_t package;
    mbedtls_sha256_context hash;
    uint8_t session[16];
    uint32_t transaction, checked;
    companion_cota_read_state_t state;
    companion_cota_read_error_t last_error;
    uint32_t failed_checked;
    uint8_t wire[COMPANION_S3_COTA_FRAME_BYTES];
    uint8_t data[COMPANION_S3_COTA_PAYLOAD_BYTES];
    companion_cota_snapshot_producer_fn snapshot_producer;
    void *snapshot_context;
    companion_cota_source_snapshot_producer_fn source_snapshot_producer;
    void *source_snapshot_context;
    companion_cota_successor_snapshot_producer_fn successor_snapshot_producer;
    bool authenticated_only;
} companion_cota_read_service_t;

/* Zero-initialize; serialized task owner only, no reentry, ISR or aliasing.
 * Trusted local selection/reconciliation must choose this transaction and
 * completed immutable file. This API grants READS ONLY, never joint admission.
 * Retains one file descriptor; caller must not mutate/remove the selected file.
 * Existing grant cannot be replaced: reset/reconcile before selecting again. */
bool companion_cota_read_service_select(companion_cota_read_service_t *service,
                                        companion_cota_file_store_t *store,
                                        companion_s3_cota_session_owner_t *owner,
                                        uint32_t transaction,
                                        const companion_cota_file_id_t *package);
/* Move the SAME immutable reader after the local successor verifier has
 * verified its complete outer hash and both images. No reopen or rescan.
 * Only an authenticated session can acquire or retain this read-only grant. */
bool companion_cota_read_service_adopt_verified(companion_cota_read_service_t *service,
                                                companion_cota_file_reader_t *reader,
                                                companion_s3_cota_session_owner_t *owner,
                                                uint32_t transaction,
                                                const companion_cota_file_id_t *package);
/* Revalidate at most 512 bytes per step. False closes/invalidates the reader;
 * true may still mean CHECKING. READY is published only after exact hash match.
 * Call in owner context, not a synchronous loop that starves UART dispatch. */
bool companion_cota_read_service_step(companion_cota_read_service_t *service,
                                      const companion_s3_cota_session_owner_t *owner);
void companion_cota_read_service_reset(companion_cota_read_service_t *service);
/* Bind the trusted local facts producer. The callback runs in the serialized
 * owner context and must not read UART or allocate. */
bool companion_cota_read_service_bind_snapshot(companion_cota_read_service_t *service,
                                               companion_cota_snapshot_producer_fn producer,
                                               void *context);
/* Bind a read-only, confirmed source producer used only for transaction-zero
 * first-source preflight before any package read grant or admission exists. */
bool companion_cota_read_service_bind_source_snapshot(
    companion_cota_read_service_t *service, companion_cota_source_snapshot_producer_fn producer,
    void *context);
/* Bind a read-only producer that checks its own successor package and native boot. */
bool companion_cota_read_service_bind_successor_snapshot(
    companion_cota_read_service_t *service, companion_cota_successor_snapshot_producer_fn producer);
/* Process one already decoded PACKAGE_READ request into service-owned output.
 * false means invalid envelope/API use; no response may be published. Error
 * flags=3 and uint16 payload are distinct from a successful exact data read.
 * This function supplies no replay window: caller must use session owner. */
bool companion_cota_read_service_handle(companion_cota_read_service_t *service,
                                        const companion_s3_cota_frame_t *request, uint8_t *flags,
                                        size_t *length);
/* Existing UART owner dispatch: validates current session, takes at most one
 * request, serves zero-transaction confirmed-source SNAPSHOT before selection,
 * or PACKAGE_READ/active SNAPSHOT after the immutable grant is READY. Exact
 * replies are cached; unsupported operations invalidate the session. */
bool companion_cota_read_service_poll(companion_cota_read_service_t *service,
                                      companion_s3_cota_session_owner_t *owner);

#endif
