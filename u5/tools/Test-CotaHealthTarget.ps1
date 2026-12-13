[CmdletBinding()]
param([switch]$UsbBoardOnly)

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $u5Root '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_health_target.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$policyFlags = @('-DCOMPANION_COTA_USB_BOARD_ONLY=' + [int]$UsbBoardOnly.IsPresent)
if ($UsbBoardOnly) { $output = $output -replace '\.exe$', '-usb.exe' }

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror @policyFlags `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $u5Root 'target') `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root 'bootloader\include') `
    -I (Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib\include') `
    -I (Join-Path $integrationRoot 'contracts') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_health_target.c') `
    (Join-Path $u5Root 'app\u5_cota_health_target.c') `
    (Join-Path $u5Root 'app\u5_cota_health.c') `
    (Join-Path $u5Root 'app\u5_cota_snapshot.c') `
    (Join-Path $u5Root 'app\u5_cota_peer_facts.c') `
    -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA HEALTH target host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA HEALTH target host test failed.' }
