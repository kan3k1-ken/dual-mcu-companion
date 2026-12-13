[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$board=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$tiny=Join-Path $board 'third_party/mcuboot-2.4.0/ext/tinycrypt/lib'
$output=Join-Path $board 'target/artifacts/host-tools/test_trust_commission.exe'
New-Item -ItemType Directory -Force (Split-Path -Parent $output) | Out-Null
$sources=@('tests/host/test_u5_cota_trust_commission.c','app/u5_cota_trust_commission.c','app/u5_cota_trust_policy.c','app/u5_cota_crypto.c') | ForEach-Object {Join-Path $board $_}
$sources+=@('sha256.c','ecc.c','ecc_dsa.c','utils.c') | ForEach-Object {Join-Path $tiny ('source/'+$_)}
& clang -std=c11 -Wall -Wextra -Wpedantic -Werror -I (Join-Path $board 'app') -I (Join-Path $tiny 'include') @sources -o $output
if($LASTEXITCODE -ne 0){throw 'Trust commissioning host compilation failed'}
& $output
if($LASTEXITCODE -ne 0){throw 'Trust commissioning host checks failed'}
