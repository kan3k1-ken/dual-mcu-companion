# S3 COTA SDK Safety Gate

Task: `s3-cota-sdk-safety-gate-20261003`.

The SDK callback no longer unconditionally rejects every operation. It checks
the current exact admission/package/session owners, native deployment facts,
and owner-matched fresh U5 HEALTH/SNAPSHOT before erase, each write, finish and
boot-slot selection. Source staging requires the live install authorization;
activation requires the exact staged candidate and durable S3_TRIAL phase.
The callback does not re-enter or mutate the backend/coordinator.

The main-loop order is now INSTALL, S3 staging, POWER_READY and activation.
POWER_READY refuses unless the exact transaction's backend staged readback is
ready, and refreshes peer safety after the other owner checks. Thus verified
package bytes alone cannot advance WAIT_POWER and make staging unreachable.
The actual callback regression uses the real coordinator and phase binding;
missing/stale facts refuse transition, and failed durable writes enter the
existing restricted maintenance state.

Staging and activation now read deployment facts from the same target-owned
adapter. Missing security facts clear all outputs. Physical release is still
unavailable and never inferred from secure boot, encryption or client intent.

The focused runner compiles the actual target callbacks with boundary mocks,
not a rewritten copy. Positive cases mock verified deployment authority;
negative cases cover each missing fact, all wrong phases/backend states,
revoked source authorization and health expiry after other owner checks.
The real deployment reader is independently compiled and tested: it always
leaves physical release false and rejects disabled/development security.

The first revision at `fa3fd9741dbc690fa45a79fc1e39586b268dad46` passed focused
tests, changed-file quality, script parsing, full host tests (118/118), and a
clean isolated development build. The phase-order repair at
`7fe1f55d6ac13340620b45f07df8b5adf3d3b7aa` also passed the focused actual
callback regression, final quality, full host tests (118/118), clean isolated
build, and static resource accounting. Full-baseline cppcheck retains its
existing recorded deviation. The WIP artifact remains desktop diagnostic only,
not release or HIL evidence; the resource verdict is UNKNOWN/non-blocking
because no RAM threshold is configured and no runtime stack/timing data was
collected. Evidence lives under
`artifacts/s3/cota-sdk-safety-gate-20261003/`.

Product blockers are not closed by these desktop tests: S3 protected first
provisioning, release-security/physical attestation, local peripheral health,
transitional/new-pair compatibility, streaming staging with live UART service,
and paired trial/confirmation/restart/rollback acceptance remain open.
The synchronous backend can exceed the real peer HEALTH freshness window;
the callback refuses stale observations rather than extending that window.
No firmware signing, flash, reset, NVS/eFuse write or physical test is selected.
