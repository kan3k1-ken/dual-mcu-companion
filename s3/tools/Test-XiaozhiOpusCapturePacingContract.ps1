[CmdletBinding()]
param(
    [string]$SourcePath = (Join-Path $PSScriptRoot '..\target\xiaozhi_opus_audio_uplink_target.c'),
    [string]$MainSourcePath = (Join-Path $PSScriptRoot '..\target\main.c')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $SourcePath -PathType Leaf)) {
    throw "Missing Xiaozhi Opus capture source: $SourcePath"
}

$source = Get-Content -LiteralPath $SourcePath -Raw
$mainSource = Get-Content -LiteralPath $MainSourcePath -Raw
$captureMatch = [regex]::Match(
    $source,
    'static void capture_task\s*\([^)]*\)\s*\{(?<body>[\s\S]*?)\r?\n\}',
    [Text.RegularExpressions.RegexOptions]::Singleline)

if (-not $captureMatch.Success) {
    throw 'Xiaozhi Opus capture task is missing.'
}

$body = $captureMatch.Groups['body'].Value
if ($body -notmatch 'else if\s*\(frame_queued\)') {
    throw 'The successful Opus-frame path is missing.'
}
if ($body -notmatch 'vTaskDelay\s*\(\s*1U\s*\)\s*;') {
    throw 'The active Xiaozhi Opus capture loop must yield for one FreeRTOS tick.'
}

$successPath = [regex]::Match(
    $body,
    'else if\s*\(frame_queued\)\s*\{[\s\S]*?\}\s*/\* A successful I2S read',
    [Text.RegularExpressions.RegexOptions]::Singleline)
if (-not $successPath.Success) {
    throw 'The mandatory capture-loop yield must follow the successful frame path.'
}
if ($mainSource -match 'vTaskDelay\s*\(\s*esp_sr_voice_ready\s*\?\s*pdMS_TO_TICKS\s*\(\s*1U\s*\)') {
    throw 'The Xiaozhi main loop converts its active delay to zero scheduler ticks at 100 Hz.'
}
if ($mainSource -notmatch 'vTaskDelay\s*\(\s*esp_sr_voice_ready\s*\?\s*1U\s*:\s*pdMS_TO_TICKS\s*\(\s*20U\s*\)\s*\)\s*;') {
    throw 'The Xiaozhi main loop must yield at least one FreeRTOS tick while voice processing is active.'
}

Write-Output 'PASS: Xiaozhi capture and main loops yield at least one FreeRTOS tick during active voice processing.'
