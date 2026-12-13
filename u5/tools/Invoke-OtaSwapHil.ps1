[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [Parameter(Mandatory = $true)][string]$ImageManifestPath,
    [ValidateSet('StageAndBoot', 'ObserveStagedCandidate', 'RecoverCaptureQuarantine', 'ResetForRevert')]
    [string]$Operation = 'StageAndBoot',
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')]
    [string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID,
    [switch]$PreflightOnly
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$taskId = 'u5-v1-current-ota-hil-20261004'
if (-not $AllowHardware -or $env:EMBEDDED_TASK_ID -cne $taskId) {
    throw 'The exact active U5 OTA task and -AllowHardware are required.'
}
if ([string]::IsNullOrWhiteSpace($RunId)) {
    $RunId = 'u5-ota-swap-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff')
}
$config = Join-Path $env:APPDATA 'agentic-hil/projects/companion-core-u5-root/config.yaml'
$manifest = [IO.Path]::GetFullPath((Join-Path $root $ImageManifestPath))
$authority = @($config, $PSCommandPath, (Join-Path $PSScriptRoot 'ota_swap_hil.py'),
    $manifest, (Join-Path $root ".codex/workspaces/u5/tasks/$taskId.json"),
    (Join-Path $root '.codex/workspaces/u5/governance.json'),
    (Join-Path $root '.codex/workspaces/u5/lane.json'),
    (Join-Path $root 'tools/Capture-U5Serial.ps1'))
$handles = @(); $leases = @()
$previousConfig = $env:AGENTIC_HIL_CONFIG
try {
    foreach ($path in $authority) {
        $handles += [IO.File]::Open($path, 'Open', 'Read', 'Read')
    }
    $env:AGENTIC_HIL_CONFIG = $config
    Import-Module (Join-Path $root 'tools/lib/workspace/WorkspaceLease.psm1') -Force
    foreach ($resource in @('hil', 'debugger')) {
        $leases += Enter-WorkspaceLease -Lane u5 -Resource $resource -TaskId $taskId `
            -RunId $RunId -LockRoot (Join-Path $root 'artifacts/u5/locks') -FailFast
    }
    $arguments = @('-B', (Join-Path $PSScriptRoot 'ota_swap_hil.py'),
        '--manifest', $manifest, '--operation', $Operation, '--run-id', $RunId)
    if ($PreflightOnly) { $arguments += '--preflight-only' }
    else { $arguments += '--allow-hardware' }
    $venvPython = Join-Path (Split-Path (Split-Path $root -Parent) -Parent) '.venv/Scripts/python.exe'
    $pythonExe = if ($env:COMPANION_PYTHON) { $env:COMPANION_PYTHON } elseif (Test-Path -LiteralPath $venvPython -PathType Leaf) { $venvPython } else { (Get-Command python -ErrorAction Stop).Source }
    & $pythonExe @arguments
    if ($LASTEXITCODE -ne 0) {
        throw 'U5 OTA operation refused/failed. Preserve its diagnostics; no automatic retry.'
    }
}
finally {
    $env:AGENTIC_HIL_CONFIG = $previousConfig
    foreach ($lease in $leases) { Exit-WorkspaceLease -Lease $lease }
    foreach ($handle in $handles) { $handle.Dispose() }
}
