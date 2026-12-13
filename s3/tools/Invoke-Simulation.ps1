[CmdletBinding()]
param([string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ') }
Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-simulation' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane s3 -Resource simulation -TaskId $leaseTaskId -RunId $RunId -LockRoot (Join-Path $root 'artifacts\s3\locks') -FailFast
try {
$path = Join-Path $root 'artifacts\s3\simulation-report.json'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
$report = [ordered]@{schemaVersion=1;lane='s3';runId=$RunId;status='skipped';reason='normal lane has no generic simulation; invoke a task-owned simulator contract';artifactRoot='artifacts/s3'}
$report | ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 -LiteralPath $path
$report | ConvertTo-Json -Depth 8
}
finally { Exit-WorkspaceLease -Lease $lease }
