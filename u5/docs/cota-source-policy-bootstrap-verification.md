# COTA first-source policy bootstrap verification

Task: `u5-cota-source-policy-bootstrap-20261002`.

The U5 first-source policy now derives its roots from protected local Trust,
its own source identity from bounded confirmed Primary measurement and peer
identity from an exact fresh session-matched read-only SNAPSHOT. No storage
provisioning, physical/security authority, image writes, reset or confirmation
is included. Invalid configured policies cannot opt into bootstrap.

Final source gates passed: U5 public quality, full 73/73 host suite and normal
plus release-public-key installer-enabled Primary builds. Source tests include
initial/rotated epochs, development/release trust, exact key/environment
revalidation, candidates, storage failures, session/sequence/age and replay.

Evidence root: `artifacts/u5/cota-source-policy-bootstrap-20261002/`.
Logs: `quality-final.log`, `host-tests-final.log`, `build-final.log`,
`ota-build-final.log`; consolidated review: `review.md`.

WIP rollback: `2d12308ba69107eeb83d5fc6a9123e5f00dc84d5`, explicitly
unverified and non-flashable. Verified desktop checkpoint:
`a8526f4363611735731ea946e38f6b1591e0169c`; worktree clean after commit.
Both clean-HEAD public builders completed with exit 0 and current incremental
outputs. Static `resource-report.json` and `resource-ota-report.json` passed,
bound to that exact commit, ELF/config hashes, toolchain and build profiles.
Consolidated review approves desktop source closeout only.

Clean checkpoint normal ELF SHA256:
`F748CAD2734F25C8A64BE519B094E7E8C7693507D4239E30023BA88B2F7C2FFD`.
Primary ELF SHA256:
`2F9EBE826736860E2F81AD55B9D828BC35CD87A1F4D8A223845FD0F12B1BD798`.
Normal/Primary CMakeCache hashes and independent LOAD bounds are in
`expected-build.json`, `expected-ota-build.json`, and `resource-notes.md`.
They are unsigned offline artifacts. After the record-only closeout commit,
rebind a fresh clean build to current HEAD before any release or hardware use.

Normal linker RAM/ROM: 279784/693760 bytes. Primary linker RAM/ROM:
279824/708376 bytes (83.20% of its 851456-byte ROM capacity). These first
outputs were dirty-source desktop checks. The fresh clean wrapper/hash/LOAD
checks prove identical current desktop artifacts, not release or hardware
acceptance. No additional firmware compilation was needed for static checks.

Individual ARM stack frames include bootstrap prepare 1296 bytes and runtime
service 360 bytes. They do not prove the maximum nested stack or runtime
minimum-free requirement. Physical runtime resources remain unmeasured.

No task-local source blocker remains. Protected provisioning, production
DECIDE independent binding and paired OTA acceptance remain product gates.
Normal U5 ELF overlaps boot/Primary and must never be used for OTA flashing.
