# U5 COTA independent deployment witness

Task: `u5-cota-deployment-witness-20261003`.

The decision callback is now a local read-only provider. Its default witnesses
are zero; development/uncommissioned images cannot return a released binding.
This is a desktop source milestone, not commissioning or paired OTA acceptance.

## Native Policy

The existing port is non-TrustZone. RM0456 Rev 4 sections 3.3.1, 3.7.2, 3.10.1
and section 4/Tables 25-27 establish the applicable conditions:

- `TZEN=0`, no bank swap, real 2048-KiB factory Flash size and Primary VTOR.
- RDP encoding exactly level 1 or 2, option programming locked.
- Both nonsecure boot addresses point to `0x08000000`, so either BOOT0 choice
  selects the same MCUboot image. `BOOT_LOCK` is TrustZone-only and is not read
  or used to assert this NTZ policy. RDP level 2 is not required or programmed.
- All 16 boot pages are covered by locked WRP A/B ranges. Per the manual,
  `UNLOCK=0` makes the protection immutable until RDP regression/mass erase.
- At startup, the exact 23656-byte verified release boot image hashes to
  `1f7ee8e81dc02b9d44f76b4a8ac64863d205447646c2c518583f07ca05d3efc8`.
  The pinned boot artifact enables Primary validation and has one release
  EC256 key; the actual 91-byte DER at `0x08005408` is rehashed on live reads.

This NTZ policy trusts the authenticated application and fixed commissioned
assembly. It does not provide TrustZone isolation from compromised application
code. Unknown/changed native architecture or root requires another reviewed
policy and commissioning, not a flag bypass. No option bytes are written here.

## Witness And Reads

The exact 288-byte V1 record and bus profile follow
`docs/engineering/COTA-DEPLOYMENT-V1.md`. The two application `.rodata` copies
must agree. Startup matches factory UID, independently pinned COTA/U5/S3 roots,
bus profile, reserved fields, generation, claims and nonzero commissioning hash.
Actual TinyCrypt verifies domain-separated ES256 with strict valid low-S scalars.
After verification, fresh inputs close startup read races.

Live reads clear both outputs first and check current native facts, both witness
copies and COTA public key against startup-authenticated identities. Native
protection is reread around Flash access. No live ES256, allocation, new task,
UART authority, Flash/NVS write, reset or repair is introduced. The witness is
not continuous electrical or peer-state authentication. Existing joint-health,
authorization, power, actuator, boot and rollback gates remain independent.

## Desktop Verification

Task evidence is under `artifacts/u5/cota-deployment-witness-20261003/`.
The initial host-runner variable-name error and initial inapplicable BOOT_LOCK
predicate are retained in logs/history, not counted as acceptance. The native
policy was corrected against the local manual before any build or checkpoint.

The public-only synthetic witness uses a discarded, unrelated test signer.
Tests verify real TinyCrypt, startup and live per-byte mutations, asymmetric
copies, key/UID/root changes, read failures and revocation during callbacks.
Native tests compile the actual target source with verbatim pinned CMSIS/HAL
masks, replace only memory-mapped endpoints, and read the verified public boot
artifact. Even nominal native fixtures refuse the actual zero witnesses.

## Open Physical Predicates

Desktop gates passed at the coherent source checkpoint: public Host 73/73
plus focused contracts and corrected native tests, current-database public
quality and scoped native analyzer/format. Normal/Primary RAM is 281096/281656 B,
ROM is 704584/721120 B; static fit passes. Primary witnesses/key are `.rodata`.
ARM local live-reader frame is 816 B; complete call-stack/timing is not measured.
Consolidated review: `artifacts/u5/cota-deployment-witness-20261003/review.md`.

Verified desktop checkpoint: `f991ed82d526be0b0ee9c3f17ef5007deda3bf33`.
Both public builders reran with identical ELF/map hashes; fresh public Host
again passed 73/73 and the real crypto/native contracts. Firmware/tests are
unchanged from coherent `c4ee1fc`; final closeout changes only this record.

Real option-byte/root/wiring readback, witness issuance/inclusion, U5 protected
Trust/Admission bootstrap and commissioning are still open. New total startup
and live call-stack/timing/cache behavior requires deployed measurements; local
frames and map fit do not prove those metrics. Never flash dirty/WIP outputs.
Missing battery/load/current/thermal/calibration/OE/PWM/mechanics/power-cut,
matched signed pair, paired upgrade/60-second confirmation/recovery/rollback
and phone acceptance are not waived by this implementation.
