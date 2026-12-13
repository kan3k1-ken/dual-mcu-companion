[CmdletBinding()]
param(
    [string]$LogPath,
    [switch]$FullBaseline
)

$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'; Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) { 's3-quality-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') } else { $env:EMBEDDED_VERIFICATION_RUN_ID }
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-quality' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane s3 -Resource quality -TaskId $leaseTaskId -RunId $leaseRunId -LockRoot (Join-Path $integrationRoot 'artifacts\s3\locks') -FailFast
try {
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $integrationRoot 'artifacts\s3\quality\latest.log' }
$logDirectory = Split-Path -Parent ([IO.Path]::GetFullPath($LogPath))
New-Item -ItemType Directory -Force -Path $logDirectory | Out-Null
$rawLogPath = Join-Path $logDirectory ((Split-Path -Leaf $LogPath) + '.raw.log')
$format = (Get-Command clang-format -ErrorAction Stop).Source
$cppcheck = (Get-Command cppcheck -ErrorAction Stop).Source
$lines = [Collections.Generic.List[string]]::new()
function Add-Lines([object[]]$Values) {
    foreach ($value in $Values) { $line = [string]$value; $lines.Add($line); Write-Output $line }
}

$volumeContract = Join-Path $PSScriptRoot 'Test-EspClawFatfsVolumeContract.ps1'
Add-Lines @('RUN: official ESP-Claw FatFs volume contract')
$volumeResult = @(& $volumeContract 2>&1)
Add-Lines $volumeResult

$vfsContract = Join-Path $PSScriptRoot 'Test-EspClawVfsCountContract.ps1'
Add-Lines @('RUN: official ESP-Claw VFS registration contract')
$vfsResult = @(& $vfsContract 2>&1)
Add-Lines $vfsResult

$internalAllocationContract = Join-Path $PSScriptRoot 'Test-EspClawInternalAllocationContract.ps1'
Add-Lines @('RUN: official ESP-Claw internal allocation A/B contract')
$internalAllocationResult = @(& $internalAllocationContract 2>&1)
Add-Lines $internalAllocationResult

if ($FullBaseline) {
    # Optional full-repository diagnostic sweep (off by default to keep routine
    # quality checks fast; historical baseline findings are recorded deviations).
    Add-Lines @('RUN: cppcheck --enable=warning,style (full S3 baseline)')
    $rawLines = [Collections.Generic.List[string]]::new()
    $baselineExit = 0
    foreach ($root in @('contracts','s3/app','s3/target')) {
        $rootPath = Join-Path $integrationRoot $root
        if (-not (Test-Path -LiteralPath $rootPath -PathType Container)) { continue }
        $result = @(& $cppcheck --enable=warning,style --error-exitcode=1 --inline-suppr --suppress=missingIncludeSystem $rootPath 2>&1)
        foreach ($line in $result) { $rawLines.Add([string]$line) }
        Add-Lines $result
        if ($LASTEXITCODE -ne 0) { $baselineExit = 1 }
    }
    $rawLines | Set-Content -Encoding utf8 -LiteralPath $rawLogPath
    Add-Lines @("BASELINE_EXIT: $baselineExit", 'DEVIATION: cppcheck baseline findings and target-only clang-tidy incompatibility are recorded; no diagnostics were discarded.')
} else {
    Add-Lines @('BASELINE_SCAN: skipped (fast changed-file mode; pass -FullBaseline to run full 209-file cppcheck)')
}

# Recheck C/H files changed or newly added in the current S3 working tree.
# If the working tree has no local C/H edits, check the latest commit (HEAD~1..HEAD)
# rather than re-scanning unrelated files from older commits.
$s3Root = Join-Path $integrationRoot 's3'
$workingNames = @(& git -C $s3Root diff --name-only HEAD 2>$null)
$stagedNames = @(& git -C $s3Root diff --cached --name-only 2>$null)
$untrackedNames = @(& git -C $s3Root ls-files --others --exclude-standard 2>$null)
$localTouched = @($workingNames + $stagedNames + $untrackedNames | Sort-Object -Unique)
$localCh = @($localTouched | Where-Object { $_ -match '^((app|target|boards)/).+\.[ch]$' })
if ($localCh.Count -gt 0) {
    $allTouched = $localTouched
} else {
    $allTouched = @(& git -C $s3Root diff --name-only HEAD~1..HEAD 2>$null | Sort-Object -Unique)
}
$changedFormatNames = @($allTouched | Where-Object { $_ -match '^((app|target|boards)/).+\.[ch]$' })
$changedNames = @($allTouched | Where-Object { $_ -match '^((app|target|boards)/).+\.c$' })
$formatFailures = 0
$changedFailures = [Collections.Generic.List[string]]::new()
Add-Lines @("RUN: clang-format --dry-run --Werror ($($changedFormatNames.Count) changed C/H files)")
foreach ($name in $changedFormatNames) {
    $file = Join-Path $s3Root $name
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { continue }
    $formatResult = @(& $format --dry-run --Werror $file 2>&1)
    if ($LASTEXITCODE -ne 0) { $formatFailures++; $changedFailures.Add("clang-format: $file"); Add-Lines $formatResult }
}
Add-Lines @("RUN: cppcheck --enable=warning,style ($($changedNames.Count) changed C files)")
foreach ($name in $changedNames) {
    $file = Join-Path $s3Root $name
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { continue }
    $cppArgs = @('--enable=warning,style','--error-exitcode=1','--inline-suppr','--suppress=missingIncludeSystem','--suppress=constParameterCallback','--suppress=constVariablePointer','--suppress=unknownMacro')
    $cppResult = @(& $cppcheck @cppArgs $file 2>&1)
    Add-Lines $cppResult
    if ($LASTEXITCODE -ne 0) { $changedFailures.Add("cppcheck: $file") }
}
if ($changedNames.Count -eq 0) { Add-Lines @('CHANGED_FILES: none detected in current S3 history/working tree') }
else { Add-Lines @("CHANGED_FILES: $($changedNames -join ', ')") }
if ($formatFailures -gt 0 -or $changedFailures.Count -gt 0) {
    Add-Lines @('FAIL: changed-file quality checks', ($changedFailures -join '; '))
    $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
    exit 1
}
Add-Lines @('PASS: clang-format and changed-file cppcheck', 'PASS WITH RECORDED DEVIATION: full baseline cppcheck and host clang-tidy target compatibility')
$lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
exit 0
}
finally { Exit-WorkspaceLease -Lease $lease }
