[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$entryPoint = Join-Path $PSScriptRoot 'Capture-Serial.ps1'
if (-not (Test-Path -LiteralPath $entryPoint -PathType Leaf)) {
    throw "Missing S3 serial capture entry point: $entryPoint"
}

$command = Get-Command $entryPoint -ErrorAction Stop
$requiredParameters = @('Port', 'BaudRate', 'OutputPath', 'MaxCaptureSeconds', 'ResetBeforeCapture',
    'CompletionMarkers')
foreach ($parameter in $requiredParameters) {
    if (-not $command.Parameters.ContainsKey($parameter)) {
        throw "S3 serial capture entry point is missing parameter: $parameter"
    }
}

Write-Host 'PASS: S3 serial capture entry point exposes the lane-safe capture contract.'
