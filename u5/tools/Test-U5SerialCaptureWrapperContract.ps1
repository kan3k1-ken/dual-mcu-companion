[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$wrapper = Join-Path $PSScriptRoot 'Capture-U5Serial.ps1'
if (-not (Test-Path -LiteralPath $wrapper -PathType Leaf)) {
    throw 'The U5 lane must expose a target-local serial capture entrypoint.'
}

$content = Get-Content -LiteralPath $wrapper -Raw
if ($content -notmatch 'Capture-U5Serial\.ps1' -or
    $content -notmatch 'MaxCaptureSeconds' -or
    $content -match '(?i)s3') {
    throw 'The U5 serial capture wrapper must forward bounded capture arguments without cross-target references.'
}

Write-Host 'PASS: U5 serial capture wrapper is target-local and bounded.'
