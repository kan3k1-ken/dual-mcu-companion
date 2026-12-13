[CmdletBinding()]
param(
    [string]$LogPath,
    [ValidatePattern('^host_test_s3_[A-Za-z0-9_]+$')][string]$TargetName,
    [switch]$CtestOnly
)
$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'; Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) { 's3-test-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') } else { $env:EMBEDDED_VERIFICATION_RUN_ID }
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 's3-direct-test' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane s3 -Resource test -TaskId $leaseTaskId -RunId $leaseRunId -LockRoot (Join-Path $integrationRoot 'artifacts\s3\locks') -FailFast
try {
$taskSegment = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'direct-run' } else { $env:EMBEDDED_TASK_ID }
if ($taskSegment -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') { throw 'Invalid task ID for isolated host-test output.' }
$buildRoot = Join-Path $integrationRoot (Join-Path 'artifacts\s3\host-tests' $taskSegment)
$focusedRoot = Join-Path $buildRoot 'focused'
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $buildRoot 'host-tests.log' }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath), $focusedRoot, $buildRoot | Out-Null
$cmake = (Get-Command cmake -ErrorAction Stop).Source
$ctest = (Get-Command ctest -ErrorAction Stop).Source
$sourceRoot = Join-Path $integrationRoot 'tests\host'
. (Join-Path $PSScriptRoot 'Get-CotaHostCryptoArguments.ps1')
$cotaHostCryptoArguments = @(Get-CotaHostCryptoArguments)
$cotaHostCmakeHook = Join-Path $PSScriptRoot 'CotaHostCrypto.cmake'
$lines = [Collections.Generic.List[string]]::new()
function Invoke-FocusedTest([string]$Name, [string]$FailureMessage) {
    $scriptPath = Join-Path $PSScriptRoot $Name
    $scriptOutputRoot = Join-Path $focusedRoot ([IO.Path]::GetFileNameWithoutExtension($Name))
    $scriptLog = Join-Path $focusedRoot ([IO.Path]::GetFileNameWithoutExtension($Name) + '.log')
    try {
        $output = [Collections.Generic.List[object]]::new()
        if ($Name -in @('Test-NetworkReadiness.ps1', 'Test-CotaProbe.ps1', 'Test-CotaReconnect.ps1', 'Test-CotaRemoteBridge.ps1')) {
            & $scriptPath -OutputRoot $scriptOutputRoot 2>&1 | ForEach-Object { $output.Add($_) }
        } else {
            & $scriptPath -LogPath $scriptLog 2>&1 | ForEach-Object { $output.Add($_) }
        }
        foreach ($line in $output) { $lines.Add([string]$line); Write-Output $line }
        if ($LASTEXITCODE -ne 0) { throw $FailureMessage }
    } catch {
        foreach ($line in $output) { $lines.Add([string]$line) }
        $lines.Add("FAIL: $FailureMessage; $($_.Exception.Message)")
        $lines | Set-Content -Encoding utf8 -LiteralPath $LogPath
        throw
    }
}
if ([string]::IsNullOrWhiteSpace($TargetName) -and -not $CtestOnly) {
Invoke-FocusedTest 'Test-NetworkReadiness.ps1' 'S3 network readiness focused tests failed'
Invoke-FocusedTest 'Test-CotaProbe.ps1' 'S3 probe focused tests failed'
Invoke-FocusedTest 'Test-CotaRemoteBridge.ps1' 'S3 remote bridge focused tests failed'
Invoke-FocusedTest 'Test-CotaReconnect.ps1' 'S3 reconnect focused tests failed'
Invoke-FocusedTest 'Test-CotaU5SnapshotOwner.ps1' 'S3 U5 SNAPSHOT focused tests failed'
Invoke-FocusedTest 'Test-CotaU5DurableStateOwner.ps1' 'S3 U5 durable-state focused tests failed'
Invoke-FocusedTest 'Test-CotaU5DurableStateReconciliation.ps1' 'S3 U5 durable-state reconciliation focused tests failed'
Invoke-FocusedTest 'Test-CotaSnapshotSource.ps1' 'S3 source SNAPSHOT focused tests failed'
Invoke-FocusedTest 'Test-CotaFirstSelection.ps1' 'S3 first-selection focused tests failed'
Invoke-FocusedTest 'Test-CotaFirstProvision.ps1' 'S3 maintenance first-provisioning focused tests failed'
Invoke-FocusedTest 'Test-CotaNvsPreserve.ps1' 'S3 pre-security NVS-key preservation focused tests failed'
Invoke-FocusedTest 'Test-CotaStorageSnapshot.ps1' 'S3 encrypted read-only storage snapshot focused tests failed'
Invoke-FocusedTest 'Test-CotaFeInstall.ps1' 'S3 encrypted host FE key installation focused tests failed'
Invoke-FocusedTest 'Test-CotaStorageWitness.ps1' 'S3 read-only complete-storage witness focused tests failed'
Invoke-FocusedTest 'Test-CotaNativeSecurityProfile.ps1' 'S3 native security profile focused tests failed'
Invoke-FocusedTest 'Test-CotaDeployment.ps1' 'S3 authenticated deployment focused tests failed'
Invoke-FocusedTest 'Test-CotaInstallRequest.ps1' 'S3 explicit installation request focused tests failed'
Invoke-FocusedTest 'Test-CotaSdkSafetyGate.ps1' 'S3 SDK OTA safety gate focused tests failed'
Invoke-FocusedTest 'Test-CotaStagingStream.ps1' 'S3 cooperative staging focused tests failed'
Invoke-FocusedTest 'Test-CotaTrialRuntime.ps1' 'S3 trial/restart/runtime-health focused tests failed'
Invoke-FocusedTest 'Test-CotaPairedRollback.ps1' 'S3 ordered paired rollback focused tests failed'
Invoke-FocusedTest 'Test-CotaFloorJournal.ps1' 'S3 protected floor journal focused tests failed'
Invoke-FocusedTest 'Test-CotaU5HealthOwner.ps1' 'S3 U5 HEALTH focused tests failed'
Invoke-FocusedTest 'Test-CotaU5DecisionOwner.ps1' 'S3 U5 DECIDE focused tests failed'
Invoke-FocusedTest 'Test-CotaConfirmRecovery.ps1' 'S3 COTA confirmation/recovery focused tests failed'
Invoke-FocusedTest 'Test-CotaPairFinalization.ps1' 'S3 COTA paired-finalization focused tests failed'
Invoke-FocusedTest 'Test-CotaCandidateBootJournal.ps1' 'S3 candidate boot journal focused tests failed'
Invoke-FocusedTest 'Test-CotaPartitionIdentity.ps1' 'S3 canonical signed partition identity focused tests failed'
Invoke-FocusedTest 'Test-CotaTrustCoordinator.ps1' 'S3 Trust coordinator and authenticated session tests failed'
Invoke-FocusedTest 'Test-CotaPairCommission.ps1' 'S3 production pair commissioning tests failed'
}
$targetNames = @((Select-String -Path (Join-Path $sourceRoot 'CMakeLists.txt') -Pattern 'add_executable\((host_test_s3_[^\s]+)' -AllMatches).Matches | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
if ($targetNames.Count -eq 0) { throw 'No S3 host-test targets were found.' }
if (-not [string]::IsNullOrWhiteSpace($TargetName)) {
    if ($TargetName -cnotin $targetNames) { throw 'Requested S3 host target does not exist.' }
    $targetNames = @($TargetName)
    $lines.Add("SCOPE: selected affected target only: $TargetName; unrelated focused suites reused")
}
$testRegex = if ([string]::IsNullOrWhiteSpace($TargetName)) { '^host_test_s3_' } else { '^' + [regex]::Escape($TargetName) + '$' }
& $cmake -S $sourceRoot -B $buildRoot -G Ninja '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' "-DCMAKE_PROJECT_firmware_host_tests_INCLUDE=$cotaHostCmakeHook" '-Wno-dev' 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
& $cmake --build $buildRoot --target @($targetNames) --parallel 4 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
& $ctest --test-dir $buildRoot -R $testRegex --output-on-failure --parallel 1 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
$code = $LASTEXITCODE
$lines | Set-Content -Encoding utf8 $LogPath
exit $code
}
finally { Exit-WorkspaceLease -Lease $lease }
