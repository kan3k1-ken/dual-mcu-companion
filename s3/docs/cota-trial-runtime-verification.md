# S3 COTA trial runtime verification

Task: `s3-cota-trial-runtime-20261003`.

The source-health requirement is immutable for the transaction and bound to its
source image, package and manifest hashes. Protected NVS uses two exact wire
records with generation, CRC, sync and byte readback. The record stores required
peripherals; it never stores a successful health observation. Restart discards
all live health. Ordinary OTA requires fresh runtime, SD, authenticated peer and
Wi-Fi observations, plus BLE if included in the source baseline. Camera capture
and audio RX/TX feed diagnostics. The same rule applies to decoded older SHB1
records, with their stored bytes, identity and generation preserved.

An explicit INSTALL must start staging within 120 seconds. Once the live
S3 backend has verified the envelope and bound the transaction and manifest,
it has up to 900 seconds from the original request to verify all bytes,
write the inactive image, read it back and reach POWER_READY. Each write
still requires the original live administrator, admission and peer safety.

The existing main context collects actual SD reads, Wi-Fi SDK status, runtime
steps and current U5 HEALTH. Camera captures and I2S reads/writes publish atomic
timestamps and SDK outcomes; initialization is insufficient. Camera operation
still requires its existing privacy/session boundary. BLE, when actually started,
requires host sync plus advertising/connection. No pins, privacy, security or
physical binding are released by this change.

Boot selection no longer increments S3_BOOT. The runtime verifies actual selected
partition/native identity, source-health baseline and fresh safe peer before its
one reset attempt. The candidate's existing durable measured-boot journal supplies
the post-reset count. Failed journal persistence faults the coordinator. Timeouts
first persist FAIL. Local rollback additionally requires the exact admitted old
S3 image, the healthy source U5, release/physical predicates, SDK rollback
availability and no durable DECIDE. A failed SDK actuation is not retried in that
boot. If U5 is a candidate, unilateral S3 rollback is prohibited.

The collector reports the original camera/audio I/O timestamps. OTA consumers
recheck runtime and both matched peer HEALTH/SNAPSHOT inputs at use time.
Local collection and joint sampling have independent clocks. At the end of
the 60-second window, the coordinator persists CONFIRM through the guarded
write path while the authenticated session is idle.
Pending candidates can reconstruct snapshots during CONFIRM_RECOVERY under the
same protected identity/decision gates. Measured S3 restarts reconcile through
U5 transfer/trial/health and revoke the uninterrupted pair-health window.

Revalidated COTA signatures certify source, transitional and target pairs. Current
owner snapshots establish exact live identities; local and U5 health remain
separate. Actual compatibility tests are still required before final release
signing. Existing physical binding, protected floor and release-security gates
are unchanged.

Desktop evidence: 433 focused actual-source checks, full S3 Host 118/118,
changed-file quality/format/PowerShell/diff checks, and clean isolated development
build PASS at checkpoint-wip `04b9b7d388888fa6aaf4f820e79290a1b71d279b`.
RAM 151448 bytes, Flash 5036167/5242880 bytes; development BIN 5036576 bytes.
The board source and frozen shared inputs remained unchanged. Resource verdict
UNKNOWN/nonblocking baseline retains unmeasured physical stack/scheduler timing.
Consolidated self-review: APPROVE_WITH_RECORDED_LIMITATIONS. Evidence is under
`artifacts/s3/cota-trial-runtime-20261003/`. The WIP-built development image is
diagnostic-only; no signing, flash, reset or physical OTA acceptance occurred.

Open product requirements include native-validation/identity/activation latency,
watchdog/UART/stack measurements, protected deployment and physical binding,
U5 candidate rollback orchestration, privacy-respecting camera/audio health
exercise, and the final matched signed package with real paired OTA acceptance.
This document is desktop firmware evidence, never joint OTA closeout.
