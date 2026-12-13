[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $u5Root 'target\artifacts\host-boot-recovery.exe'
$clang = (Get-Command clang -ErrorAction Stop).Source
& $clang -std=c11 -Wall -Wextra -Werror `
    -I (Join-Path $u5Root 'bootloader\include') -I (Join-Path $u5Root 'app') `
    (Join-Path $u5Root 'bootloader\tests\test_u5_boot_recovery.c') `
    (Join-Path $u5Root 'bootloader\src\u5_boot_recovery.c') `
    (Join-Path $u5Root 'app\u5_ota_transport.c') (Join-Path $u5Root 'app\u5_ota_staging.c') `
    -o $output
if ($LASTEXITCODE -ne 0) { throw 'Boot recovery host test compilation failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'Boot recovery host test failed.' }
Write-Output 'U5 boot recovery: PASS'
