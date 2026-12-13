[CmdletBinding()]
param([switch]$UsbBoardOnly)
$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$tinycrypt = Join-Path $u5Root 'third_party/mcuboot-2.4.0/ext/tinycrypt/lib'
$output = Join-Path $u5Root "target/artifacts/host-tools/test_u5_cota_paired_rollback-$PID.exe"
$policyFlags = @('-DCOMPANION_COTA_USB_BOARD_ONLY=' + [int]$UsbBoardOnly.IsPresent)
if ($UsbBoardOnly) { $output = $output -replace '\.exe$', '-usb.exe' }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$sources = @('tests/host/test_u5_cota_rollback_owner.c', 'app/u5_cota_rollback_owner.c',
    'app/u5_cota_admission_journal.c', 'app/u5_cota_image_transfer.c', 'app/u5_cota_install_journal.c',
    'app/u5_cota_snapshot.c', 'app/u5_cota_health.c', 'app/u5_cota_peer_facts.c') |
    ForEach-Object { Join-Path $u5Root $_ }
$includes = @('app', 'target', 'bsp', 'bootloader/include', '../contracts') |
    ForEach-Object { '-I'; Join-Path $u5Root $_ }
& clang -std=c11 -Wall -Wextra -Wpedantic -Werror @policyFlags @includes -I (Join-Path $tinycrypt 'include') `
    @sources (Join-Path $tinycrypt 'source/sha256.c') (Join-Path $tinycrypt 'source/utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 paired rollback host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 paired rollback host test failed.' }
