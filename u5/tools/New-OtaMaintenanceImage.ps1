[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SnapshotPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$SnapshotSha256,
    [Parameter(Mandatory)][string]$OldPublicKeyPath,
    [Parameter(Mandatory)][string]$SigningKeyPath,
    [Parameter(Mandatory)][string]$AppElfPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$AppElfSha256,
    [Parameter(Mandatory)][string]$BootElfPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$BootElfSha256,
    [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+(\+\d+)?$')][string]$Version,
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$u5Root = Join-Path $integrationRoot 'u5'
foreach ($inputPath in @($SnapshotPath, $OldPublicKeyPath, $SigningKeyPath, $AppElfPath, $BootElfPath)) {
    if (-not (Test-Path -LiteralPath $inputPath -PathType Leaf)) { throw "Missing input: $inputPath" }
}
Import-Module (Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leases = @()
$previousPythonPath = $env:PYTHONPATH
try {
    foreach ($resource in @('source', 'lane', 'evidence')) {
        $leases += Enter-WorkspaceLease -Lane u5 -Resource $resource `
            -TaskId u5-ota-maintenance-preflight-20260912 `
            -RunId ('maintenance-' + $PID) `
            -LockRoot (Join-Path $integrationRoot 'artifacts\u5\locks') -FailFast
    }
    $status = @(git -C $u5Root status --porcelain)
    if ($LASTEXITCODE -ne 0 -or $status.Count -ne 0) {
        throw 'Maintenance packaging requires a clean U5 board-local worktree.'
    }
    $commit = (git -C $u5Root rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0) { throw 'Cannot resolve the U5 commit.' }
    $subject = (git -C $u5Root log -1 --format=%s).Trim()
    if ($LASTEXITCODE -ne 0 -or $subject -notmatch '\b(checkpoint|closeout)\b' -or
            $subject -match 'checkpoint-wip') {
        throw 'Maintenance packaging requires a verified checkpoint or closeout HEAD.'
    }
    $runtime = @(& (Join-Path $PSScriptRoot 'Initialize-McubootTools.ps1'))[-1]
    $env:PYTHONPATH = $runtime.PythonPath
    & $runtime.Python -3 (Join-Path $PSScriptRoot 'ota_maintenance.py') `
        --snapshot $SnapshotPath --snapshot-sha256 $SnapshotSha256 `
        --old-public-key $OldPublicKeyPath --signing-key $SigningKeyPath `
        --app-elf $AppElfPath --app-sha256 $AppElfSha256 `
        --boot-elf $BootElfPath --boot-sha256 $BootElfSha256 `
        --version $Version --commit $commit --output $OutputDirectory
    if ($LASTEXITCODE -ne 0) { throw 'Maintenance packaging rejected the inputs.' }
} finally {
    $env:PYTHONPATH = $previousPythonPath
    foreach ($lease in $leases) { Exit-WorkspaceLease -Lease $lease }
}
