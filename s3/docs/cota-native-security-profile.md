# Explicit COTA native security build

The public `tools/Invoke-Build.ps1` accepts `-CotaNativeSecurity` only with
`-Environment telesky-esp32-s3-v1-release`. Add `-CotaFirstProvision` for the
existing maintenance application. Ordinary desktop release configuration keeps
Flash Encryption disabled. Both modes use a clean source archive, offline
dependencies, and no private signing keys.

Only the isolated native snapshot's release sdkconfig path is made absolute.
PlatformIO passes this path to the separate IDF bootloader CMake project; a
relative path can otherwise resolve to an unrelated framework-local sdkconfig.
The original platformio.ini is preserved and both snapshot hashes are logged.

The explicit native configuration selects Secure Boot v2 RSA, release-mode
XTS-AES128 Flash Encryption, Flash-protected NVS keys, secure ROM download mode
and no flasher stub. It retains application rollback, the project's journal
counter instead of eFuse antirollback, the fixed partition layout and existing
USB serial console. Debug and insecure download allowances remain disabled.
The native bootloader uses the SDK's size optimization and binary error logs.
Its format strings remain in the bootloader ELF for the official IDF monitor
to decode, reducing flash use without removing error reporting. IDF requires
both log versions to use V2; application logs remain text at their existing
severity but use V2 formatting. Verbose assertions, watchdog and region
protection remain enabled. NDEBUG and muted error-check macros are forbidden.
Default desktop logging is unchanged.

Only the isolated native snapshot adds a config-only bootloader component
using IDF C/C++ compile and link properties for GCC link-time optimization.
PlatformIO discovers this supported component but bypasses application
EXTRA_CMAKE_ARGS. Fat LTO objects retain compatibility with its archive/link
step. Application CMake and optimization remain unchanged. The inspector checks
actual compiler commands and the bootloader linker target before capacity.
The SDK's default `-fno-lto` is removed only from native bootloader link
properties: PlatformIO sorts linker flags, so a later opposing flag otherwise
silently defeats LTO. The actual `bootloader.elf` target must contain LTO and
no opposing flag. Every code unit is checked; IDF's touch-only empty executable
placeholder is identified from the pinned SDK and recorded separately.

GCC's cross-unit objects no longer match the SDK's archive/object-name loader
selectors. Native snapshots therefore derive one local linker script from the
exact pinned SDK SHA-256, adding only a `*ltrans*.o` selector to its existing
loader section. The binding runs after SDK target setup. All SDK memory regions,
addresses, sizes, stack margins and application overwrite boundaries remain
unchanged; the vendor script is never edited. The inspector verifies the exact
transformation and selected target, and checks actual loader/startup map bounds.
Windows CMake CRLF output is compared after CRLF-only normalization; actual
SDK and derivative byte hashes remain recorded. No other difference is allowed.

Add `-CotaNativeBootloaderOnly` to measure the official PlatformIO bootloader
target before compiling the full application. Its report explicitly limits the
result to bootloader capacity; it does not verify the application descriptor or
replace the required full build. Failed output checks are retained in the log.
Retain the inspector's exact app/bootloader ELF hashes for diagnosis and binary
error decoding. The inspector checks both compile databases for NDEBUG as well
as the regenerated SDK assertion settings.
Raw text capture alone cannot establish that bootloader errors are absent.

The native build inspector checks the regenerated sdkconfig, application
header/JSON and bootloader header, the application's actual image counter and
the capacity required for externally signed bootloader/application images.
The pinned official espsecure v2 implementation pads content to 4096 bytes and
appends a 4096-byte signature sector. Signing remains a separate operation.

The desktop-verified maintenance build at counter 2 has a 28672-byte unsigned
bootloader and requires 32768 bytes after SBv2 signing, exactly the unchanged
bootloader boundary. There is no signed bootloader headroom; later changes must
pass the capacity inspector again. Its unsigned application is 327680 bytes
and requires 331776 bytes signed, within the fixed 0x500000 OTA partition.
The verified software closeout does not promote checkpoint-wip output to a
release artifact: rebuild from the clean verified closeout before signing or HIL.

## Commissioning requirements

This configuration is a software prerequisite. Booting its native bootloader
on uncommissioned hardware can permanently burn eFuses and disable JTAG. A
desktop PASS does not authorize or prove these effects.

The existing development NVS uses an HMAC key in KEY0. Switching the default
NVS scheme does not migrate existing data. Establish a recoverable preservation
or migration procedure before using the Flash-protected NVS scheme; do not
silently erase NVS or overwrite KEY0.

Release encryption disables ROM hardware encryption. Secure download mode
permits basic flash write and security-info commands, but prohibits the stub,
memory/flash readback and espefuse. A recovery plan therefore needs a backed-up
host-generated Flash Encryption key and correctly addressed ciphertext images.
Verify the actual native USB recovery behavior and power arrangement before the
irreversible transition. Do not assume an unconnected UART or an exportable
bootloader-generated encryption key.

Missing batteries, actuators and fixed board interconnect remain open physical
acceptance requirements. Their maximum software checks do not waive them.
