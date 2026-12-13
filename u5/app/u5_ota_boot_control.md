# Joint OTA confirmation controller

The controller implements the U5 confirmation gate, not an OTA runtime endpoint.
It currently has no production caller. The integration contract is
`docs/engineering/COTA-LINK-V1.md` in the parent workspace.

One serialized task owns initialization, polling, prepare and confirm. Do not
call from an ISR or concurrently. Init requires an independently verified,
canonical 264-byte CJD1 decision body and a fresh 16-byte link session. Input
buffers must have these exact minimum sizes and must not alias the destination
controller. The controller's shape checks are not signature verification.

The snapshot callback supplies independently measured target image hashes and
counters for both boards, real boot confirmation states and an exact durable
peer decision. Its timestamps use U5's local monotonic clock. Timestamp a peer
observation when the corresponding current-session observation was received;
reading a cache must not refresh its timestamp. Aggregate runtime health covers
both boards' scheduler/watchdog, motion safety, UI/persistence and every
previously available peripheral. Missing facts remain unhealthy/unknown.

Poll accumulates 60000 ms health and never writes. Both polling gaps and actual
local/peer producer gaps above 2000 ms reset the window, as do stale, backward,
wrong-session or wrong-pair observations. A reset starts a new health window.

Prepare accepts only the exact admitted body. Journal read/write buffers are
264 bytes. EMPTY means proven unused storage, not a corrupt record fallback.
The journal owner must validate redundant history, compare immutable transaction
binding and read back persisted bytes. A missing record after either image
confirmed is a fault. Prepare returning false after IO does not prove no write
occurred; reread/reconcile before retry. Existing exact records are not rewritten.

Confirm requires that prepare succeeded, the local record still matches, pair
health is fresh and S3 actually confirmed the same candidate/decision. The image
confirmation callback must enforce local stable power and bounded Flash writes
with readback. A callback success without actual confirmed-state readback fails.
Storage/confirmation faults latch. If image_ok might have been written, recovery
must inspect actual boot state; never assume rollback remains possible.

Terminal DONE is historical success for this controller instance, not a fresh
health assertion. Reinitialize and reconcile after boot/session changes. The
external owner supplies timeouts, watchdog servicing and callback stack budgets.
There is no allocation, worker task, UART reader or hardware access in this module.

Desktop validation for task u5-cota-joint-confirm-20260906: 11 fault groups,
73 lane CTest, quality, normal target build and static resource check passed.
The unused controller is linker-discarded; its successful compile does not prove
runtime OTA memory, Flash persistence, transport or physical pair behavior.
