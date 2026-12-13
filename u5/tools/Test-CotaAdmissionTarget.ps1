[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_cota_admission_target.exe'
$tinycrypt = Join-Path $u5Root 'third_party\mcuboot-2.4.0\ext\tinycrypt\lib'
$compiler = (Get-Command clang -ErrorAction Stop).Source

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
& $compiler -std=c11 -Wall -Wextra -Wpedantic -Werror `
    '-DCOMPANION_U5_USB_RECOVERY_FROM_SHA256=1' `
    -I (Join-Path $u5Root 'tests\host\stubs') `
    -I (Join-Path $u5Root 'target') `
    -I (Join-Path $u5Root 'bsp') `
    -I (Join-Path $u5Root 'app') `
    -I (Join-Path $u5Root '../contracts') `
    -I (Join-Path $u5Root '../host') `
    -I (Join-Path $u5Root 'bootloader\include') `
    -I (Join-Path $tinycrypt 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_cota_admission_target.c') `
    (Join-Path $u5Root 'target\u5_cota_admission_target.c') `
    (Join-Path $u5Root 'app\u5_cota_admission_journal.c') `
    (Join-Path $u5Root 'app\u5_cota_image_transfer.c') `
    (Join-Path $u5Root 'app\u5_cota_install_journal.c') `
    (Join-Path $u5Root 'app\u5_cota_install_owner.c') `
    (Join-Path $u5Root 'app\u5_cota_snapshot.c') `
    (Join-Path $u5Root 'app\u5_cota_peer_facts.c') `
    (Join-Path $u5Root 'app\u5_cota_trust_policy.c') `
    (Join-Path $u5Root 'app\u5_cota_crypto.c') `
    (Join-Path $u5Root 'bootloader\src\u5_ota_rollback_counter.c') `
    (Join-Path $u5Root 'app\u5_ota_staging.c') `
    (Join-Path $tinycrypt 'source\sha256.c') `
    (Join-Path $tinycrypt 'source\ecc.c') `
    (Join-Path $tinycrypt 'source\ecc_dsa.c') `
    (Join-Path $tinycrypt 'source\utils.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA trusted-admission target host build failed.' }

& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 COTA trusted-admission target host test failed.' }
