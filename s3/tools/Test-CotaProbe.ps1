[CmdletBinding()]
param([string]$OutputRoot)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$dir=if ([string]::IsNullOrWhiteSpace($OutputRoot)) { Join-Path $root '../artifacts/s3/cota-probe-20260912' } else { [IO.Path]::GetFullPath($OutputRoot) }
New-Item -ItemType Directory -Force $dir | Out-Null
& clang @cotaHostCryptoArguments -std=c11 -Wall -Wextra -Wpedantic -Werror -I (Join-Path $root 'app') (Join-Path $root 'tests/test_cota_probe.c') (Join-Path $root 'app/s3_cota_probe.c') (Join-Path $root 'app/s3_cota_admit_owner.c') (Join-Path $root 'app/s3_cota_session_owner.c') (Join-Path $root 'app/s3_cota_link.c') -o (Join-Path $dir 'test-probe.exe')
if($LASTEXITCODE){throw 'Probe compile failed'}
& (Join-Path $dir 'test-probe.exe')
if($LASTEXITCODE){throw 'Probe tests failed'}
