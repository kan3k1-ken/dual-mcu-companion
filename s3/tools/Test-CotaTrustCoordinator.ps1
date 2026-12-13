[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$suiteRoot = Join-Path $projectRoot 'artifacts\s3\joint-ota-coordinator-20260906'
$buildRoot = Join-Path $suiteRoot 'trust-build'
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $projectRoot 'artifacts\s3\cota-trust-reaffirm-runtime-20261020\trust-coordinator-test.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
$source = Join-Path $env:USERPROFILE '.platformio/packages/framework-espidf/components/mbedtls/mbedtls'
$compiler = (Get-Command clang -ErrorAction Stop).Source
& cmake -S (Join-Path $suiteRoot 'trust-host') -B $buildRoot -G Ninja "-DCMAKE_C_COMPILER=$compiler" -DCMAKE_BUILD_TYPE=Release "-DMBEDTLS_SOURCE=$source" 2>&1 | Tee-Object -FilePath $LogPath
if ($LASTEXITCODE) { throw 'Trust coordinator host configure failed' }
& cmake --build $buildRoot --target cota_trust_host cota_trust_unencrypted s3_pair_auth_vectors s3_cota_v2_multiplexer s3_cota_authenticated_session s3_cota_pair_record s3_cota_pair_provision s3_cota_pair_unencrypted s3_cota_trust_runtime --parallel 4 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'Trust coordinator host build failed' }
& (Join-Path $buildRoot 's3_pair_auth_vectors.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 pair-auth vectors failed' }
& (Join-Path $buildRoot 's3_cota_v2_multiplexer.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 authenticated COTA UART multiplexer test failed' }
& (Join-Path $buildRoot 's3_cota_authenticated_session.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 authenticated COTA session test failed' }
& (Join-Path $buildRoot 's3_cota_pair_record.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 protected pair-record test failed' }
& (Join-Path $buildRoot 's3_cota_pair_provision.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 one-time protected pair-record provisioning test failed' }
& (Join-Path $buildRoot 's3_cota_pair_unencrypted.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 unencrypted pair-record refusal test failed' }
& (Join-Path $buildRoot 's3_cota_trust_runtime.exe') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'S3 production Trust ingress/authority test failed' }
$env:COTA_CRYPTO_HOST_DLL = Join-Path $buildRoot 'libcota_trust_host.dll'
foreach ($trustSuite in @('test_trust_target.py', 'test_trust_nvs.py')) {
    & python -B (Join-Path $suiteRoot $trustSuite) 2>&1 | Tee-Object -FilePath $LogPath -Append
    if ($LASTEXITCODE) { throw "Production Trust suite failed: $trustSuite" }
}
& python -B (Join-Path $suiteRoot 'test_trust_coordinator.py') 2>&1 | Tee-Object -FilePath $LogPath -Append
if ($LASTEXITCODE) { throw 'Trust coordinator behavioral tests failed' }
