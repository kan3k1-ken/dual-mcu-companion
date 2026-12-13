[CmdletBinding()]
param([string]$OutputRoot)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$crypto=@(Get-CotaHostCryptoArguments)
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$dir=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{Join-Path $root '../artifacts/s3/s3-cota-remote-relay-20261025/host'}
New-Item -ItemType Directory -Force $dir|Out-Null
$json=Join-Path $env:USERPROFILE '.platformio/packages/framework-espidf/components/json/cJSON'
& clang @crypto -std=c11 -Wall -Wextra -Wpedantic -Werror -I (Join-Path $root app) -I $json (Join-Path $root tests/test_cota_remote_bridge.c) (Join-Path $root app/s3_cota_remote_bridge.c) (Join-Path $json cJSON.c) -o (Join-Path $dir test-remote.exe)
if($LASTEXITCODE){throw 'Remote bridge host compile failed'}
& (Join-Path $dir test-remote.exe)
if($LASTEXITCODE){throw 'Remote bridge host tests failed'}
