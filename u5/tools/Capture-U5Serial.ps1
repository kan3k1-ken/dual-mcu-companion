[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][ValidatePattern('^COM[0-9]+$')][string]$Port,
    [int]$BaudRate = 115200,
    [Parameter(Mandatory = $true)][string]$OutputPath,
    [ValidateRange(1, 3600)][int]$MaxCaptureSeconds = 30,
    [ValidateRange(1, 100000)][int]$MinimumRecords = 3
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$implementation = Join-Path $integrationRoot 'tools\Capture-U5Serial.ps1'

if (-not (Test-Path -LiteralPath $implementation -PathType Leaf)) {
    throw "U5 serial capture implementation is missing: $implementation"
}

& $implementation -Port $Port -BaudRate $BaudRate -OutputPath $OutputPath `
    -MaxCaptureSeconds $MaxCaptureSeconds -MinimumRecords $MinimumRecords
exit $LASTEXITCODE
