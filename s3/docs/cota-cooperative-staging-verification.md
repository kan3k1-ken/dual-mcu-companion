# S3 COTA Cooperative Staging Verification

Task: `s3-cota-cooperative-staging-20261003`.

The target backend now uses begin/step operations on the existing serialized
main task. Package validation, sequential SDK writes and exact partition
readback proceed in data slices of at most 4096 bytes. The caller-owned COTA
payload workspace is reused; no new task or large stack buffer was added.
SDK native final image verification remains synchronous.

The full package must validate before SDK begin. Accepted begin/step results
do not imply readiness: READY requires native completion, full readback hash,
matching descriptor/counter and a fresh gate. Each slice checks WAIT_POWER,
transaction/manifest identity, deployment and authorization/power/safety facts.
Staging never changes the boot partition. Cancellation releases staging before
the explicit session/admission reader reset, and abort failure retains a faulted
active handle for retry.

## Desktop Evidence

Evidence root: `artifacts/s3/cota-cooperative-staging-20261003/`.

- `focused.log`: 84 actual-backend/verifier guard, lifecycle and fault cases;
  real Windows SHA-256. SDK/native image validation and ES256 are test doubles.
- `sdk-gate.log`: actual callback and POWER_READY refusal matrix passed.
- `host.log`: focused runners and 118/118 S3 CTest targets passed.
- `quality.log`: changed-file format and cppcheck passed, with the existing
  full-baseline deviation retained. Changed headers/tests/stubs also passed
  formatting; changed PowerShell parsed; board diff checks passed.
- `build.log` / `build-evidence.json`: one clean isolated development build
  from checkpoint-wip `821a84e2a7a8651a5808102d31de97c2b485a506`, original
  source and frozen inputs unchanged. Descriptor version `821a84e`, counter 1.
- BIN SHA-256: `f01547cf28ffa0692410f88f254b938e1bc1c8bfd9dec0b76b3f0c6eb269b426`.
- RAM 151208 bytes; Flash 5030655 / 5242880 bytes. Compared with the preceding
  SDK-gate build, increases are 1112 RAM bytes and 2884 Flash bytes.
- Scheduler resource report: `UNKNOWN/nonblocking` baseline verdict. This is
  an accounting result, not runtime resource acceptance. Consolidated source
  review: `APPROVE_WITH_RECORDED_LIMITATIONS`, desktop scope only.

## Limits

No signing, flash, reset, provisioning, NVS/eFuse write or HIL occurred. The
development artifact is diagnostic-only and must not be flashed or used for
acceptance. Actual maximum-size SDK begin/write/end timing, stack and sustained
UART/HEALTH/watchdog service remain unmeasured. Native identity and activation
still include synchronous whole-image operations. Trial/reboot/rollback,
independent local health, pair compatibility, protected deployment and paired
U5/S3 acceptance remain separate open product work. Slice byte bounds do not
prove elapsed-time bounds. The canonical status remains the execution plan.
