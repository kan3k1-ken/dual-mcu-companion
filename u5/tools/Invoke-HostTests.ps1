[CmdletBinding()]
param(
    [string]$LogPath,
    [ValidatePattern('^host_test_u5_[A-Za-z0-9_]+$')]
    [string[]]$OnlyTests,
    [switch]$CtestOnly
)
$ErrorActionPreference = 'Stop'
$integrationRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$leaseModule = Join-Path $integrationRoot 'tools\lib\workspace\WorkspaceLease.psm1'
Import-Module $leaseModule -Force
$leaseRunId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_VERIFICATION_RUN_ID)) { 'u5-test-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') } else { $env:EMBEDDED_VERIFICATION_RUN_ID }
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'u5-direct-test' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane u5 -Resource test -TaskId $leaseTaskId -RunId $leaseRunId -LockRoot (Join-Path $integrationRoot 'artifacts\u5\locks') -FailFast
try {
$buildRoot = Join-Path $integrationRoot 'artifacts\u5\host-tests'
if ([string]::IsNullOrWhiteSpace($LogPath)) { $LogPath = Join-Path $integrationRoot 'artifacts\u5\test\latest.log' }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $LogPath), $buildRoot | Out-Null
$cmake = (Get-Command cmake -ErrorAction Stop).Source
$ctest = (Get-Command ctest -ErrorAction Stop).Source
$sourceRoot = Join-Path $integrationRoot 'tests\host'
$lines = [Collections.Generic.List[string]]::new()
if ($OnlyTests.Count -gt 0) {
    # Explicit retry of named U5 CTest targets; does not claim the full suite.
    $declaredTargets = @((Select-String -Path (Join-Path $sourceRoot 'CMakeLists.txt') `
        -Pattern 'add_executable\((host_test_u5_[^\s]+)' -AllMatches).Matches |
        ForEach-Object { $_.Groups[1].Value })
    foreach ($name in $OnlyTests) {
        if ($name -notin $declaredTargets) { throw "Unknown U5 host target: $name" }
    }
    $lines.Add('PARTIAL U5 host check: ' + ($OnlyTests -join ', '))
    if (-not (Test-Path -LiteralPath (Join-Path $buildRoot 'build.ninja') -PathType Leaf)) {
        & $cmake -S $sourceRoot -B $buildRoot -G Ninja '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' '-Wno-dev' 2>&1 |
            ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
        if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
    }
    & $cmake --build $buildRoot --target @($OnlyTests) --parallel 4 2>&1 |
        ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
    $pattern = '^(' + (($OnlyTests | ForEach-Object { [regex]::Escape($_) }) -join '|') + ')$'
    & $ctest --test-dir $buildRoot -R $pattern --no-tests=error --output-on-failure --parallel 1 2>&1 |
        ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    $code = $LASTEXITCODE
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $code
}
if ($CtestOnly) {
    $lines.Add('FAST U5 CTest suite (-CtestOnly): running all declared host_test_u5_* CTest targets')
    $targetNames = @((Select-String -Path (Join-Path $sourceRoot 'CMakeLists.txt') -Pattern 'add_executable\((host_test_u5_[^\s]+)' -AllMatches).Matches | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
    if ($targetNames.Count -eq 0) { throw 'No U5 host-test targets were found.' }
    & $cmake -S $sourceRoot -B $buildRoot -G Ninja '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' '-Wno-dev' 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
    & $cmake --build $buildRoot --target @($targetNames) --parallel 4 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
    & $ctest --test-dir $buildRoot -R '^host_test_u5_' --output-on-failure --parallel 1 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    $code = $LASTEXITCODE
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $code
}
$lowPowerStandbyContract = Join-Path $PSScriptRoot 'Test-LowPowerStandbyAdmission.ps1'
$lowPowerStandbyOutput = @(& $lowPowerStandbyContract 2>&1)
$lowPowerStandbyCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$lowPowerStandbyOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($lowPowerStandbyCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $lowPowerStandbyCode
}
$contractShell = if ($env:COMPANION_PWSH) { $env:COMPANION_PWSH } elseif (Get-Command pwsh -ErrorAction SilentlyContinue) { (Get-Command pwsh).Source } else { (Get-Process -Id $PID).Path }
if (-not (Test-Path -LiteralPath $contractShell -PathType Leaf)) {
    throw "Required PowerShell executable is unavailable: $contractShell"
}
$hilFlashScopeContract = Join-Path $PSScriptRoot 'Test-HilFlashScope.ps1'
$hilFlashScopeOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $hilFlashScopeContract 2>&1)
$hilFlashScopeCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$hilFlashScopeOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($hilFlashScopeCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $hilFlashScopeCode
}
$profileMigrationContract = Join-Path $PSScriptRoot 'Test-ProfileJournalMigration.ps1'
$otaBootControlContract = Join-Path $PSScriptRoot 'Test-OtaBootControl.ps1'
$cotaTrialReadyContract = Join-Path $PSScriptRoot 'Test-CotaTrialReadyBinding.ps1'
$cotaLinkContract = Join-Path $PSScriptRoot 'Test-CotaLink.ps1'
$cotaHelloContract = Join-Path $PSScriptRoot 'Test-CotaHello.ps1'
$cotaPairAuthContract = Join-Path $PSScriptRoot 'Test-CotaPairAuth.ps1'
$cotaUartContract = Join-Path $PSScriptRoot 'Test-CotaUart.ps1'
$cotaPackageContract = Join-Path $PSScriptRoot 'Test-CotaPackage.ps1'
$cotaTrustPolicyContract = Join-Path $PSScriptRoot 'Test-CotaTrustPolicy.ps1'
$cotaDeploymentOutput = @(& (Join-Path $PSScriptRoot 'Test-CotaDeployment.ps1') 2>&1)
$cotaDeploymentCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaDeploymentOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaDeploymentCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaDeploymentCode
}
$cotaAdmissionTargetContract = Join-Path $PSScriptRoot 'Test-CotaAdmissionTarget.ps1'
$cotaPeerFactsContract = Join-Path $PSScriptRoot 'Test-CotaPeerFacts.ps1'
$cotaSnapshotContract = Join-Path $PSScriptRoot 'Test-CotaSnapshot.ps1'
$cotaHealthTargetContract = Join-Path $PSScriptRoot 'Test-CotaHealthTarget.ps1'
$cotaDecisionAuthorizerContract = Join-Path $PSScriptRoot 'Test-CotaDecisionAuthorizer.ps1'
$cotaDecisionTargetContract = Join-Path $PSScriptRoot 'Test-CotaDecisionTarget.ps1'
$powerAdcHalGateContract = Join-Path $PSScriptRoot 'Test-PowerAdcHalGate.ps1'
$cotaImageInstallContract = Join-Path $PSScriptRoot 'Test-CotaImageInstall.ps1'
$powerAdcHalGateOutput = @(& $powerAdcHalGateContract 2>&1)
$powerAdcHalGateCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$powerAdcHalGateOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($powerAdcHalGateCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $powerAdcHalGateCode
}
$cotaImageInstallOutput = @(& $cotaImageInstallContract 2>&1)
$cotaImageInstallCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaImageInstallOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaImageInstallCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaImageInstallCode
}
$cotaSnapshotOutput = @(& $cotaSnapshotContract 2>&1)
$cotaSnapshotCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaSnapshotOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaSnapshotCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaSnapshotCode
}
$cotaHealthTargetOutput = @(& $cotaHealthTargetContract 2>&1)
$cotaHealthTargetCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaHealthTargetOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaHealthTargetCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaHealthTargetCode
}
$cotaDecisionAuthorizerOutput = @(& $cotaDecisionAuthorizerContract 2>&1)
$cotaDecisionAuthorizerCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaDecisionAuthorizerOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaDecisionAuthorizerCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaDecisionAuthorizerCode
}
$cotaDecisionTargetOutput = @(& $cotaDecisionTargetContract 2>&1)
$cotaDecisionTargetCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaDecisionTargetOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaDecisionTargetCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaDecisionTargetCode
}
$cotaPeerFactsOutput = @(& $cotaPeerFactsContract 2>&1)
$cotaPeerFactsCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaPeerFactsOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaPeerFactsCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaPeerFactsCode
}
$cotaRuntimeOutput = @(& (Join-Path $PSScriptRoot 'Test-CotaRuntime.ps1') 2>&1)
$cotaRuntimeCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaRuntimeOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaRuntimeCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaRuntimeCode
}
$cotaRngOutput = @(& (Join-Path $PSScriptRoot 'Test-CotaRng.ps1') 2>&1)
$cotaRngCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaRngOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaRngCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaRngCode
}
$cotaOwnerOutput = @(& (Join-Path $PSScriptRoot 'Test-CotaSessionOwner.ps1') 2>&1)
$cotaOwnerCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaOwnerOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaOwnerCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaOwnerCode
}
$cotaAdmitOutput = @(& (Join-Path $PSScriptRoot 'Test-CotaAdmit.ps1') 2>&1)
$cotaAdmitCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaAdmitOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaAdmitCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaAdmitCode
}
$cotaReaderContract = Join-Path $PSScriptRoot 'Test-CotaReader.ps1'
$cotaReaderOutput = @(& $cotaReaderContract 2>&1)
$cotaReaderCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$cotaReaderOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($cotaReaderCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $cotaReaderCode
}
if (Test-Path -LiteralPath $cotaUartContract -PathType Leaf) {
    $cotaUartOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaUartContract 2>&1)
    $cotaUartCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaUartOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaUartCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaUartCode
    }
}
if (Test-Path -LiteralPath $cotaLinkContract -PathType Leaf) {
    $cotaLinkOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaLinkContract 2>&1)
    $cotaLinkCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaLinkOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaLinkCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaLinkCode
    }
}
if (Test-Path -LiteralPath $cotaHelloContract -PathType Leaf) {
    $cotaHelloOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaHelloContract 2>&1)
    $cotaHelloCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaHelloOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaHelloCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaHelloCode
    }
}
if (Test-Path -LiteralPath $cotaPairAuthContract -PathType Leaf) {
    $cotaPairAuthOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaPairAuthContract 2>&1)
    $cotaPairAuthCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaPairAuthOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaPairAuthCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaPairAuthCode
    }
}
$pairCommissionOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
    -File (Join-Path $PSScriptRoot 'Test-CotaPairCommission.ps1') 2>&1)
$pairCommissionCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
$pairCommissionOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($pairCommissionCode -ne 0) {
    $lines | Set-Content -Encoding utf8 $LogPath
    exit $pairCommissionCode
}
if (Test-Path -LiteralPath $cotaPackageContract -PathType Leaf) {
    $cotaPackageOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaPackageContract 2>&1)
    $cotaPackageCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaPackageOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaPackageCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaPackageCode
    }
}
if (Test-Path -LiteralPath $cotaTrustPolicyContract -PathType Leaf) {
    $cotaTrustOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaTrustPolicyContract 2>&1)
    $cotaTrustCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaTrustOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaTrustCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaTrustCode
    }
}
if (Test-Path -LiteralPath $cotaAdmissionTargetContract -PathType Leaf) {
    $cotaAdmissionTargetOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaAdmissionTargetContract 2>&1)
    $cotaAdmissionTargetCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaAdmissionTargetOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaAdmissionTargetCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaAdmissionTargetCode
    }
}
$otaImageConfirmationContract = Join-Path $PSScriptRoot 'Test-OtaImageConfirmation.ps1'
$otaRollbackCounterContract = Join-Path $PSScriptRoot 'Test-OtaRollbackCounter.ps1'
$otaSecurityCounterContract = Join-Path $PSScriptRoot 'Test-OtaSecurityCounter.ps1'
foreach ($bootRecoveryTest in @('Test-BootRecovery.ps1', 'Test-BootRecoveryHil.ps1')) {
    $bootRecoveryContract = Join-Path $PSScriptRoot $bootRecoveryTest
    $bootRecoveryOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $bootRecoveryContract 2>&1)
    $bootRecoveryCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $bootRecoveryOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($bootRecoveryCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $bootRecoveryCode
    }
}
if (Test-Path -LiteralPath $otaRollbackCounterContract -PathType Leaf) {
    $otaRollbackCounterOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $otaRollbackCounterContract 2>&1)
    $otaRollbackCounterCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $otaRollbackCounterOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($otaRollbackCounterCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $otaRollbackCounterCode
    }
}
if (Test-Path -LiteralPath $otaSecurityCounterContract -PathType Leaf) {
    $otaSecurityCounterOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $otaSecurityCounterContract 2>&1)
    $otaSecurityCounterCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $otaSecurityCounterOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($otaSecurityCounterCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $otaSecurityCounterCode
    }
}
if (Test-Path -LiteralPath $otaImageConfirmationContract -PathType Leaf) {
    $otaImageConfirmationOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $otaImageConfirmationContract 2>&1)
    $otaImageConfirmationCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $otaImageConfirmationOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($otaImageConfirmationCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $otaImageConfirmationCode
    }
}
if (Test-Path -LiteralPath $otaBootControlContract -PathType Leaf) {
    $otaBootControlOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $otaBootControlContract 2>&1)
    $otaBootControlCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $otaBootControlOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($otaBootControlCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $otaBootControlCode
    }
}
if (Test-Path -LiteralPath $cotaTrialReadyContract -PathType Leaf) {
    $cotaTrialReadyOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $cotaTrialReadyContract 2>&1)
    $cotaTrialReadyCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $cotaTrialReadyOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($cotaTrialReadyCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $cotaTrialReadyCode
    }
}
if (Test-Path -LiteralPath $profileMigrationContract -PathType Leaf) {
    $profileMigrationOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass `
        -File $profileMigrationContract 2>&1)
    $profileMigrationCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $profileMigrationOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($profileMigrationCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $profileMigrationCode
    }
}
$performanceContract = Join-Path $PSScriptRoot 'Test-DisplayPerformanceContracts.ps1'
if (Test-Path -LiteralPath $performanceContract -PathType Leaf) {
    # Run the contract in a child PowerShell process.  The contract uses an
    # explicit `exit 1` for failures; invoking it in-process would terminate
    # this runner before CMake/CTest can execute, while a successful script
    # leaves LASTEXITCODE unset and is otherwise indistinguishable from a
    # failed command.
    $contractOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $performanceContract 2>&1)
    $contractCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $contractOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($contractCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $contractCode
    }
}
$taskStackContract = Join-Path $PSScriptRoot 'Test-TaskStackContract.ps1'
if (Test-Path -LiteralPath $taskStackContract -PathType Leaf) {
    $taskStackOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $taskStackContract 2>&1)
    $taskStackCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $taskStackOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($taskStackCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $taskStackCode
    }
}
$periodicReanchor = Join-Path $PSScriptRoot 'Test-PeriodicReanchor.ps1'
if (Test-Path -LiteralPath $periodicReanchor -PathType Leaf) {
    $periodicReanchorOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $periodicReanchor 2>&1)
    $periodicReanchorCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $periodicReanchorOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($periodicReanchorCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $periodicReanchorCode
    }
}
$faultPublisherRetry = Join-Path $PSScriptRoot 'Test-FaultPublisherRetry.ps1'
$deferredFaultPublisher = Join-Path $PSScriptRoot 'Test-RuntimeFaultPublisherDeferred.ps1'
$renderAttribution = Join-Path $PSScriptRoot 'Test-RenderAttribution.ps1'
if (Test-Path -LiteralPath $renderAttribution -PathType Leaf) {
    $renderAttributionOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $renderAttribution 2>&1)
    $renderAttributionCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $renderAttributionOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($renderAttributionCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $renderAttributionCode
    }
}
if (Test-Path -LiteralPath $faultPublisherRetry -PathType Leaf) {
    $retryOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $faultPublisherRetry 2>&1)
    $retryCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $retryOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($retryCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $retryCode
    }
}
if (Test-Path -LiteralPath $deferredFaultPublisher -PathType Leaf) {
    $deferredOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $deferredFaultPublisher 2>&1)
    $deferredCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $deferredOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($deferredCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $deferredCode
    }
}
$faultPersistenceTransaction = Join-Path $PSScriptRoot 'Test-FaultPersistenceTransaction.ps1'
if (Test-Path -LiteralPath $faultPersistenceTransaction -PathType Leaf) {
    $transactionOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $faultPersistenceTransaction 2>&1)
    $transactionCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $transactionOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($transactionCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $transactionCode
    }
}
$fatalFaultStage = Join-Path $PSScriptRoot 'Test-FatalFaultStage.ps1'
if (Test-Path -LiteralPath $fatalFaultStage -PathType Leaf) {
    $fatalOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $fatalFaultStage 2>&1)
    $fatalCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $fatalOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($fatalCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $fatalCode
    }
}
$i2c1Recovery = Join-Path $PSScriptRoot 'Test-I2c1Recovery.ps1'
if (Test-Path -LiteralPath $i2c1Recovery -PathType Leaf) {
    $recoveryOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $i2c1Recovery 2>&1)
    $recoveryCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $recoveryOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($recoveryCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $recoveryCode
    }
}
$mpu6050Sampling = Join-Path $PSScriptRoot 'Test-Mpu6050Sampling.ps1'
if (Test-Path -LiteralPath $mpu6050Sampling -PathType Leaf) {
    $mpu6050SamplingOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $mpu6050Sampling 2>&1)
    $mpu6050SamplingCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $mpu6050SamplingOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($mpu6050SamplingCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $mpu6050SamplingCode
    }
}
$touchRecovery = Join-Path $PSScriptRoot 'Test-TouchRecoveryStateMachine.ps1'
if (Test-Path -LiteralPath $touchRecovery -PathType Leaf) {
    $touchRecoveryOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $touchRecovery 2>&1)
    $touchRecoveryCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $touchRecoveryOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($touchRecoveryCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $touchRecoveryCode
    }
}
$touchPolling = Join-Path $PSScriptRoot 'Test-TouchPollingContract.ps1'
if (Test-Path -LiteralPath $touchPolling -PathType Leaf) {
    $touchPollingOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $touchPolling 2>&1)
    $touchPollingCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $touchPollingOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($touchPollingCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $touchPollingCode
    }
}
$ft6336EventFrames = Join-Path $PSScriptRoot 'Test-Ft6336EventFrames.ps1'
if (Test-Path -LiteralPath $ft6336EventFrames -PathType Leaf) {
    $ft6336EventOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $ft6336EventFrames 2>&1)
    $ft6336EventCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $ft6336EventOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($ft6336EventCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $ft6336EventCode
    }
}
$i2c2PeripheralIsolation = Join-Path $PSScriptRoot 'Test-I2c2PeripheralIsolation.ps1'
if (Test-Path -LiteralPath $i2c2PeripheralIsolation -PathType Leaf) {
    $i2c2IsolationOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $i2c2PeripheralIsolation 2>&1)
    $i2c2IsolationCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $i2c2IsolationOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($i2c2IsolationCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $i2c2IsolationCode
    }
}
$tofSchedulerLatency = Join-Path $PSScriptRoot 'Test-Vl53l1xSchedulerLatency.ps1'
if (Test-Path -LiteralPath $tofSchedulerLatency -PathType Leaf) {
    $tofSchedulerLatencyOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $tofSchedulerLatency 2>&1)
    $tofSchedulerLatencyCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $tofSchedulerLatencyOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($tofSchedulerLatencyCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $tofSchedulerLatencyCode
    }
}
$tofHalRecovery = Join-Path $PSScriptRoot 'Test-Vl53l1xHalRecovery.ps1'
if (Test-Path -LiteralPath $tofHalRecovery -PathType Leaf) {
    $tofHalRecoveryOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $tofHalRecovery 2>&1)
    $tofHalRecoveryCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $tofHalRecoveryOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($tofHalRecoveryCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $tofHalRecoveryCode
    }
}
$executionTelemetry = Join-Path $PSScriptRoot 'Test-RuntimeExecutionTelemetry.ps1'
if (Test-Path -LiteralPath $executionTelemetry -PathType Leaf) {
    $executionTelemetryOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $executionTelemetry 2>&1)
    $executionTelemetryCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $executionTelemetryOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($executionTelemetryCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $executionTelemetryCode
    }
}
$runtimeStageTiming = Join-Path $PSScriptRoot 'Test-RuntimeStageTiming.ps1'
if (Test-Path -LiteralPath $runtimeStageTiming -PathType Leaf) {
    $runtimeStageTimingOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $runtimeStageTiming 2>&1)
    $runtimeStageTimingCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $runtimeStageTimingOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($runtimeStageTimingCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $runtimeStageTimingCode
    }
}
$taskWatchdog = Join-Path $PSScriptRoot 'Test-TaskWatchdog.ps1'
if (Test-Path -LiteralPath $taskWatchdog -PathType Leaf) {
    $taskWatchdogOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $taskWatchdog 2>&1)
    $taskWatchdogCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $taskWatchdogOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($taskWatchdogCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $taskWatchdogCode
    }
}
$targetWatchdog = Join-Path $PSScriptRoot 'Test-TaskWatchdogTarget.ps1'
if (Test-Path -LiteralPath $targetWatchdog -PathType Leaf) {
    $targetWatchdogOutput = @(& $contractShell -NoProfile -ExecutionPolicy Bypass -File $targetWatchdog 2>&1)
    $targetWatchdogCode = if ($null -eq $LASTEXITCODE) { 0 } else { [int]$LASTEXITCODE }
    $targetWatchdogOutput | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
    if ($targetWatchdogCode -ne 0) {
        $lines | Set-Content -Encoding utf8 $LogPath
        exit $targetWatchdogCode
    }
}
$targetNames = @((Select-String -Path (Join-Path $sourceRoot 'CMakeLists.txt') -Pattern 'add_executable\((host_test_u5_[^\s]+)' -AllMatches).Matches | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
if ($targetNames.Count -eq 0) { throw 'No U5 host-test targets were found.' }
& $cmake -S $sourceRoot -B $buildRoot -G Ninja '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' '-Wno-dev' 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
& $cmake --build $buildRoot --target @($targetNames) --parallel 4 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
if ($LASTEXITCODE -ne 0) { $lines | Set-Content -Encoding utf8 $LogPath; exit $LASTEXITCODE }
& $ctest --test-dir $buildRoot -R '^host_test_u5_' --output-on-failure --parallel 1 2>&1 | ForEach-Object { $lines.Add([string]$_); Write-Output $_ }
$code = $LASTEXITCODE
$lines | Set-Content -Encoding utf8 $LogPath
exit $code
}
finally { Exit-WorkspaceLease -Lease $lease }
