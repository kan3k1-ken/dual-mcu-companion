The explicit `-CotaNvsPreserve -CotaStorageWitness -CotaStorageSnapshot
-CotaSnapshotRecipient <SEC1-public-hex>` release profile exports a read-only
16 MiB recovery snapshot before any product service starts. Normal and native
release profiles disable it and remove the recipient.

The recipient is a per-task P256 encryption key, independent of all signing and
Flash Encryption roots. Its private scalar is persisted only under CurrentUser
DPAPI and account-only Windows ACLs. Firmware embeds only the public point.
Fresh early-boot hardware entropy generates ephemeral P256 material, HKDF salt
and nonce prefix. Entropy collection is disabled before Flash/USB operations.

`COTASNAP H <base64>` contains a 192-byte public header: magic8, little-endian
Flash size/block size/counter/reserved at8, base MAC6 at24, reserved2, SEC1
ephemeral point65 at32, salt32 at97, nonce prefix8 at129, recipient SHA256 at137,
and zero-padded application version23 at169.

`COTASNAP F <base64>` contains index/address/length/flags (four LE uint32), then
AES256-GCM ciphertext and a 16-byte tag. Nonce is prefix8 + index as BE uint32;
AAD is SHA256(header) + frame metadata. HKDF-SHA256 info is
`companion-core:s3-storage-snapshot:v1`. All4096 blocks are double-read; any
drift, SDK error or short/failed transport write stops export. An authenticated
empty frame4096 at address0x1000000 flags1 terminates the stream. Missing,
duplicated, reordered, truncated or unauthenticated data cannot produce a
persisted accepted snapshot. The existing USB Serial/JTAG endpoint sends only
public header and ciphertext. Key bytes and their plaintext hashes never enter
logs or plaintext files.

Host verification binds recipient, public-MAC evidence, source version, exact
image overlay and both retained current non-app witnesses. The previous app is
reconstructed from its original protected backup and the exact maintenance
overlay, then compared independently to both old app-range SHA256/MD5 values.
Both current Flash and previous app remain DPAPI protected and are read back
after persistence. This proves a recoverable *current* state only: the original
filesystem mismatch, permanent security-bit failure, native commissioning and
paired OTA/physical acceptance remain open.

Desktop validation covers 30 real-SDK C fault scenarios and 12 independent host
tests, including complete authenticated export, tamper/truncation, protected
persistence and preflight/capture reset/close failures. The actual ESP-IDF
hardware AES-GCM alias is checked against its SDK header and configuration;
the startup object and linked ELF must have no automatic security writers.
The public `Artifact` mode packages only the exact verified application,
padding to cover the previous programmed footprint. `Preflight` obtains public
security state and returns to the existing application before canonical HIL.
`Capture` requires authenticated EOF, independent storage comparison, protected
readback, unchanged fresh security state and successful reset/serial cleanup.
Desktop checkpoints prove these checks only; complete live capture is a
separate gate and is required before claiming recoverable current storage.

Live validation on 2026-10-05 passed for clean verified checkpoint
`38e661c160564e26857d1a0c5e669a734729365f`. Canonical S3 HIL programmed and
verified only the 290816-byte application at `0x410000`. Capture completed in
101.735 seconds with all 4096 authenticated data frames and authenticated EOF.
Every non-application range matched both retained independent witnesses; the
exact new application overlay and complete previous 5 MiB application were
independently compared. Current Flash and previous application DPAPI snapshots
passed persisted readback. A second offline replay of the retained ciphertext
and protected files also passed. NVS reported READY, zero writes and unchanged
data; the key CRC, erased tail and derived-key equality passed. Fresh security
state before/after remained flags4/cryptcount0, and reset/serial cleanup passed.

Evidence: `artifacts/s3/cota-current-storage-snapshot-20261005/flash-r1-report.json`,
`capture-r1/summary.json` and `capture-r1-offline-replay.log` in the integration
workspace. This closes the bounded current-storage recovery prerequisite. It
does not resolve the historical filesystem/security-bit failures or prove
native commissioning, paired/phone OTA or disconnected battery/actuator behavior.
