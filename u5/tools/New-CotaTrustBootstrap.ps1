[CmdletBinding()]
param(
    [ValidateSet('prepare', 'verify')][string]$Action = 'prepare',
    [Parameter(Mandatory)][string]$SnapshotPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$SnapshotSha256,
    [Parameter(Mandatory)][string]$BootPublicKeyPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$BootPublicKeySha256,
    [Parameter(Mandatory)][string]$CotaPublicKeyPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$CotaPublicKeySha256,
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
Import-Module (Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leases = @()
$previousPythonPath = $env:PYTHONPATH
$taskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'u5-cota-trust-bootstrap-20261003' } else { $env:EMBEDDED_TASK_ID }
try {
    foreach ($resource in @('source', 'lane', 'evidence')) {
        $leases += Enter-WorkspaceLease -Lane u5 -Resource $resource -TaskId $taskId `
            -RunId ('trust-bootstrap-' + $PID) `
            -LockRoot (Join-Path $integrationRoot 'artifacts\u5\locks') -FailFast
    }
    $runtime = @(& (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1'))[-1]
    $env:PYTHONPATH = $runtime.PythonPath
    $codec = & (Join-Path $PSScriptRoot 'Build-CotaTrustCodec.ps1')
    & $runtime.Python -3 -B (Join-Path $PSScriptRoot 'cota_trust_bootstrap.py') $Action `
        --snapshot $SnapshotPath --snapshot-sha256 $SnapshotSha256 `
        --boot-public-key $BootPublicKeyPath --boot-public-key-sha256 $BootPublicKeySha256 `
        --cota-public-key $CotaPublicKeyPath --cota-public-key-sha256 $CotaPublicKeySha256 `
        --codec $codec.Path --codec-sha256 $codec.Sha256 --output $OutputDirectory
    if ($LASTEXITCODE -ne 0) { throw 'Offline first Trust preparation/reverification refused.' }
} finally {
    $env:PYTHONPATH = $previousPythonPath
    foreach ($lease in $leases) { Exit-WorkspaceLease -Lease $lease }
}
