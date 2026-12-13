# Compatible NVS-key preservation maintenance

`Invoke-Build.ps1 -Environment telesky-esp32-s3-v1-release -CotaImageCounter 2
-CotaNvsPreserve` selects a maintenance-only application. Normal and native
builds explicitly turn it off. This option cannot be combined with native
security, first provisioning, or a bootloader-only build.

At app_main entry the application derives the existing HMAC KEY0 NVS XTS
configuration using the SDK read-only API. It programs the compatible 68-byte
key/CRC record into the fixed nvs_keys partition. It never generates a key,
erases a partition, mounts or changes NVS, writes eFuses, or starts product
services. Existing programmed bits must belong to the identical record;
compatible interrupted writes can resume, and conflicts fail closed.

The application requires actual Secure Boot and Flash Encryption disabled,
HMAC_UP KEY0, the fixed partition layout, an internal stack, and a clean
nontrial application whose security counter matches the selected build.
Its maintenance configuration explicitly disables Secure Boot, Flash Encryption
and automatic SDK security/ROM-log eFuse startup changes. Normal and native
release settings keep their existing security policy. Compilation and actual
generated config/startup-object inspection reject unsafe maintenance settings.
Only the application is used in this maintenance operation. Its generated
bootloader and filesystem images are not maintenance flash inputs.

The public log is `COTA NVS preservation result=... source_counter=...
writes=... unchanged=...`. Result1 is READY. A first installation reports
writes1/unchanged1; an already complete identical record on a subsequent boot
reports writes0/unchanged1. Every other result requires inspection before the
native-security transition. No key bytes or fingerprints are logged.

The desktop source task verifies 816 fault/restart scenarios, the unchanged
118-test S3 host suite, changed-source quality, and an actual isolated release
build. Board validation must use a fresh build from its clean verified
checkpoint or closeout, with an exact application backup, canonical S3 HIL
authority, and NVS/security comparisons before and after the operation.
Checkpoint-wip artifacts are diagnostic-only and cannot be flashed.

The earlier 5c4ee8c maintenance image inherited the SDK Secure Boot download-mode
default and permanently enabled SECURE_DOWNLOAD_ENABLE before app_main. Its
successful application flash and READY log do not establish no-eFuse-change or
complete storage acceptance. The bit cannot be cleared by an application restore;
do not retry the old ROM Flash-read route, weaken its security checks or erase
keys to reproduce an uncaptured first-write marker. Preserve the failed HIL and
protected original backups; use a separately reviewed board verification route.

The startup repair passed generated sdkconfig/header/JSON/bootloader checks,
compiled SDK startup dependency inspection and final ELF/map binding. The
actual 234576-byte counter2 maintenance image contains the checked initializer
and no automatic security/ROM-log writers. All 15 recorded file hashes and
lengths and 12 frozen shared inputs were rechecked. The first build's report
serialization failure is retained; the corrected inspector passed on that
unchanged build. These are desktop results, not storage or OTA acceptance.

This maintenance is a prerequisite for Flash-protected NVS. Native security
commissioning, recovery, and paired OTA have their own evidence requirements
in the canonical root execution plan.

The explicit additional `-CotaStorageWitness` option removes the compatible
record write branch at compile time. It requires the already complete identical
derived key/CRC record and erased key-partition tail, reports READY with zero
writes and unchanged NVS, then reads every non-key byte of the fixed 16 MiB
Flash twice in bounded chunks. MD5 and SHA256 must agree between independent
reads. Ten logged ranges cover 16,773,120 distinct non-key bytes and include an
extra OTA1 descriptor comparison. The key partition has no public digest.

The witness passed 224 focused scenarios and 1,683,969 checks using independent
Windows CNG references, the public 118-test host suite, changed-source quality
and an actual isolated build at clean WIP 38ccf34. Actual SDK startup and both
maintenance object dependencies contain no automatic security or storage
writers. Static DRAM data/BSS is 18,760 bytes, the fixed internal I/O buffer is
1,024 bytes, and main stack configuration is 16,384 bytes. Linked function
frames are inspected; runtime stack margin is still unmeasured. The existing
resource contract has no acceptance threshold, so its UNKNOWN remains visible.

Board validation uses a fresh clean verified-checkpoint build, exact app-only
canonical flashing, and the native flags4 security baseline. The artifact keeps
the inspected application bytes and appends only FF padding through the previous
maintenance image's sector footprint, so the protected original application
tail can be compared exactly without unexplained earlier-image residue. Original
DPAPI baselines are verified and decrypted only in memory. A distinct restart
must reproduce all storage digests and zero-write key verification. These
desktop results do not establish live storage, native commissioning or paired
OTA acceptance; the historical permanent SD bit and disconnected physical
predicates remain open.
