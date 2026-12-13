[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$helper = Join-Path $PSScriptRoot 'S3HilVerification.ps1'
. $helper

$root = Join-Path $env:TEMP 's3-hil-reconciliation-test'
New-Item -ItemType Directory -Path $root -Force | Out-Null
$badLog = Join-Path $root 'bad.log.json'
$goodLog = Join-Path $root 'good.log.json'
$badReport = Join-Path $root 'bad-report.json'
$goodReport = Join-Path $root 'good-report.json'
@{ returncode = 1; stderr = 'Error: **** Verification failure! ****' } |
    ConvertTo-Json | Set-Content -LiteralPath $badLog -Encoding utf8
@{ returncode = 0; stderr = '** Verify OK **' } |
    ConvertTo-Json | Set-Content -LiteralPath $goodLog -Encoding utf8
@{ ok = $true; steps = @(@{ action = 'flash'; result = @{ log_path = $badLog; success_confirmed = $true } }) } |
    ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $badReport -Encoding utf8
@{ ok = $true; steps = @(@{ action = 'flash'; result = @{ log_path = $goodLog; success_confirmed = $true } }) } |
    ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $goodReport -Encoding utf8

if (Test-S3HilVerificationEvidence -ReportPath $badReport) {
    throw 'Expected a report with OpenOCD verification failure to be rejected.'
}
if (-not (Test-S3HilVerificationEvidence -ReportPath $goodReport)) {
    throw 'Expected a report with OpenOCD Verify OK to be accepted.'
}
$noFlashReport = Join-Path $root 'no-flash-report.json'
@{ ok = $true; steps = @() } | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $noFlashReport -Encoding utf8
if (Test-S3HilVerificationEvidence -ReportPath $noFlashReport) {
    throw 'Expected a report without a flash step to be rejected.'
}
Write-Host 'PASS: S3 HIL verification reconciliation red/green checks'
