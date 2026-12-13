[CmdletBinding()]
param(
    [string]$SdkconfigPath = (Join-Path $PSScriptRoot '..\sdkconfig.telesky-esp32-s3'),
    [int]$RequiredVfsCount = 12
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($RequiredVfsCount -lt 12) {
    throw 'The official ESP-Claw runtime contract requires at least twelve VFS registrations.'
}
if (-not (Test-Path -LiteralPath $SdkconfigPath -PathType Leaf)) {
    throw "S3 sdkconfig was not found: $SdkconfigPath"
}

$line = Get-Content -LiteralPath $SdkconfigPath |
    Where-Object { $_ -match '^CONFIG_VFS_MAX_COUNT=\d+$' } |
    Select-Object -First 1
if ($null -eq $line -or $line -notmatch '^CONFIG_VFS_MAX_COUNT=(\d+)$') {
    throw 'CONFIG_VFS_MAX_COUNT is missing from the active S3 sdkconfig.'
}

$actual = [int]$Matches[1]
if ($actual -lt $RequiredVfsCount) {
    throw "S3 VFS registration contract failed: actual=$actual required=$RequiredVfsCount (official ESP-Claw RAMFS is registered after existing product VFS users)."
}

Write-Output "PASS: CONFIG_VFS_MAX_COUNT=$actual satisfies official ESP-Claw minimum $RequiredVfsCount for RAMFS registration."
