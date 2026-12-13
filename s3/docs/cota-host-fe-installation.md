# Recoverable host Flash Encryption key installation

This explicit maintenance profile supplies the missing host-backed-up FE key
path when Secure Download prevents the ordinary ROM eFuse utility. It is a
software prerequisite for native commissioning, not an OTA acceptance result.

Select `Invoke-Build.ps1 -Environment telesky-esp32-s3-v1-release
-CotaImageCounter 2 -CotaNvsPreserve -CotaStorageWitness -CotaFeKeyInstall
-CotaFeInstallRecipient <public-P256-SEC1-lowercase-hex>
-CotaFeInstallBinding <approved-custody-binding-SHA256>` from a clean verified
board-local checkpoint/closeout. The public recipient is 65 bytes; the binding
is 32 bytes. No private host or release key is a build input. Other profiles
disable the installer and clear its public inputs. Only this profile forces
mbedTLS transient allocations into internal DRAM before FE is active.

At startup, compatible NVS keys must already be present and unchanged with zero
writes. The complete read-only storage witness must cover ten ranges and
0xfff000 bytes. SB/FE must remain disabled, the actual crypt counter must be
zero, KEY0 must remain protected HMAC_UP and KEY1 must be unused. Other XTS
keys reject commissioning. The application performs one exchange and parks
before any product service starts; reset begins a new ephemeral session.

The direct USB wire sends `COTAFE H <base64-hello>\n` and receives exactly
`COTAFE R <base64-reply>\n` within 60 seconds. There is no plaintext key transfer,
key fingerprint, retry or multi-command shell. The hello is 232 bytes:

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 8 | `COTAFEK1` |
| 8 | 4 | Little-endian nonzero application counter |
| 12 | 4 | KEY1, protocol 1, two reserved zeros |
| 16 | 8 | Base MAC, two reserved zeros |
| 24 | 65 | Board ephemeral P256 SEC1 point |
| 89 | 32 | Random HKDF salt |
| 121 | 12 | Random GCM nonce |
| 133 | 32 | SHA256 of the pinned host public point |
| 165 | 32 | Approved device/layout/release-root custody binding |
| 197 | 32 | Clean application version, zero padded |
| 229 | 3 | Reserved zeros |

P256 ECDH derives a 32-byte session key through HKDF-SHA256 with info
`companion-core:s3-host-fe-install:v1`. AES256-GCM authenticates the entire
hello as AAD. The reply has 33 ciphertext bytes and a 16-byte tag. Its
plaintext is one operation byte followed by the 32-byte XTS128 key: operation
0 validates and never calls a writer; operation 1 invokes only the official
`esp_efuse_write_key(KEY1, XTS_AES_128_KEY, key, 32)` once. The SDK batches key,
purpose and read/write/purpose protection; this is not a physically atomic
transaction. The application makes one writer call; the official SDK retains
its own controller burn/retry behavior. Success requires a fresh protection
check. A failed call or postcheck is WRITE_UNCERTAIN: preserve evidence and
inspect actual state; do not retry, activate security or guess a repair.

The host wire codec has no custody, CLI, disk or serial operation. Its caller
must first establish the directly connected device and clean maintenance image
and verify approved production custody. Before native security, the board
cannot cryptographically attest its identity to the host. This first-provision
USB trust boundary does not establish remote or untrusted endpoint security.
Host secrets must be loaded only in memory from independently verified protected
custody. Python immutable secret bytes are not a guaranteed-wipe facility.

Result numbers are DISABLED 0, VALIDATED 1, INSTALLED 2, GATE_REJECTED 3,
SECURITY_REJECTED 4, CRYPTO_REJECTED 5, TRANSPORT_REJECTED 6,
COMMAND_REJECTED 7 and WRITE_UNCERTAIN 8. Output contains only result and write
attempt count. Board plaintext/session/ephemeral buffers are wiped and SDK
contexts freed on exit; early entropy is disabled on all crypto paths.

`Test-CotaFeInstall.ps1` runs the actual board C with the pinned SDK crypto and
an independent Python host against synthetic keys. The public host runner
includes it. `Test-CotaNvsPreserve.ps1` additionally checks regenerated config,
real objects, linked startup, identity and public input binding during each
actual installer build. Desktop success proves no real eFuse installation,
native trust, encrypted boot, paired OTA, or physical battery/actuator behavior.

The actual SDK count-read API returns ESP_OK and writes the count through an
output pointer. Read failure at either security check rejects the command.
The repaired focused desktop run passes 154 independent exchanges; full public
regression passed 118/118 and the affected quality rerun passed with retained
baseline deviations. Actual counter2 firmware compiled and its regenerated
configuration, startup and linked mutation boundary passed inspection. Static
DRAM is 19,448 bytes; the 16 KiB main stack has no measured runtime margin and
the resource contract has undeclared thresholds, so its verdict is UNKNOWN.

The build wrapper initially rejected a concurrent task-owned documentation
edit after successful compilation and artifact inspection. The original source
was restored to clean HEAD and all 12 frozen shared inputs and actual outputs
passed a fresh inspection; that failure remains recorded. Synthetic recipient
scalar1/binding artifacts were built from WIP and remain diagnostic-only. A
hardware task must rebuild the clean verified closeout with the protected real
recipient and production custody binding.
