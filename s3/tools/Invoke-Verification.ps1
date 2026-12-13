[CmdletBinding()]
param(
    [switch]$SkipQuality,
    [switch]$SkipBuild,
    [switch]$SkipTest,
    [switch]$CtestOnly,
    [switch]$IncludeSimulation,
    [switch]$IncludeHil,
    [switch]$AllowHardware,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')][string]$RunId
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ') }
Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-verification' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane s3 -Resource verification -TaskId $leaseTaskId -RunId $RunId -LockRoot (Join-Path $root 'artifacts\s3\locks') -FailFast
try {
if ($IncludeSimulation) { throw 'S3 lane has no generic simulation action; select a task-owned simulator contract.' }
if ($IncludeHil -and -not $AllowHardware) { throw 'S3 HIL requires explicit -AllowHardware authorization.' }
$reportDir = Join-Path $root 'artifacts\s3'
$reportPath = Join-Path $reportDir 'verification-report.json'
$contractPath = Join-Path $root '.codex\workspaces\s3\embedded-project.json'
New-Item -ItemType Directory -Force -Path $reportDir | Out-Null
$contractHash = (Get-FileHash -LiteralPath $contractPath -Algorithm SHA256).Hash.ToLowerInvariant()
$stages = [Collections.Generic.List[object]]::new()
function Invoke-LaneStage([string]$Name, [string]$Script, [string]$LogPath, [bool]$Skip, [hashtable]$ExtraArgs = @{}) {
    if ($Skip) { $stages.Add([ordered]@{name=$Name;status='skipped';reason='explicitly-skipped';evidence=@()}); return }
    $output = @(& $Script -LogPath $LogPath @ExtraArgs 2>&1); $code = $LASTEXITCODE
    $stages.Add([ordered]@{name=$Name;status=if($code -eq 0){'pass'}else{'fail'};reason=if($code -eq 0){'stage-completed'}else{'stage-exit-nonzero'};exitCode=$code;evidence=@($LogPath.Replace('\','/'))})
    $output | Write-Output
    if ($code -ne 0) { throw "S3 lane stage failed: $Name (exit $code)" }
}
$verdict = 'pass'; $errorMessage = $null
try {
    # Fast -> slow order: host tests first (~9 s with -CtestOnly), then build, then changed-file quality (~5 s).
    $testArgs = if ($CtestOnly) { @{ CtestOnly = $true } } else { @{} }
    Invoke-LaneStage 'test' (Join-Path $PSScriptRoot 'Invoke-HostTests.ps1') (Join-Path $reportDir 'test\latest.log') $SkipTest $testArgs
    Invoke-LaneStage 'build' (Join-Path $PSScriptRoot 'Invoke-Build.ps1') (Join-Path $reportDir 'build\latest.log') $SkipBuild
    Invoke-LaneStage 'quality' (Join-Path $PSScriptRoot 'Invoke-Quality.ps1') (Join-Path $reportDir 'quality\latest.log') $SkipQuality
    if ($IncludeHil) {
        $hilOutput = Join-Path $reportDir "hil\$RunId.log"; New-Item -ItemType Directory -Force -Path (Split-Path -Parent $hilOutput) | Out-Null
        & (Join-Path $PSScriptRoot 'Invoke-Hil.ps1') -AllowHardware -RunId $RunId 2>&1 | Tee-Object -FilePath $hilOutput
        $code = $LASTEXITCODE
        $stages.Add([ordered]@{name='hil';status=if($code -eq 0){'pass'}else{'fail'};reason='explicitly-authorized-target-reactor';exitCode=$code;evidence=@($hilOutput.Replace('\','/'))})
        if ($code -ne 0) { throw "S3 lane HIL failed (exit $code)" }
    } else { $stages.Add([ordered]@{name='hil';status='skipped';reason='requires-explicit-hardware-authorization';evidence=@()}) }
} catch { $verdict = if ($IncludeHil -and $_.Exception.Message -match 'HIL') {'blocked'} else {'fail'}; $errorMessage = $_.Exception.Message }
$selected = @($stages | Where-Object {$_.status -ne 'skipped'} | ForEach-Object {$_.name})
$skipped = @($stages | Where-Object {$_.status -eq 'skipped'} | ForEach-Object {[ordered]@{name=$_.name;reason=$_.reason}})
$failedStageName = if ($null -eq $errorMessage) { 'none' } else { ($stages | Where-Object {$_.status -eq 'fail' -or $_.status -eq 'blocked'} | Select-Object -Last 1).name }
$report = [ordered]@{
    schemaVersion=1; evidenceSchemaVersion=1; lane='s3'; runId=$RunId; projectName='companion-core-s3-lane'; contractSha256=$contractHash; contractFingerprint=$contractHash
    verdict=$verdict; selectedStages=$selected; skippedStages=$skipped
    lifecycle=[ordered]@{retryOwner='lane-wrapper';failureClass=if($null -eq $errorMessage){'none'}else{'local-code'};failedStage=$failedStageName;reentryStage=$failedStageName;sourceChanged=$false;evidenceChanged=$true}
    governance=[ordered]@{lane='s3';path='.codex/workspaces/s3/governance.json';sharedGovernanceReadOnly='.codex/governance.json';status='lane-local'}
    activeReport=[ordered]@{path='artifacts/s3/verification-report.json';canonical=$true;sharedProductStatus='read-only-during-lane-run'}
    provenance=[ordered]@{contract='.codex/workspaces/s3/embedded-project.json';artifactRoot='artifacts/s3';sourceRoot='s3';forbiddenRoots=@('u5','artifacts/u5','.agentic-hil/u5')}
    stages=@($stages); error=$errorMessage
}
$json = $report | ConvertTo-Json -Depth 12
$json | Set-Content -Encoding utf8 -LiteralPath $reportPath
$json
if ($verdict -ne 'pass') { exit 1 }
}
finally { Exit-WorkspaceLease -Lease $lease }
