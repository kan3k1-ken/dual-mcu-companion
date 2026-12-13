# COTA first-provisioning maintenance scope

Task: s3-cota-first-provision-20261003.

The explicit release build option `-CotaFirstProvision` enables a dedicated
maintenance image. Default release and development builds keep it off. This
image stops before all product services, UART, networking and runtime OTA
owners. It is not a normal application, successor image or paired OTA test.

Runtime prerequisites are actual Secure Boot, release Flash Encryption,
internal-RAM stack, native-verified clean confirmed running image and existing
encrypted NVS keys. No key generation, erase, boot selection, reset, eFuse or
other partition operation is performed. The native firmware signature is the
maintenance authority; this mode is never exposed over HTTP or client fields.

Only `cota_trust/policy0,policy1`, `cota_admit/binding0,binding1` and
`cota_floor/floor0,floor1` may be seeded. The trust seed is the existing
same-PC public release root, environment release, epoch 1, one enabled key.
Admission seeds are identical EMPTY generation-zero records; floor seeds are
identical generation-one records with the measured running native descriptor
counter. A maintenance image built with counter 2 will seed floor 2, not 1;
the later OTA candidate must have a strictly greater counter.

Every namespace is inspected before the first write. Different, malformed or
used records and any existing transaction/decision/boot/health history cause
rejection with zero writes. Missing records may be completed only when all
existing seed records match exactly. Each missing record is committed and
read back; uncertain SDK outcomes latch failure for this boot. Reboot into
a native-verified maintenance image may reconcile only identical policy/floor
seeds. A different source counter or policy is rejected rather than migrated.

Status reports result, measured source counter, policy epoch and confirmed
record-write count. It contains no private signing key, raw NVS key, record
buffer, administrator credential or token. READY proves only seed/readback
completion, never independent physical binding, stable power or paired OTA.

Desktop tests exercise the actual target write implementation with SDK/crypto
mocks and TinyCBOR plus actual floor codecs. Actual signature trust, power-loss
behavior, native verification timing and provisioning remain hardware checks.
The separate development/source firmware is preserved. Nothing is flashed by
this task.

## Desktop verification checkpoint

Clean implementation ba6a742 passed all declared desktop gates: 49 target
initializer fault/restart scenarios, the full public Host suite 118/118,
public quality with its unchanged recorded baseline deviation, scoped
maintenance analysis and isolated release-maintenance build. Native checksum,
hash, source/counter identity and unchanged partition layout passed. The BIN
is 327680 bytes; RAM 18320 bytes and static Flash 287295 bytes. The resource
contract reports UNKNOWN/nonblocking because no RAM limit is declared; target
stack and timing remain unmeasured. Consolidated review approves desktop
closeout with those explicit limitations.

The unsigned WIP binary remains diagnostic-only. Rebuild from a clean verified
checkpoint/closeout before release signing or HIL. Its maintenance counter 2
seeds floor 2, so a later normal OTA candidate must have counter greater than
2. USB-only operation with battery and servos absent does not substitute for
actual deployment, measured stable power or mechanical acceptance. Complete
all available fault/target verification without skipping those requirements.

Verified desktop checkpoint: 8de30ed1519be6e04ae8348bb760bb112c1dcce6.
The closeout is record-only; implementation and tests are unchanged from the
reviewed build. Device deployment and paired acceptance are separate gates.
