[CmdletBinding()]
param(
    [string]$SdkconfigPath = (Join-Path $PSScriptRoot '..\sdkconfig.telesky-esp32-s3'),
    [int]$RequiredVolumeCount = 3
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($RequiredVolumeCount -lt 3) {
    throw 'The official ESP-Claw storage contract requires at least three FatFs volumes.'
}
if (-not (Test-Path -LiteralPath $SdkconfigPath -PathType Leaf)) {
    throw "S3 sdkconfig was not found: $SdkconfigPath"
}

$line = Get-Content -LiteralPath $SdkconfigPath |
    Where-Object { $_ -match '^CONFIG_FATFS_VOLUME_COUNT=(\d+)$' } |
    Select-Object -First 1
if ($null -eq $line) {
    throw 'CONFIG_FATFS_VOLUME_COUNT is missing from the active S3 sdkconfig.'
}

$actual = [int]$Matches[1]
if ($actual -lt $RequiredVolumeCount) {
    throw "S3 FatFs volume contract failed: actual=$actual required=$RequiredVolumeCount (MicroSD + /system + /fatfs)."
}

Write-Output "PASS: CONFIG_FATFS_VOLUME_COUNT=$actual satisfies official ESP-Claw minimum $RequiredVolumeCount (MicroSD + /system + /fatfs)."
