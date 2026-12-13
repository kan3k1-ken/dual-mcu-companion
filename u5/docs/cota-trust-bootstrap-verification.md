# U5 Offline First Trust Preparation

This closes the missing desktop preparation step, not protected deployment.
The tool has no probe/serial/reset/Flash/eFuse interface, no signing operation
and no private-key input. Normal firmware never seeds missing Trust.

`tools/New-CotaTrustBootstrap.ps1` supports `prepare` and `verify`. Supply a
full 2 MiB snapshot and exact SHA-256 pins for it, the installed MCUboot public
DER SubjectPublicKeyInfo and the independently approved COTA SEC1 public point.
The roots must be distinct P-256 public keys. Output must be a new directory
under `artifacts/u5`.
The source gate requires a board-local HEAD whose task ID and marker match that
commit's U5 lane task package's exact recorded `checkpoint` or `closeout` commit,
whose declared quality/host/build/review gates all passed. Every Trust input
must match that HEAD. It refuses `checkpoint-wip`, unregistered worktree changes,
or an unrecorded HEAD. The 2026-10-08 scoped recovery task additionally records
the pre-existing unrelated `tools/Invoke-OpenOcd.ps1` diagnostic edit; when that
single path is present, the manifest says `cleanWorktree=false` and
`declaredInputsClean=true`. This exception does not permit a changed Trust input
or any other dirty path. The wrapper holds U5 source, lane and evidence leases.
Public verification does not use the signing vault.

The existing `ota_maintenance.preflight` authenticates the confirmed pristine
Primary, quiescent Secondary trailer/scratch and unchanged rollback floor.
Both entire Trust pages, both entire Admission pages and the entire install
journal must be erased; any occupied/corrupt state refuses first bootstrap.
Application data, legacy profiles and inactive Secondary contents are preserved.
Historical swap or transaction residue requires separate explicit recovery;
the tool does not erase it or reinterpret it as idle.

`cota_trust_codec.c` is a host adapter around the unchanged production C Trust,
crypto and TinyCrypt implementation. It executes actual in-memory provisioning,
load and record/snapshot validation. The initial policy is `release`, epoch 0,
generation 1, key slot 0 populated and slot 1 empty. No Python CBOR/record
encoder duplicates firmware serialization. Independent CBOR decoding and ARM
readelf are test oracles. The host executable is deterministically linked and
hash-pinned; source hashes and exact clean HEAD are retained in the manifest.

The bundle contains only `trust-record.bin`, `trust-snapshot.cbor`,
`trust-bootstrap.elf` and `manifest.json`. The ELF has exactly one 544-byte
load segment at `0x081D8000..0x081D8220`, aligned to 16-byte program units.
No erase is proposed: the entire containing page must already be erased.
Trust slot 1, Admission, install journal, rollback, both images, scratch,
bootloader and profile bytes are untouched. Failed preparation publishes no
bundle; existing output is never overwritten. `verify` recomputes all content
and checks the exact manifest bytes, including refusal of duplicate fields.

## Evidence Meaning

Tests use throwaway external synthetic keys and actual pinned imgtool
signatures. They never access the production vault. `Test-CotaTrustBootstrap`
runs mutation, source/input pin, bounds, pending-state and publication tests;
`-CleanHeadCli` additionally exercises the real CLI source gate at a verified
clean HEAD. Initial diagnostic tests skip this positive gate rather than
claiming dirty-source acceptance. The unchanged production Trust regression
is a separate required check. Firmware builds, simulation and hardware are
not selected because no runtime source or build contract changes.

Every output is explicitly `preparationOnly=true`, `hardwareExecuted=false`,
`flashAuthorized=false`, and `privateKeyAccessed=false`. The manifest is
unsigned and cannot grant first-root authority. Pins identify reviewed inputs;
they cannot establish that a snapshot came from this device or is fresh.

Before any live bootstrap, obtain fresh authoritative full readback, trusted
maintenance, independently approved distinct roots, native protection and
valid measured power. Use a separately registered exact program-only operation
with whole-page precheck, readback and preservation evidence. Never feed this
data ELF to a generic erase-and-flash workflow. Admission seeding, native
commissioning, witnesses, battery/actuator physical tests, final matched-pair
and phone OTA acceptance remain open; none are waived by desktop preparation.

## Desktop Closeout Evidence

Verified checkpoint: `a13e1835b2b33fa4c91b0e2e434c9e3a3bf39a9d`.
All 21 focused tests passed at this exact clean HEAD, including real CLI
preparation and public verification. Public U5 quality, changed-source
format/tidy/cppcheck, strict reproducible host build and unchanged production
Trust regression passed. Evidence and owner review are in
`artifacts/u5/cota-trust-bootstrap-20261003/`.

The retained real 2026-10-02 readback was hash-checked with the approved public
roots but correctly refused because Scratch is not quiescent (64,862 non-erased
bytes). No bundle was published from it. This does not prove present live state
and does not permit erasing historical swap residue. Fresh authoritative
readback and explicit MCUboot-state recovery/review are the next device gate.

## 2026-10-08 Scoped Preparation

Task `u5-cota-trust-bootstrap-scope-20261008` extends the host preparation
workflow to the approved DER SubjectPublicKeyInfo and SEC1 roots and allows only
the recorded unrelated `tools/Invoke-OpenOcd.ps1` worktree edit. The real
post-Scratch snapshot is prepared and verified offline under
`artifacts/u5/cota-trust-bootstrap-scope-20261008/`; its bundle predicts one
544-byte Trust0 program range at `0x081D8000`, with no erase. The manifest
records the exact snapshot and source hashes and states
`hardwareExecuted=false`, `flashAuthorized=false`, and
`privateKeyAccessed=false`. This is host preparation evidence only. Native
protection, live Trust/Admission deployment, pair witness, and paired OTA
acceptance remain separate open gates.
