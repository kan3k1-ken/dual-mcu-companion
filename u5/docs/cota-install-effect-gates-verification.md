# Installer effect-boundary verification

Task: `u5-cota-install-effect-gates-20261003`.

The previous owner checked power/safety at request entry. Revoking power after
the first journal read still permitted three program callbacks. The focused
red log preserves that reproduction.

The owner now wraps its own journal and staging erase/program callbacks with
fresh checks before and after each effect. Reads retain their raw contexts and
remain available for recovery. A denial during a mutation latches FAULT; a
restored fact cannot silently resume that owner. Duplicate writes and newly
armed trials recheck before acknowledging success. Other recovery owners keep
their separate raw storage and authority; an installer fault must not block a
properly authorized rollback.

The target adapter also rechecks before/after every HAL page erase and 16-byte
program unit, including after Flash unlock. Flash is relocked on all failure
paths. There are no new tasks, allocations, logging, pins or calibration.

`Test-CotaInstallEffectGates.ps1` exercises the actual owner, journal and staging
with 650 power/safety losses during callbacks and seven nominal paths. It checks
no later effects, no successful write/trial acknowledgement, subsequent unsafe
polls and no automatic fault recovery. Its native campaign compiles verbatim
current-source target functions against a process-local Flash/HAL fixture:
28 loss boundaries plus two nominal controls check per-unit effects and relock.

These are software checks. Power inputs, Flash/HAL behavior and bus/electrical
boundaries are fixtures. Actual battery/servo load, current, temperature,
calibration, OE/PWM waveforms, mechanics and physical power cuts remain open.
No device, signing, deployment or paired-OTA acceptance is implied.

Gate evidence and rollback anchors: `artifacts/u5/cota-install-effect-gates-20261003/`.

Public full Host passed 73/73 CTest plus its focused OTA/runtime contracts.
Public quality, normal and installer-enabled Primary builds and both static
resource contracts passed. RAM grows by 40 bytes; Primary payload is 716520
bytes with 134936 bytes before signing allowance. WIP `2446722` is an unverified
anchor. Verified desktop checkpoint
`5329c1f668a7ef6e45242c27b882dab32a9f9ffa` binds the completed gates. Both public
build wrappers revalidated its clean HEAD; ELF/map hashes remained identical.
Build/resource evidence now binds that verified checkpoint. Final closeout is
record-only; it does not change firmware or imply on-board acceptance.
