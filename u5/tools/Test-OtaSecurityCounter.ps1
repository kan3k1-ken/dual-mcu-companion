[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-tools\test_u5_ota_security_counter.exe'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $output) | Out-Null
$compiler = (Get-Command clang -ErrorAction Stop).Source
$bootutil = Join-Path $u5Root 'third_party\mcuboot-2.4.0\boot\bootutil'
& $compiler -std=c11 -Wall -Wextra -Werror `
    -I (Join-Path $u5Root 'bootloader\include') -I (Join-Path $bootutil 'include') `
    (Join-Path $u5Root 'tests\host\test_u5_ota_security_counter.c') `
    (Join-Path $u5Root 'bootloader\src\u5_ota_rollback_counter.c') `
    (Join-Path $u5Root 'bootloader\src\u5_ota_security_counter.c') `
    (Join-Path $bootutil 'src\fault_injection_hardening.c') -o $output
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA security-counter host build failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA security-counter host test failed.' }
