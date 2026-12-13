# U5 HIL Flash Scope

`Invoke-Hil.ps1` flashes only the canonical U5 `target.elf` through the fixed
Agentic HIL reactor. A real flash task must be the active `u5-firmware` task,
bind a clean U5 `HEAD` and the artifact SHA-256, and explicitly set boolean
`cli`, `hardware`, `flash`, and `reset` permissions to `true`.

The task's `flashScope` has exactly three fields: `programRanges`,
`eraseRanges`, and `maintenanceClass`. Each range is a half-open pair with
`start` and `endExclusive`. Derive program ranges from the bound ELF's
file-backed ARM `PT_LOAD` physical addresses (`p_paddr` through
`p_paddr + p_filesz`); ignore fileless BSS segments. Merge adjacent spans.
Erase ranges must exactly match those spans rounded outward to U5's 8 KiB
Flash pages and merged. Do not copy a range from another build.

`application` and `primary-recovery` scopes are confined to Primary,
`0x08020000` through `0x080F0000`. `bootloader-recovery` must actually overlap
the Bootloader and may cover only Bootloader plus Primary. The generic HIL
runner refuses OTA Secondary (`0x080F0000` and above) and always refuses the
Persistent/Reserved tail (`0x081D0000` through `0x08200000`). OTA staging must
use the COTA path, not direct generic ELF flashing.

The canonical reactor permits only telemetry UART open, bound-ELF flash with
reset, and UART close. Success evidence requires a fresh report for the exact
artifact, successful verify/reset, clean leases and safe cleanup. Preflight is
read-only; neither it nor a normal-runtime flash proves paired OTA staging,
trial, confirmation, rollback, or release acceptance.
