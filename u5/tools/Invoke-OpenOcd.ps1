[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID,
    [string]$ElfPath = 'u5/target/artifacts/build/target.elf',
    [string]$FlashEvidencePath,
    [string]$SymbolBindingPath,
    [string]$RuntimeBindingPath,
    [switch]$OtaState,
    [switch]$ValidateOnly
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = 'u5-openocd-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') }
$resolvedElfPath = if ([IO.Path]::IsPathRooted($ElfPath)) {
    [IO.Path]::GetFullPath($ElfPath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $ElfPath))
}
if (-not (Test-Path -LiteralPath $resolvedElfPath -PathType Leaf)) {
    throw "U5 OpenOCD ELF artifact not found: $ElfPath"
}
$actualElfSha256 = (Get-FileHash -LiteralPath $resolvedElfPath -Algorithm SHA256).Hash
$evidenceRoot = [IO.Path]::GetFullPath((Join-Path $root 'artifacts\u5\hardware')).TrimEnd('\\')
$symbolElfPath = $null
$runtimeCandidate = -not [string]::IsNullOrWhiteSpace($RuntimeBindingPath)
if ($runtimeCandidate) {
    if (-not $OtaState -or -not [string]::IsNullOrWhiteSpace($FlashEvidencePath) -or
        -not [string]::IsNullOrWhiteSpace($SymbolBindingPath)) {
        throw 'Runtime candidate binding is exclusive to OTA-state diagnostics and cannot be combined with FlashEvidencePath or SymbolBindingPath.'
    }
    $resolvedRuntimeBindingPath = if ([IO.Path]::IsPathRooted($RuntimeBindingPath)) {
        [IO.Path]::GetFullPath($RuntimeBindingPath)
    } else { [IO.Path]::GetFullPath((Join-Path $root $RuntimeBindingPath)) }
    if (-not $resolvedRuntimeBindingPath.StartsWith($evidenceRoot + [IO.Path]::DirectorySeparatorChar,
                                                      [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Runtime binding must be under artifacts/u5/hardware.'
    }
    $runtimeBinding = Get-Content -Raw -LiteralPath $resolvedRuntimeBindingPath | ConvertFrom-Json
    if ($runtimeBinding.kind -ne 'u5-symbol-runtime-binding-v1' -or
        $runtimeBinding.taskId -ne 'u5-cota-factory32-typed-runtime-symbols-20261013' -or
        $runtimeBinding.currentImageAttested -ne $false -or
        $runtimeBinding.deviceEvidence.taskId -ne 'u5-cota-telemetry-runtime-hil-20261012' -or
        $runtimeBinding.deviceEvidence.status -ne 'RECOVERY_OUTCOME_UNKNOWN_QUARANTINED' -or
        $runtimeBinding.deviceEvidence.entryAck -ne $true -or
        $runtimeBinding.deviceEvidence.recoveryFrames -ne 1664 -or
        $runtimeBinding.deviceEvidence.recoveryBytes -ne 851968 -or
        $runtimeBinding.deviceEvidence.reset.resetCount -ne 1 -or
        $runtimeBinding.deviceEvidence.programmerWrites -ne 0 -or
        $runtimeBinding.deviceEvidence.optionWrites -ne 0 -or
        $runtimeBinding.deviceEvidence.eFuseWrites -ne 0 -or
        $runtimeBinding.deviceEvidence.debuggerAttach -ne $false -or
        $runtimeBinding.deviceEvidence.recoverySha256 -ine $runtimeBinding.signedImage.sha256 -or
        $runtimeBinding.runtimeEvidence.records -ne 41 -or
        $runtimeBinding.runtimeEvidence.rawLines -ne 42 -or
        $runtimeBinding.runtimeEvidence.lastTimestampMs -ne 39003 -or
        $runtimeBinding.runtimeEvidence.truncatedTimestampMs -ne 40003 -or
        $runtimeBinding.runtimeEvidence.s3HeartbeatLast -ne 9143 -or
        $runtimeBinding.runtimeEvidence.s3HeartbeatVerified -ne $true -or
        $runtimeBinding.runtimeEvidence.truncatedFinalRecord -ne $true) {
        throw 'Runtime binding does not match the declared Factory32 transfer and bounded runtime evidence.'
    }
    if ($runtimeBinding.candidate.sourceCommit -ne '7052fdaa02ec9f9a1649e963269c52120135b8ca' -or
        $runtimeBinding.signedImage.sha256 -ine 'a717ffa38e7e7ba81deddcaeceea4b63408b379001c893d09bad80ba091d77f1' -or
        $runtimeBinding.signedImage.bytes -ne 851968 -or
        $runtimeBinding.signedImage.applicationOffset -ne 512 -or
        $runtimeBinding.candidate.applicationBytes -ne 466648 -or
        $runtimeBinding.candidate.applicationSha256 -ine $runtimeBinding.signedImage.applicationSha256 -or
        $runtimeBinding.candidate.applicationSha256 -ine '7bdfabd831756c2f727b3474d7287cac4142b3418bf997e94d03b6e1dc4cdadf') {
        throw 'Runtime candidate is not the exact approved Factory32 source/image binding.'
    }
    foreach ($entry in @($runtimeBinding.candidate, $runtimeBinding.symbolElf, $runtimeBinding.signedImage, $runtimeBinding.deviceEvidence, $runtimeBinding.runtimeEvidence)) {
        $entryPath = [IO.Path]::GetFullPath((Join-Path $root $entry.path))
        if (-not $entryPath.StartsWith($root + [IO.Path]::DirectorySeparatorChar,
                                        [StringComparison]::OrdinalIgnoreCase) -or
            (Get-FileHash -LiteralPath $entryPath -Algorithm SHA256).Hash -ine $entry.sha256) {
            throw "Runtime binding input hash mismatch: $($entry.path)"
        }
    }
    $summaryPath = [IO.Path]::GetFullPath((Join-Path $root $runtimeBinding.runtimeEvidence.summaryPath))
    if (-not $summaryPath.StartsWith($root + [IO.Path]::DirectorySeparatorChar,
                                      [StringComparison]::OrdinalIgnoreCase) -or
        (Get-FileHash -LiteralPath $summaryPath -Algorithm SHA256).Hash -ine $runtimeBinding.runtimeEvidence.summarySha256) {
        throw 'Runtime summary evidence hash mismatch.'
    }
    $transfer = Get-Content -Raw -LiteralPath (Join-Path $root $runtimeBinding.deviceEvidence.path) | ConvertFrom-Json
    $runtimeSummary = Get-Content -Raw -LiteralPath $summaryPath | ConvertFrom-Json
    if ($transfer.recoveryFrames -ne 1664 -or $transfer.entryAck -ne $true -or
        $transfer.recoverySha256 -ine $runtimeBinding.signedImage.sha256 -or
        $runtimeSummary.status -ne 'RECOVERY_OUTCOME_UNKNOWN_QUARANTINED' -or
        $runtimeSummary.recoveryFrames -ne 1664 -or $runtimeSummary.reset.resetCount -ne 1 -or
        $runtimeSummary.recoverySha256 -ine $runtimeBinding.signedImage.sha256 -or
        $runtimeSummary.failure.reason -ne 'FACTORY32_TX_FIELDS_OR_RECORD_COUNT_MISSING') {
        throw 'Runtime binding source records do not corroborate the declared transfer/runtime summary.'
    }
    $runtimeLogPath = [IO.Path]::GetFullPath((Join-Path $root $runtimeBinding.runtimeEvidence.path))
    $runtimeLines = @(Get-Content -LiteralPath $runtimeLogPath)
    $runtimeRecords = [System.Collections.Generic.List[object]]::new()
    $invalidRuntimeLines = [System.Collections.Generic.List[int]]::new()
    for ($lineIndex = 0; $lineIndex -lt $runtimeLines.Count; $lineIndex++) {
        try { [void]$runtimeRecords.Add(($runtimeLines[$lineIndex] | ConvertFrom-Json)) }
        catch { [void]$invalidRuntimeLines.Add($lineIndex) }
    }
    if ($runtimeLines.Count -ne 42 -or $runtimeRecords.Count -ne 41 -or
        $invalidRuntimeLines.Count -ne 1 -or $invalidRuntimeLines[0] -ne 41 -or
        $runtimeLines[41].Length -ne 4096 -or $runtimeLines[41] -notmatch '"ts_ms"\s*:\s*40003') {
        throw 'Factory32 runtime log must contain 41 complete records and one bounded trailing partial record.'
    }
    $lastRuntimeRecord = $runtimeRecords[-1]
    if ($lastRuntimeRecord.ts_ms -ne 39003 -or
        $lastRuntimeRecord.telemetry_tx_completions -ne 40 -or
        $lastRuntimeRecord.s3_heartbeat_sequence -ne 9143 -or
        $lastRuntimeRecord.s3_heartbeat_verified -ne 1 -or
        $lastRuntimeRecord.runtime_fault -ne 0 -or $lastRuntimeRecord.ui_fault -ne 0) {
        throw 'Runtime log does not match the Factory32 runtime evidence binding.'
    }
    $symbolElfPath = $runtimeBinding.symbolElf.path
    $typedValidationPath = [IO.Path]::GetFullPath((Join-Path $root $runtimeBinding.symbolElf.validationPath))
    if ($symbolElfPath -ne 'artifacts/u5/hardware/u5-cota-factory32-runtime-state-attach-20261013/typed-symbols-factory32-r4/target.elf' -or
        $runtimeBinding.symbolElf.validationPath -ne 'artifacts/u5/hardware/u5-cota-factory32-runtime-state-attach-20261013/typed-symbols-factory32-r4/validation.json' -or
        -not $typedValidationPath.StartsWith($evidenceRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -or
        (Get-FileHash -LiteralPath $typedValidationPath -Algorithm SHA256).Hash -ine $runtimeBinding.symbolElf.validationSha256) {
        throw 'Unsupported Factory32 typed diagnostic ELF binding.'
    }
    $typedValidation = Get-Content -Raw -LiteralPath $typedValidationPath | ConvertFrom-Json
    if ($typedValidation.status -ne 'passed' -or
        $typedValidation.taskId -ne 'u5-cota-factory32-typed-runtime-symbols-20261013' -or
        $typedValidation.candidateElfSha256 -ine $runtimeBinding.candidate.sha256 -or
        $typedValidation.payloadSha256 -ine $runtimeBinding.candidate.applicationSha256 -or
        $typedValidation.signedImageSha256 -ine $runtimeBinding.signedImage.sha256 -or
        $typedValidation.typedElfSha256 -ine $runtimeBinding.symbolElf.sha256 -or
        $typedValidation.loadBytes -ne $runtimeBinding.candidate.applicationBytes -or
        $typedValidation.loadSha256 -ine $runtimeBinding.candidate.applicationSha256 -or
        $typedValidation.loadBytesIdentical -ne $true -or $typedValidation.signedApplicationMatch -ne $true -or
        $typedValidation.reset -ne $false -or $typedValidation.flashRead -ne $false -or
        $typedValidation.flashWrite -ne $false) {
        throw 'Factory32 typed ELF verification does not bind to the exact signed application load bytes.'
    }
    $payloadPath = [IO.Path]::GetFullPath((Join-Path $root $runtimeBinding.candidate.payloadPath))
    $signedPath = [IO.Path]::GetFullPath((Join-Path $root $runtimeBinding.signedImage.path))
    $candidateElfPath = [IO.Path]::GetFullPath((Join-Path $root $runtimeBinding.candidate.path))
    $symbolElfFullPath = [IO.Path]::GetFullPath((Join-Path $root $symbolElfPath))
    $candidatePayloadPath = Join-Path $evidenceRoot "runtime-candidate-bind-$RunId.bin"
    $typedPayloadPath = Join-Path $evidenceRoot "runtime-symbol-bind-$RunId.bin"
    if ((Test-Path -LiteralPath $candidatePayloadPath) -or (Test-Path -LiteralPath $typedPayloadPath)) {
        throw 'Preserve existing runtime symbol extraction evidence.'
    }
    $objcopy = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-objcopy.exe' } else { (Get-Command arm-none-eabi-objcopy -ErrorAction Stop).Source }
    & $objcopy -O binary $candidateElfPath $candidatePayloadPath
    if ($LASTEXITCODE -ne 0) { throw 'Factory32 candidate ELF load-byte extraction failed.' }
    & $objcopy -O binary $symbolElfFullPath $typedPayloadPath
    if ($LASTEXITCODE -ne 0) { throw 'Factory32 typed ELF load-byte extraction failed.' }
    $payloadBytes = [IO.File]::ReadAllBytes($payloadPath)
    $candidateElfBytes = [IO.File]::ReadAllBytes($candidatePayloadPath)
    $typedElfBytes = [IO.File]::ReadAllBytes($typedPayloadPath)
    $signedBytes = [IO.File]::ReadAllBytes($signedPath)
    $applicationOffset = [int]$runtimeBinding.signedImage.applicationOffset
    if ((Get-FileHash -LiteralPath $payloadPath -Algorithm SHA256).Hash -ine $runtimeBinding.candidate.applicationSha256) {
        throw 'Factory32 extracted application payload hash mismatch.'
    }
    if ($payloadBytes.Length -ne $runtimeBinding.candidate.applicationBytes -or
        $candidateElfBytes.Length -ne $payloadBytes.Length -or
        $typedElfBytes.Length -ne $payloadBytes.Length -or
        -not [Linq.Enumerable]::SequenceEqual([byte[]]$payloadBytes, [byte[]]$candidateElfBytes) -or
        -not [Linq.Enumerable]::SequenceEqual([byte[]]$payloadBytes, [byte[]]$typedElfBytes) -or
        $signedBytes.Length -ne $runtimeBinding.signedImage.bytes -or
        ($applicationOffset + $payloadBytes.Length) -gt $signedBytes.Length) {
        throw 'Factory32 signed image or extracted application length mismatch.'
    }
    $signedApplication = [byte[]]::new($payloadBytes.Length)
    [Array]::Copy($signedBytes, $applicationOffset, $signedApplication, 0, $signedApplication.Length)
    if (-not [Linq.Enumerable]::SequenceEqual([byte[]]$payloadBytes, [byte[]]$signedApplication)) {
        throw 'Factory32 ELF payload is not byte-identical to the signed application region.'
    }
} else {
if ([string]::IsNullOrWhiteSpace($FlashEvidencePath)) { throw 'FlashEvidencePath is required unless RuntimeBindingPath is supplied.' }
$resolvedEvidencePath = if ([IO.Path]::IsPathRooted($FlashEvidencePath)) {
    [IO.Path]::GetFullPath($FlashEvidencePath)
} else {
    [IO.Path]::GetFullPath((Join-Path $root $FlashEvidencePath))
}
if (-not $resolvedEvidencePath.StartsWith($evidenceRoot + [IO.Path]::DirectorySeparatorChar,
                                           [System.StringComparison]::OrdinalIgnoreCase) -or
    -not $resolvedEvidencePath.EndsWith('.json', [System.StringComparison]::OrdinalIgnoreCase) -or
    -not (Test-Path -LiteralPath $resolvedEvidencePath -PathType Leaf)) {
    throw "U5 flash evidence must be an existing JSON file under artifacts/u5/hardware: $FlashEvidencePath"
}
try {
    $flashEvidence = Get-Content -Raw -LiteralPath $resolvedEvidencePath | ConvertFrom-Json
} catch {
    throw "U5 flash evidence is not valid JSON: $FlashEvidencePath"
}
$legacyTargetVerified = $flashEvidence.kind -eq 'u5-flash-evidence-v1' -and
    $flashEvidence.target.boardId -eq 'u5-board' -and $flashEvidence.target.mcu -eq 'STM32U575'
$currentTargetVerified = $flashEvidence.kind -eq 'u5-flash-evidence-v2' -and
    $flashEvidence.taskId -eq 'u5-cota-usb-commission-20261007' -and
    $flashEvidence.status -eq 'verified' -and $flashEvidence.reactorExitCode -eq 0 -and
    $flashEvidence.reportValidation.verified -eq $true -and
    $flashEvidence.flash.reactor -eq '.agentic-hil/u5/testconfig.yaml' -and
    $flashEvidence.flashScope.programRanges.Count -eq 1 -and
    $flashEvidence.flashScope.programRanges[0].start -eq '0x08020000' -and
    $flashEvidence.flashScope.programRanges[0].endExclusive -eq '0x080F0000'
if (-not ($legacyTargetVerified -or $currentTargetVerified) -or
    $flashEvidence.verified -ne $true -or
    $flashEvidence.artifact.path -ne 'u5/target/artifacts/build/target.elf' -or
    $flashEvidence.artifact.sha256 -notmatch '^[A-Fa-f0-9]{64}$') {
    throw "U5 flash evidence is not a verified STM32U575 flash record: $FlashEvidencePath"
}
if ($currentTargetVerified) {
    $reportPath = [IO.Path]::GetFullPath((Join-Path $root $flashEvidence.reportSnapshot.path))
    if (-not $reportPath.StartsWith($evidenceRoot + [IO.Path]::DirectorySeparatorChar,
                                    [StringComparison]::OrdinalIgnoreCase) -or
        (Get-FileHash -LiteralPath $reportPath -Algorithm SHA256).Hash -ine $flashEvidence.reportSnapshot.sha256) {
        throw 'U5 v2 flash report snapshot identity mismatch.'
    }
    $report = Get-Content -Raw -LiteralPath $reportPath | ConvertFrom-Json
    $flashSteps = @($report.steps | Where-Object { $_.action -eq 'flash' })
    if ($report.ok -ne $true -or $report.cleanup_ok -ne $true -or $report.audit_ok -ne $true -or
        $flashSteps.Count -ne 1 -or $flashSteps[0].result.ok -ne $true -or
        $flashSteps[0].result.verify -ne $true -or
        $flashSteps[0].result.safe_state_confirmed -ne $true -or
        $flashSteps[0].result.artifact.sha256 -ine $flashEvidence.artifact.sha256 -or
        $flashSteps[0].result.resources -notcontains 'physical:u5-stlink-001f00333234511037333934') {
        throw 'U5 v2 report target, artifact, verification or cleanup mismatch.'
    }
}
$actualElfSha256 = (Get-FileHash -LiteralPath $resolvedElfPath -Algorithm SHA256).Hash
if (-not [string]::Equals($actualElfSha256, $flashEvidence.artifact.sha256,
                           [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "U5 OpenOCD ELF SHA-256 $actualElfSha256 does not match the verified flashed ELF SHA-256 $($flashEvidence.artifact.sha256). Refusing symbol diagnostics."
}
if (-not [string]::IsNullOrWhiteSpace($SymbolBindingPath)) {
    $bindingPath = if ([IO.Path]::IsPathRooted($SymbolBindingPath)) {
        [IO.Path]::GetFullPath($SymbolBindingPath)
    } else { [IO.Path]::GetFullPath((Join-Path $root $SymbolBindingPath)) }
    if (-not $bindingPath.StartsWith($evidenceRoot + [IO.Path]::DirectorySeparatorChar,
                                     [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Symbol binding must be under artifacts/u5/hardware.'
    }
    $binding = Get-Content -Raw -LiteralPath $bindingPath | ConvertFrom-Json
    if ($binding.kind -ne 'u5-symbol-image-binding-v1' -or
        $binding.result -ne 'PASS_SYMBOL_ELF_LOAD_BYTES_MATCH_INSTALLED_U5_APPLICATION' -or
        $binding.flashEvidence.artifactSha256 -ine $actualElfSha256 -or
        $binding.sourceCommit -ne $flashEvidence.commit -or
        $binding.symbolElf.loadAddress -ne '0x08020200' -or
        $binding.signedFactoryImage.applicationOffset -ne '0x200' -or
        $binding.latestFullFlashReadback.applicationFlashOffset -ne '0x20200') {
        throw 'Symbol binding does not describe the verified installed application.'
    }
    foreach ($entry in @($binding.symbolElf, $binding.payload, $binding.signedFactoryImage, $binding.latestFullFlashReadback)) {
        $entryPath = [IO.Path]::GetFullPath((Join-Path $root $entry.path))
        if (-not $entryPath.StartsWith($root + [IO.Path]::DirectorySeparatorChar,
                                      [StringComparison]::OrdinalIgnoreCase) -or
            (Get-FileHash -LiteralPath $entryPath -Algorithm SHA256).Hash -ine $entry.sha256) {
            throw 'Symbol binding input identity mismatch.'
        }
    }
    $symbolElfPath = $binding.symbolElf.path
    if ($symbolElfPath -notin @(
        'u5/target/artifacts/ota-app-usb-release-20261007/target.elf',
        'artifacts/u5/hardware/u5-ota-runtime-state-diagnostics-20261007/typed-symbols-r1/target.elf',
        'artifacts/u5/hardware/u5-ota-runtime-state-diagnostics-20261007/typed-symbols-r2/target.elf',
        'artifacts/u5/hardware/u5-ota-runtime-state-diagnostics-20261007/typed-symbols-r5/target.elf'
    )) {
        throw 'Unsupported symbol ELF location.'
    }
    $extractionPath = Join-Path $evidenceRoot ("symbol-bind-$RunId.bin")
    if (Test-Path -LiteralPath $extractionPath) { throw 'Preserve existing symbol extraction evidence.' }
    $objcopyTool = if ($env:STM32_CUBE_CLT_ROOT) { Join-Path $env:STM32_CUBE_CLT_ROOT 'GNU-tools-for-STM32\bin\arm-none-eabi-objcopy.exe' } else { (Get-Command arm-none-eabi-objcopy -ErrorAction Stop).Source }; & $objcopyTool -O binary (Join-Path $root $symbolElfPath) $extractionPath
    if ($LASTEXITCODE -ne 0) { throw 'Symbol ELF load-byte extraction failed.' }
    $loadBytes = [IO.File]::ReadAllBytes($extractionPath)
    $payload = [IO.File]::ReadAllBytes((Join-Path $root $binding.payload.path))
    $signed = [IO.File]::ReadAllBytes((Join-Path $root $binding.signedFactoryImage.path))
    $flash = [IO.File]::ReadAllBytes((Join-Path $root $binding.latestFullFlashReadback.path))
    if ($loadBytes.Length -ne $binding.symbolElf.extractedLoadBytes -or
        $loadBytes.Length -ne $payload.Length -or
        -not [Linq.Enumerable]::SequenceEqual([byte[]]$loadBytes, [byte[]]$payload)) {
        throw 'Symbol ELF does not match the application payload.'
    }
    foreach ($span in @(@{bytes=$signed; offset=0x200}, @{bytes=$flash; offset=0x20200})) {
        if ($span.bytes.Length -lt ($span.offset + $loadBytes.Length)) { throw 'Truncated binding span.' }
        $part = [byte[]]::new($loadBytes.Length)
        [Array]::Copy($span.bytes, $span.offset, $part, 0, $part.Length)
        if (-not [Linq.Enumerable]::SequenceEqual([byte[]]$loadBytes, [byte[]]$part)) {
            throw 'Symbol ELF does not match signed or installed application bytes.'
        }
    }
}
}
if ($OtaState -and [string]::IsNullOrWhiteSpace($symbolElfPath)) { throw 'OTA state requires a verified symbol binding.' }
if ($ValidateOnly) {
    [ordered]@{status='validated'; elfSha256=$actualElfSha256; symbolElfPath=$symbolElfPath; currentImageAttested=(-not $runtimeCandidate); hardwareEffects='none'} | ConvertTo-Json -Compress
    return
}
Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
$leaseTaskId = if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) { 'u5-direct-openocd' } else { $env:EMBEDDED_TASK_ID }
$lease = Enter-WorkspaceLease -Lane u5 -Resource openocd -TaskId $leaseTaskId -RunId $RunId -LockRoot (Join-Path $root 'artifacts\u5\locks') -FailFast
try {
$diagnostics = Join-Path $PSScriptRoot '..\..\tools\Invoke-OpenOcdBoardDiagnostics.ps1'
# Keep U5 diagnostics in the canonical board-local evidence root to avoid S3 collisions.
$configPath = Join-Path $env:APPDATA 'agentic-hil\projects\companion-core-u5-root\config.yaml'
if (-not (Test-Path -LiteralPath $configPath -PathType Leaf)) {
    throw "Canonical U5 Agentic HIL configuration not found: $configPath"
}
$previousConfig = [Environment]::GetEnvironmentVariable('AGENTIC_HIL_CONFIG', 'Process')
try {
    [Environment]::SetEnvironmentVariable('AGENTIC_HIL_CONFIG', $configPath, 'Process')
    & $diagnostics -AllowHardware:$AllowHardware -RunId $RunId -ElfPath $ElfPath -SymbolElfPath $symbolElfPath -OtaState:$OtaState -BuildRoot 'u5/target/artifacts/build' -ArtifactRoot 'artifacts/u5/hardware'
    $exitCode = $LASTEXITCODE
}
finally {
    [Environment]::SetEnvironmentVariable('AGENTIC_HIL_CONFIG', $previousConfig, 'Process')
}
exit $exitCode
}
finally { Exit-WorkspaceLease -Lease $lease }
