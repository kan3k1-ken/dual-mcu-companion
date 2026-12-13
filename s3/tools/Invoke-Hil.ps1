[CmdletBinding()]
param([Parameter(Mandatory = $true)][switch]$AllowHardware,[switch]$PreflightOnly,[string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID)
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = 's3-hil-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') }
Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-hil' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane s3 -Resource hil -TaskId $leaseTaskId -RunId $RunId -LockRoot (Join-Path $root 'artifacts\s3\locks') -FailFast
try {
$hilArgs = @{ AllowHardware = $AllowHardware; PreflightOnly = $PreflightOnly }
$effectiveRunId = $RunId
if ([string]::IsNullOrWhiteSpace($effectiveRunId)) {
    $effectiveRunId = 's3-hil-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmss')
}
$hilArgs.RunId = $effectiveRunId
& (Join-Path $PSScriptRoot '..\..\tools\Invoke-S3AgenticHil.ps1') @hilArgs
$dispatcherExit = $LASTEXITCODE
if ($dispatcherExit -ne 0 -or $PreflightOnly) { exit $dispatcherExit }
. (Join-Path $PSScriptRoot 'S3HilVerification.ps1')
$reportPath = Join-Path $PSScriptRoot '..\..\.agentic-hil\reports\s3\last-report.json'
if (-not (Test-S3HilVerificationEvidence -ReportPath $reportPath)) {
    Write-Error "S3 HIL report failed OpenOCD evidence reconciliation: $reportPath"
    exit 1
}
exit 0
}
finally { Exit-WorkspaceLease -Lease $lease }
