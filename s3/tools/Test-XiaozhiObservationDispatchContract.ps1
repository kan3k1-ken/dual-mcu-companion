[CmdletBinding()]
param(
    [string]$MainSourcePath = (Join-Path $PSScriptRoot '..\target\main.c')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $MainSourcePath -PathType Leaf)) {
    throw "Missing S3 main source: $MainSourcePath"
}

$source = Get-Content -LiteralPath $MainSourcePath -Raw
$functionMatch = [regex]::Match(
    $source,
    'static void process_xiaozhi_observations\s*\([^)]*\)\s*\{(?<body>[\s\S]*?)\r?\n\}',
    [Text.RegularExpressions.RegexOptions]::Singleline)

if (-not $functionMatch.Success) {
    throw 'process_xiaozhi_observations is missing.'
}
if ($source -notmatch '#define\s+COMPANION_S3_XIAOZHI_OBSERVATIONS_PER_TURN\s+\(1U\)') {
    throw 'Xiaozhi observation dispatch must retain the one-observation per-turn budget.'
}
$body = $functionMatch.Groups['body'].Value
if ($body -notmatch 'processed\s*<\s*COMPANION_S3_XIAOZHI_OBSERVATIONS_PER_TURN') {
    throw 'Xiaozhi observation dispatch loop is not bounded by its per-turn budget.'
}
if ($body -notmatch '\+\+processed') {
    throw 'Xiaozhi observation dispatch does not advance its bounded-work counter.'
}

Write-Output 'PASS: Xiaozhi observation dispatch is bounded to one non-actuating observation per S3 service turn.'
