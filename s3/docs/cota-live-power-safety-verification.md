# S3 COTA Live Power and Safety Verification

Task: `s3-cota-live-power-safety-20261002`.

The S3 runtime now derives power and U5 motion-safety facts from exact,
locally-fresh U5 HEALTH and SNAPSHOT observations for source, candidate, and
confirmed phases, including the U5-staged transition. Invalid or mismatched
facts fail closed. The S3 SDK Flash and boot-selection gate remains closed;
release security and independent physical binding were not inferred or
weakened.

Desktop evidence:

- Public S3 host tests: 118/118 passed; see
  `artifacts/s3/host-tests/s3-cota-live-power-safety-20261002/host-tests.log`.
- Changed-file quality checks passed; existing repository cppcheck baseline
  findings remain recorded in
  `artifacts/s3/cota-live-power-safety-20261002/quality-rerun.log`.
- Clean isolated development build passed from commit
  `ad3d34ed2eb01144e3b73f6223a7eef1f71235f2`; exact hashes and tool versions
  are in `artifacts/s3/cota-live-power-safety-20261002/isolated-build-evidence.json`.
- Consolidated review: `artifacts/s3/cota-live-power-safety-20261002/review.md`.

Resource limits are explicit: RAM measured 150104 bytes but the S3 contract has
no threshold, so the public report is `UNKNOWN/non-blocking`; the compiler did
not emit `.su` stack files. Flash use is 95.9%. Neither the resource report nor
this development build is release or physical acceptance evidence.

No flash, HIL, device provisioning, eFuse, or other hardware operation was
performed. Release-security provisioning, physical binding, S3 runtime health,
cross-board compatibility, and paired OTA trial/confirmation/rollback remain
open outside this scoped task.

Verified desktop checkpoint: `017a68fe2528b125fadf4aa0856c0d9611b5da81`.
The board-local closeout commit is recorded in the task evidence and canonical
execution plan.
