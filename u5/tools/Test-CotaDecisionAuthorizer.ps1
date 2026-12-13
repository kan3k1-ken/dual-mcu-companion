[CmdletBinding()]
param([switch]$UsbBoardOnly)

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_decision_authorizer.exe'
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$policyFlags = @('-DCOMPANION_COTA_USB_BOARD_ONLY=' + [int]$UsbBoardOnly.IsPresent)
if ($UsbBoardOnly) { $output = $output -replace '\.exe$', '-usb.exe' }

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror @policyFlags `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $u5Root 'target') `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root 'bootloader\include') `
    -I (Join-Path $u5Root '..\contracts') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_decision_authorizer.c') `
    (Join-Path $u5Root 'app\u5_cota_decision_authorizer.c') `
    (Join-Path $u5Root 'app\u5_cota_admission_journal.c') `
    (Join-Path $u5Root 'app\u5_cota_snapshot.c') `
    (Join-Path $u5Root 'app\u5_cota_peer_facts.c') `
    (Join-Path $u5Root 'app\u5_cota_health.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\utils.c') `
    -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA decision authorizer host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA decision authorizer host test failed.' }
