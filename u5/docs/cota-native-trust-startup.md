# Native first-Trust startup commissioning

Task: `u5-cota-native-trust-startup-20261011`.

The normal image never creates missing Trust. The explicit
`Invoke-OtaAppBuild.ps1 -FirstTrustCommissioning -PublicKeyC <existing table>`
build enables one commissioning attempt in the existing persistence worker
after scheduler, power and motion-safety predicates pass. It adds no task and
does not perform the work in the 20 ms acquisition loop.

The first-root authority requires current RDP1, locked option bytes, full
MCUboot WRP coverage, both BOOT selections pointing at MCUboot, the OTA vector,
the pinned full boot image and the embedded release COTA public key. RDP0,
RDP2, development images and wrong boot/root bytes refuse. This native check
does not authenticate the physical pair witness; the normal zero-witness
deployment check remains unavailable.

The source must be confirmed, have its signed security counter equal to the
actual rollback floor, and have no pending MCUboot swap. Both full Trust pages,
both full Admission pages and all 48 KiB of install journal must be erased.
The coordinator rechecks source, authority and effect permission before
programming exactly 544 bytes at `0x081D8000`. The target checks effect permission
before every 16-byte program unit and relocks Flash on success or failure.
No erase, option byte, rollback-floor, Admission, image, scratch or profile
write is performed by this path. The exact record is read back before a
controlled reboot reloads the existing admission bindings.

Valid Trust, including a rotated policy, is retained without writes or reboot.
Corrupt or interrupted first writes are refused on the next boot and are never
silently erased or retried. Refusal latches the existing persistence fault.
The dormant default code path does not change normal firmware behavior.

This firmware-native path uses MCUboot's actual no-pending-swap predicate;
it does not normalize historical snapshots or change the stricter offline
pristine maintenance checker. The postrecovery-r2 offline Trust bundle remains
refused until its historical swap residue has been separately resolved.

Desktop tests cover the real Trust codec, whole-image preservation, root and
protection negatives, idempotence, rotation, all 33 incomplete quadword prefix
boundaries and corrupt/unavailable readback. Desktop proof does not establish
live RDP1, actual Trust programming, commissioning timing, protected recovery,
pair-witness deployment, paired OTA acceptance or absent battery/actuator
behavior. Those remain separate hardware gates.

Desktop closeout evidence is recorded in
`artifacts/u5/cota-native-trust-startup-20261011/clean/build-evidence.json`
and `clean/resource-report.json`: exact clean checkpoint
`7dba8dc3706ca0e113c7f2ce1d96d55e50490ea6`, public quality and 73/73 host
tests passed, focused Trust/native tests passed, Release RAM285872/ROM467104
bytes and static resource PASS. The earlier top-level diagnostic resource report
is INVALID and must not be used. The clean payload is unsigned; signing,
deployment and all physical claims require separate tasks.

The explicit maintenance image also publishes one immutable read-only observation
per boot from the existing persistence worker. After publication, one of every
five existing 1 Hz telemetry slots emits `u5_cota_maintenance`; other slots retain
the original runtime JSON. The UART owner, coalescing, buffer capacity and normal
image cadence stay unchanged. A normal build has no observation caller.

Schema 1 contains the actual UID and SHA256 of the full pinned boot byte range,
native DER key, compiled COTA point, each 544-byte Trust record and measured
Primary image. `native` lists OPTR, WRP1AR, WRP1BR, NSBOOTADD0R, NSBOOTADD1R,
OPTLOCK, VTOR, Flash KiB, current native-protection predicate and exact boot-hash
match. `source` lists measured validity, signed counter, rollback floor,
confirmation and no-pending-swap. `trust` lists selected validity, generation,
epoch and slot. `result` is the actual commissioning result enum. The timestamp
is the packet emission time; observations describe this boot and are refreshed
only by reboot. They grant no admission or witness authority. A valid report
requires independent host comparison to approved roots/artifact/Trust bytes and
raw physical transport records; a Boolean alone proves no commissioning.

Observation desktop acceptance uses clean checkpoint
`445244d08f64f0dce47615595e273cdbd57c680c` and
`artifacts/u5/cota-native-observation-20261011/clean/build-evidence.json`.
Quality, full Host73/73, focused native/Trust and observation checks passed;
clean Release RAM286448/ROM468448 bytes; static resource PASS. The payload
SHA256 is `a365cd1370fc4e9d64457fa54829c8152a2a530fa24b4b9966be7c19e48bba8a`.
It remains unsigned until a separate release-signing task. No physical
commissioning or paired OTA success follows from desktop closeout.

The 2026-10-24 pairing implementation has passed public quality, full host
tests (73/73 CTest), 14/14 commissioning checks, six ARM syntax variants and
a clean Release USB maintenance target link from `bf69cd1`. That link uses
synthetic public pins and proves static fit only: RAM 289328 bytes and ROM
485360 bytes. Evidence is in
`artifacts/u5/cota-trust-reaffirm-runtime-20261020/pair-commission-20261024/`.
These desktop gates support a verified rollback checkpoint; actual recipient
builds, runtime resources, critical review and device acceptance remain open.

The installed bootloader's local entry was independently verified using a
direct USB NRST pulse and a CRC-checked BCR1 control ACK, followed by a cleanup
reset and advancing runtime telemetry. The experiment sent no firmware image
and changed no persistent state. See
`artifacts/u5/u5-cota-boot-entry-probe-20261024/summary.json`. A previous missing
ACK did not establish occupied journals. Use this verified entry for the
separately scoped signed full-slot Factory deployment; preserve native
protections and journals. The live OTA acceptance state remains exclusively
in the canonical execution-plan entry.
