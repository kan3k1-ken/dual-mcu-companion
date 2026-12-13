# S3 COTA Trust and fixed-pair desktop checkpoint

Task: `s3-cota-trust-reaffirm-runtime-20261020`.

The firmware increment implements bounded administrator Trust capsule ingress,
serialized coordinator recovery, authenticated fixed-peer sessions, protected
redundant pair records and default-off direct-local commissioning. No device
credential or private signing material is included in board source.

## Passed desktop gates (2026-10-24)

- Public full quality, with existing baseline deviations explicitly retained.
- Public focused host suites and 118/118 CTest; production crypto, Trust/NVS,
  coordinator and commissioning refusal/retry paths included.
- Clean normal native USB Release counter9 build at `89371e9`.
- Pair build plumbing and public-input negative regression at `46f3829`;
  actual production-public-pin native USB Release counter9 build passed.
- Measured maintenance static RAM: 153940 bytes. Baseline contract has no
  threshold; resource verdict remains UNKNOWN and nonblocking.

Primary evidence: `artifacts/s3/cota-trust-reaffirm-runtime-20261020/final-desktop-20261024/`
in the integration workspace. The normal native report is in `build-native.log`;
`native-maintenance-security-build.json` belongs to the later maintenance build.
The fixed report filename collision is recorded rather than attributed to the
wrong source. Existing WIP artifacts remain nondeployable.

## Checkpoint limits

This is a verified desktop rollback anchor for unchanged tested source.
Consolidated critical review and actual runtime evidence remain open.
An exact clean checkpoint-HEAD artifact must be built before signing/HIL.
Signed bootloader capacity is exactly 32768 bytes; no bootloader deployment is
requested. The app partition is 5242880 bytes; maintenance signed image capacity
is 5050368 bytes.

No commissioning, native protection change, successful paired transfer,
confirmation, restart/interruption, rollback or client acceptance is established
by this checkpoint. Battery/motion physical predicates remain deferred; code
and constraints are retained. U5 source and user tool edits are outside scope.
