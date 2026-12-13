# Initial protected trust epoch verification

Task: `s3-cota-initial-epoch-20261002`.

S3 admits initial protected trust epoch zero without using it as a missing-record
sentinel. Protected records, exact trust hash/epoch, durable source/candidate
identity, floors, freshness and real release/physical gates remain required.

The public full host runner passed 118/118 CTest targets and focused initial
and rotated epoch groups. Public quality passed with its existing explicitly
recorded baseline compatibility deviation. The public clean isolated development
build passed without altering original source or managed inputs.

Evidence: `artifacts/s3/cota-initial-epoch-20261002/{host-tests,quality,build}.log`
and `review.md`. The independently reproduced initial-epoch failure is in
`reproduction-transcript.log`.

The source increment is WIP commit
`8258832e835b402d2cd0b43ee51d6a63b093f946`. Only its desktop gates are proven;
that WIP build must not be flashed. This verification-record checkpoint adds
no firmware changes. Shared S3 test fixtures remain outside the board-local
commit in the integration worktree.

No trust/security provisioning, device operation or paired OTA acceptance
occurred. Real deployment facts, admissible actual-baseline images and paired
trial/confirmation/restart/rollback HIL remain open.

Verified desktop checkpoint:
`9bd4f96c3032703b45f32066222bbf31bc42ec4c`, task-owned board diff clean.
Closeout preserves that reviewed firmware source without further source edits.
