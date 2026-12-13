[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if ([string]::IsNullOrWhiteSpace($LogPath)) {
    $LogPath = Join-Path $root 'artifacts/s3/cota-cooperative-staging-20261003/focused.log'
}
$LogPath = [IO.Path]::GetFullPath($LogPath)
$outputRoot = Split-Path -Parent $LogPath
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$lines = [Collections.Generic.List[string]]::new()
$main = Get-Content -LiteralPath (Join-Path $root 's3/target/main.c') -Raw
$backend = Get-Content -LiteralPath (Join-Path $root 's3/target/ota_target_backend.c') -Raw
if ($backend -match '\bcompanion_cota_package_verify\(' -or
    $backend -notmatch 'esp_ota_begin\(b->partition, OTA_WITH_SEQUENTIAL_WRITES' -or
    $main -notmatch 'companion_s3_ota_target_stage_begin\(' -or
    $main -notmatch 'companion_s3_ota_target_stage_step\(' -or
    $main -notmatch '(?s)cota_s3_stage_try_start\(\);\s*cota_s3_stage_try_poll\(\);\s*cota_power_ready_try_commit' -or
    $main.IndexOf('companion_s3_u5_uart_backend_poll(&u5_uart_backend)') -ge
        $main.LastIndexOf('cota_s3_stage_try_poll();')) {
    throw 'Actual main-loop cooperative staging or sequential SDK erase wiring is missing.'
}
$lines.Add('PASS: actual main loop services UART before one staging slice and POWER_READY follows staged readiness')
$lines.Add('SCOPE: actual backend/verifier/CBOR, real Windows SHA-256; SDK, native validation and ES256 trust boundaries mocked; no hardware acceptance')
$crypto = Get-Content -LiteralPath (Join-Path $root 's3/target/cota_crypto.c') -Raw
$hashRegion = [regex]::Match($crypto, '(?ms)^bool companion_cota_hash_region\([^;{]*\)\s*\{.*?^\}')
if (-not $hashRegion.Success) { throw 'Actual activation hash helper is missing.' }
[IO.File]::WriteAllText((Join-Path $outputRoot 'hash-region.inc'),
    $hashRegion.Value + "`n", [Text.UTF8Encoding]::new($false))
$vendor = Join-Path $root 's3/components/cota_cbor/vendor'
$executable = Join-Path $outputRoot 'test_s3_cota_staging_stream.exe'
$compiler = (Get-Command clang -ErrorAction Stop).Source
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-DWIN32_LEAN_AND_MEAN',
    '-DCBOR_PARSER_MAX_RECURSIONS=8',
    '-I', $outputRoot,
    '-I', (Join-Path $root 's3/tests/host/stubs/cota_staging_stream'),
    '-I', (Join-Path $root 's3/tests/host/stubs/cota_partition_identity'),
    '-I', (Join-Path $root 's3/tests/host/stubs'),
    '-I', (Join-Path $root 's3/app'), '-I', (Join-Path $root 's3/target'), '-I', $vendor,
    (Join-Path $root 's3/tests/host/test_s3_cota_staging_stream.c'),
    (Join-Path $root 's3/target/ota_target_backend.c'),
    '-I', (Join-Path $root 'contracts'),
    (Join-Path $root 's3/target/cota_package.c'),
    (Join-Path $vendor 'cborparser.c'), (Join-Path $vendor 'cborparser_dup_string.c'),
    (Join-Path $vendor 'cborvalidation.c'), (Join-Path $vendor 'cborencoder.c'),
    (Join-Path $vendor 'cborencoder_close_container_checked.c'), '-lbcrypt', '-o', $executable)
$lines.Add('RUN: clang C11 actual cooperative backend/verifier regression')
foreach ($line in @(& $compiler @arguments 2>&1)) { $lines.Add([string]$line) }
$code = $LASTEXITCODE
if ($code -eq 0) {
    foreach ($line in @(& $executable 2>&1)) { $lines.Add([string]$line) }
    $code = $LASTEXITCODE
}
$lines.Add("EXIT: $code")
$lines | Set-Content -LiteralPath $LogPath -Encoding utf8
$lines | Write-Output
exit $code
