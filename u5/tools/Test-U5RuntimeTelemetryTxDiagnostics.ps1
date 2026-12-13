[CmdletBinding()]
param([string]$LogPath)

$ErrorActionPreference = 'Stop'
$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$root = [IO.Path]::GetFullPath((Join-Path $u5Root '..'))
$outputRoot = Join-Path $u5Root 'target/artifacts/host-tools'
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null

$telemetryPath = Join-Path $u5Root 'app/u5_runtime_telemetry.c'
$telemetry = Get-Content -LiteralPath $telemetryPath -Raw
foreach ($field in @('telemetry_tx_start_attempts', 'telemetry_tx_start_failures',
                     'telemetry_tx_completions', 'telemetry_tx_hal_errors')) {
    if ($telemetry -notmatch ('\\"' + [regex]::Escape($field) + '\\":%lu')) {
        throw "Runtime JSONL formatter does not publish '$field'."
    }
}

$compiler = (Get-Command clang -ErrorAction Stop).Source
$executable = Join-Path $outputRoot 'test_u5_runtime_telemetry_tx_diagnostics.exe'
$output = @(
    'runtimeTelemetrySha256=' +
        (Get-FileHash -LiteralPath $telemetryPath -Algorithm SHA256).Hash.ToLowerInvariant()
)
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Werror',
    '-I', (Join-Path $u5Root 'app'), '-I', (Join-Path $u5Root 'bsp'),
    (Join-Path $u5Root 'tests/host/test_u5_runtime_telemetry_tx_diagnostics.c'),
    (Join-Path $u5Root 'app/u5_runtime_telemetry_tx.c'),
    $telemetryPath, '-o', $executable)
$output += @(& $compiler @arguments 2>&1)
$code = $LASTEXITCODE
if ($code -eq 0) { $output += @(& $executable 2>&1); $code = $LASTEXITCODE }
if ($LogPath) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath) | Out-Null
    $output | Set-Content -LiteralPath $LogPath -Encoding utf8
}
$output | Write-Output
if ($code -ne 0) { throw "U5 runtime telemetry TX diagnostics failed: $code" }
