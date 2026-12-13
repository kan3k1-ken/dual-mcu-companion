[CmdletBinding()]
param(
    [string]$Port = 'COM23',
    [int]$BaudRate = 115200,
    [Parameter(Mandatory = $true)][string]$OutputPath,
    [int]$MaxCaptureSeconds = 120,
    [switch]$ResetBeforeCapture,
    [string[]]$CompletionMarkers = @('HIL camera frame ok', 'HIL audio capture ok')
)

$capture = Join-Path $PSScriptRoot '..\..\tools\Capture-S3Serial.ps1'
$captureArguments = @{
    Port = $Port
    BaudRate = $BaudRate
    OutputPath = $OutputPath
    MaxCaptureSeconds = $MaxCaptureSeconds
    ResetBeforeCapture = $ResetBeforeCapture
    CompletionMarkers = $CompletionMarkers
}
& $capture @captureArguments
exit $LASTEXITCODE
