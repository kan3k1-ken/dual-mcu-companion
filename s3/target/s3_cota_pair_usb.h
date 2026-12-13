#ifndef COMPANION_S3_COTA_PAIR_USB_H
#define COMPANION_S3_COTA_PAIR_USB_H
#include <stdbool.h>
#include <stdint.h>

/* Existing main-task owner only. The callback independently proves current
 * USB qualification scope, confirmed clean source/floor and durable idle
 * Admission/joint/decision/install/read/selection owners. It cannot depend on
 * an already-paired session, which is what this first provisioning creates.
 * No new task, HTTP endpoint, UART reader or generated secret is introduced. */
typedef bool (*companion_s3_pair_usb_idle_fn)(void *);
bool companion_s3_pair_usb_init(companion_s3_pair_usb_idle_fn, void *);
/* True pauses normal outgoing COTA dispatch; common RX/timeouts/reconnect and
 * draining the already-pending snapshot/health response must continue. */
bool companion_s3_pair_usb_poll(uint32_t now_ms);
bool companion_s3_pair_usb_busy(void);
/* Main-owner-only bounded JSONL-v1 diagnostic. Unauthenticated, never an
 * admission/source authority. Default OFF; no independent console/task. */
void companion_s3_pair_usb_observe(uint32_t now_ms, uint32_t stage, uint32_t gate);
#endif
