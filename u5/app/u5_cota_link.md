# COTA link integration boundary

Task: u5-cota-link-20260910. This module implements only the COTA-LINK-V1
wire envelope, bounded stream delivery, inbound replay and outbound retry windows.
It is not a complete OTA endpoint and currently has no live UART caller.

## Ownership

One task owns all instances. No ISR, allocation, blocking or peripheral I/O
occurs here. Encode requires nonoverlapping frame/payload and output storage.
Decode and peek borrow payload storage; retain it until the handler is done.
Initialize/reset every object before use. Invalid request initialization clears
the window; valid initialization supports a session borrowed from that window.

Only feed OTA bytes selected by the common normal UART owner. A ready stream
stops consumption; retain the unconsumed suffix and reset after delivery.
UART discontinuity requires stream reset, session invalidation and actual
boot/journal reconciliation. Corrupt frames never publish; a corrupt bounded
length may absorb following bytes, so the owner must supply timeout recovery.
Never scan an OTA payload with the legacy embedded-frame recovery algorithm.

Only NEW dispatches a business handler. PENDING does not redispatch. REPLAY
sends window.response[0..response_length) exactly. A different request cannot
replace a pending request. Completion must match operation, transaction,
session and sequence; an already cached response is immutable. Sequence
exhaustion requires a fresh session. HELLO matching includes its echoed nonce,
but cryptographic RNG/SHA session creation and HELLO retry ownership are external.

## Desktop verification

Four public integration vectors round-trip byte-for-byte. Tests cover all
single-bit corruptions/truncations, semantic failures with recomputed CRC,
unchanged failed decode output, all frame split points, bytewise delivery,
concatenation/backpressure, nested sync isolation, replay conflicts, stale
sessions, pending displacement, error responses and sequence exhaustion.
The lane runner invokes this test before its existing 73 CTest cases.

CubeCLT GCC 14.3.1 Debug object sizes: stream 560 bytes; request window 1128
bytes. Local stack frames: reset 16, init 40, encode 40, decode 72, feed 72,
receive 64, finish 96 bytes. These exclude callees. Keep the large instances
in persistent owner storage and measure the actual task stack when bound.
In-place reset avoids the former 576/2296-byte aggregate initialization frames.

Quality, target build, host suite and static resources passed for the source
at 5da2543e94b4334f9210cbe98b1bde6086a5b597. The link functions are discarded by
the linker because there is no runtime caller. A subsequent documentation-only
checkpoint does not change that verified source. The existing WIP-built ELF
is diagnostic-only; it is not a release/HIL image.

## Remaining delivery

Normal UART multiplexer/DMA, fresh session handshake and outbound retry owner,
operation payload schemas, independently signed package admission, protected
journals, actual boot facts, trial/recovery/confirmation and physical joint OTA
still require implementation and evidence. A 512-byte envelope payload is not
a 512-byte image chunk plus metadata; resolve the shared schema before staging.
CRC and session identity are not signature or admission proof.

## Outbound request window

The independent outbound window retains one exact encoded non-HELLO request.
Sequences start at one and cannot wrap. The owner claims at most four sends
(initial plus three retries), only when the single UART TX owner is available.
Call next with null output arguments to observe time without claiming a send.
An operation-specific timeout includes bounded transmit/queue and Flash time.
A partial or failed physical send must invalidate the session and reconcile.
Matched success and error responses complete only the transport request; the
business owner validates response payloads and durable state independently.

Clock regression or final expiry enters reconciliation. Delayed replies before
final expiry may complete the pending request; stale sessions, wrong transaction,
operation/sequence, corrupted data, unsent replies and post-expiry replies cannot.
Init requires a fresh cryptographic session and does not clear persistent state.
Instances belong in persistent storage, not on the scheduler task stack.
This helper still needs a live runtime owner; it does not make joint OTA usable.

Outbound source 56263dfceb46cd01fd83b31a7b2c2ded68c7d14c passed quality,
585-step target build, five codec groups, nine UART groups, target-recovery
binding, 73 lane tests and static resource checks. Target window size is 588
bytes; local stack init/start/observe/next/receive is 40/64/16/24/96 bytes,
excluding callees. No runtime instance is allocated yet; the linker discards
uncalled functions. RAM 246648 and ROM 585064 bytes are the current image,
not evidence of the future bound endpoint's resource use. See
artifacts/u5/cota-link-20260910/outbound-review.md in the integration workspace.

## Common UART integration increment

The main application's existing u5_s3_uart_adapter now isolates type-6 OTA
frames and checks CRC before exposing any raw delivery. No second UART reader
is introduced. Delivery defaults off; enabling it requires an idle/drained
adapter and an attached owner that checks semantic decoding and session/business
admission. A ready frame stops direct receive/ring drain, preserving the suffix.

CRC/length corruption, unsupported OTA version and OTA sync across a rejected
legacy boundary quarantine receive input. The owner must invalidate its session
on transport generation change. take_cota may modify scratch bytes on failure;
only a successful result/length is usable, subject to the generation check.
reset_receive requires the owner's established idle/drained recovery boundary.

The main.c legacy receive path now invokes recovery after 250 ms of observed
silence and actual RX/TX idle/drain checks, with the UART IRQ excluded. It
clears parser/queued messages only after HAL receive abort succeeds and then
rearms reception. A failed stop preserves state and waits a fresh quiet window.
DMA or enabled COTA delivery excludes this automatic recovery; the active OTA
owner must reconcile its session and durable transaction instead.

The 128-byte IRQ ring and 32-byte per-cycle drain cannot sustain firmware
traffic. DMA/buffering and handshake/admission remain required before release.

Desktop source at 52c001e0e2c167fb72e816e297ebb1b8f20a1934 passed 8 UART groups,
4 codec groups, 73 lane tests, quality, 585-step build and static resources.
Tests include every maximum-frame split, every observation truncation position,
all 512 shortened OTA lengths, CRC/overrun invalidation and payload isolation.
RAM 246632/786432, ROM 584104/1900544 bytes. Adapter is 1004 target bytes,
560 above baseline. CRC/receive_cota_byte/drain local frames are each 32 bytes;
these exclude callees and do not prove runtime timing or stack high-water.

Recovery source at fb011f56c24f8f6db4e4dfcb4e995235ab37044c passed nine UART
groups, exact extracted target-function tests, four codec groups, 73 lane tests,
quality/build and static resources. main.c changes are confined to USER CODE
zones covered by existing generated-change-decision USART3 recovery provenance.
RAM 246648, ROM 585064 bytes; target recovery local stack 24 bytes, pure quiet
predicate 56 bytes, excluding callees. No physical recovery/OTA claim.
