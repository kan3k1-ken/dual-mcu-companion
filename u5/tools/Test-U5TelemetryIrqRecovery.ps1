[CmdletBinding()]
param([string]$LogPath, [switch]$BehaviorOnly)
$ErrorActionPreference = 'Stop'

$mainPath = Join-Path $PSScriptRoot '..\target\Core\Src\main.c'
$main = Get-Content -LiteralPath $mainPath -Raw
if (-not $BehaviorOnly) {
$entry = [regex]::Match($main, '(?m)^static bool\r?\nstart_u5_runtime_telemetry_tx')
if (-not $entry.Success) { throw 'Telemetry transmit entrypoint is missing.' }
$start = $entry.Index
$end = $main.IndexOf('static void service_u5_runtime_telemetry_tx', $start)
if ($end -lt 0) { throw 'Telemetry service boundary is missing.' }
$transmit = $main.Substring($start, $end - $start)

if ($main -notmatch 'static void ensure_u5_runtime_telemetry_irq\(void\)\s*\{\s*HAL_NVIC_EnableIRQ\(USART1_IRQn\);\s*\}') {
    throw 'Telemetry IRQ recovery must use an idempotent USART1 IRQ enable helper.'
}
foreach ($token in @(
    'companion_u5_runtime_telemetry_tx_record_start\(&g_u5_telemetry_tx, status == HAL_OK\)',
    'companion_u5_runtime_telemetry_tx_record_hal_error\(&g_u5_telemetry_tx\)',
    'companion_u5_runtime_telemetry_tx_complete\(&g_u5_telemetry_tx\)'
)) {
    if ($main -notmatch $token) { throw "Missing USART1 telemetry diagnostic hook: $token" }
}
if ($main -match 'while\s*\([^)]*huart1|HAL_UART_Transmit\(&huart1') {
    throw 'USART1 telemetry diagnostics must not add polling or blocking transmit.'
}
if ($transmit.IndexOf('ensure_u5_runtime_telemetry_irq();') -lt 0 -or
    $transmit.IndexOf('ensure_u5_runtime_telemetry_irq();') -gt
        $transmit.IndexOf('HAL_UART_Transmit_IT(&huart1')) {
    throw 'Telemetry IRQ must be enabled before every asynchronous USART1 transmit.'
}
$initEnable = $main.IndexOf('HAL_NVIC_EnableIRQ(USART1_IRQn);')
$firstCheckpoint = $main.IndexOf('emit_u5_runtime_telemetry_checkpoint(HAL_GetTick());')
if ($initEnable -lt 0 -or $firstCheckpoint -lt 0 -or $initEnable -gt $firstCheckpoint) {
    throw 'The first diagnostic UART checkpoint must be after USART1 IRQ enable.'
}
foreach ($forbidden in @(
    'HAL_NVIC_ClearPendingIRQ(USART1_IRQn)',
    'HAL_UART_AbortTransmit(&huart1)',
    'HAL_UART_Transmit(&huart1'
)) {
    if ($main.Contains($forbidden)) { throw "Telemetry IRQ recovery must not add $forbidden." }
}
Write-Output 'U5 telemetry USART1 IRQ recovery contract: PASS'
}

$u5Root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$outputRoot = Join-Path $u5Root 'target/artifacts/host-tools'
New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
$helper = [regex]::Match($main,
    '(?m)^static void ensure_u5_runtime_telemetry_irq\(void\) \{[^\r\n]*\}')
$service = [regex]::Match($main,
    '(?ms)^static void service_u5_runtime_telemetry_tx\(void\) \{.*?^\}')
if (-not $helper.Success -or -not $service.Success) {
    throw 'Exact telemetry helper/service source extraction failed.'
}
$include = Join-Path $outputRoot 'telemetry-irq-service.inc'
($helper.Value + "`n`n" + $service.Value + "`n") |
    Set-Content -LiteralPath $include -Encoding utf8
$compiler = (Get-Command clang -ErrorAction Stop).Source
$executable = Join-Path $outputRoot 'test_u5_telemetry_irq_recovery.exe'
$arguments = @('-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
    '-I', (Join-Path $u5Root 'app'), '-I', (Join-Path $u5Root 'bsp'),
    '-I', $outputRoot)
$output = @(
    'Actual-source telemetry service mainSha256=' +
        (Get-FileHash -LiteralPath $mainPath -Algorithm SHA256).Hash.ToLowerInvariant()
    'Actual-source telemetry service includeSha256=' +
        (Get-FileHash -LiteralPath $include -Algorithm SHA256).Hash.ToLowerInvariant()
)
$output += @(& $compiler @arguments `
    (Join-Path $u5Root 'tests/host/test_u5_telemetry_irq_recovery.c') `
    (Join-Path $u5Root 'app/u5_runtime_telemetry_tx.c') -o $executable 2>&1)
$code = $LASTEXITCODE
if ($code -eq 0) { $output += @(& $executable 2>&1); $code = $LASTEXITCODE }
if ($LogPath) { $output | Set-Content -LiteralPath $LogPath -Encoding utf8 }
$output | Write-Output
if ($code -ne 0) { throw "Actual-source telemetry IRQ recovery behavior failed: $code" }
