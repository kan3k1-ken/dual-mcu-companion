# S3 COTA authenticated deployment witness

Task: s3-cota-deployment-witness-20261003.

The target reads actual secure-boot state, release flash-encryption state,
unrevoked native key digests, factory MAC, encrypted existing NVS-key partition
and two exact native-signed application read-only commissioning records. All
live facts are cleared on failure. It neither mounts NVS nor creates/repairs
keys or records. Normal platform startup owns the encrypted NVS mount.

The fixed 288-byte record uses the existing independently compiled COTA public
root, exact pinned U5/S3 native roots, device identifiers, UART1 GPIO17/18 bus
profile and domain-separated low-S ES256. Startup authenticates once. Before
each OTA gate, fresh native/key/record reads must match those immutable bytes;
there is no allocating P-256 verification, NVS blob/handle access or repeated
mapping in a destructive OTA hot path. Existing keys are officially validated
and mapped once during startup. Fresh volatile key/CRC bytes must match that
validated identity; temporary plaintext copies are explicitly wiped. Readiness
is published with C11 release/acquire semantics for concurrent fact readers.

The original ceec576 WIP passed desktop mocks/native build but is not accepted:
actual SDK review found NVS_READONLY can erase malformed blobs. Its public
Host 118/118 and quality logs remain diagnostic evidence of that earlier tree.
The corrected substrate removes NVS blob APIs rather than masking the finding.

Corrected focused gates cover real pinned mbedTLS signature/SHA checks, 288
single-byte corruptions, 23 independently signed malformed/signature-boundary
records, 21 live and 43 startup simulated revocations, 18 live/10 startup
denials, actual production-root rejection of the synthetic key, production
zero-placeholder denial and an unencrypted variant. Exactly one mapping/config
read/ES256 verification occurs at startup; none recurs in live gate controls.
The exact provider is copied byte-for-byte only into generated test artifacts
to select an ephemeral test root; production source contains no test override.
Public SDK/install callback regressions passed. Final public Host 118/118,
changed-file quality with the unchanged recorded baseline deviations, explicit
enabled-configuration checks and the normal clean native application build
passed at 4ea441e44bc76926f22900a03b3892f1edd2c114. Consolidated desktop review
is in artifacts/s3/cota-deployment-witness-20261003/review.md. Neither the
original nor final WIP artifact is a release/HIL input.

The test signer is ephemeral and exported public-only. SDK/hardware/NVS facts
are fixtures, not deployment evidence. No release witness has been issued or
provisioned; no eFuse, partition, bootloader, security profile or hardware was
changed. Fixed-assembly commissioning is not a continuous authenticated wire
protocol. Actual root/security/record readback, U5's independent provider,
measured power, battery/load/current/thermal, actuator calibration/OE/PWM/mechanics,
real power-cut recovery and paired/phone acceptance remain open.

WIP builds are diagnostic-only, never release or HIL inputs. This task introduces
320 bytes of immutable cached record/key fingerprint plus fixed map pointers,
handle and flags; 576 bytes of read-only witness placeholders; no RTOS task,
private release key or long-lived plaintext key copy. One retained mapping uses
one MMU page and SDK startup bookkeeping. Final ELF/map and official image
integrity checks passed: RAM 151880 bytes, reported Flash use 5046851 bytes,
application BIN 5111808 bytes, counter 3, unchanged partitions and 126976 bytes
of signed-envelope slot headroom. The public static resource verdict is
UNKNOWN/nonblocking under the unchanged baseline, not PASS. Individual native
frames do not establish total stack or timing. Deployed mapping/cache/stack/
timing remain physical resource blockers. Future release/HIL requires a fresh
build from a clean verified checkpoint/closeout, never promotion of a WIP BIN.

## Desktop closeout

Verified checkpoint: 92c5dbb2e07c9c6abe488a3c932b84d3649e0d32.
Only this verification document differs from tested clean 4ea441e; firmware
and tests are unchanged. Task evidence and the canonical execution-plan entry
record the final clean closeout identity. This closes only the declared S3
desktop provider increment, not deployment, paired OTA or missing-component
physical acceptance.
