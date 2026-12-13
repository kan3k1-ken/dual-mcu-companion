[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][switch]$AllowHardware,
    [switch]$PreflightOnly,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$')]
    [string]$RunId = $env:EMBEDDED_VERIFICATION_RUN_ID
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if ([string]::IsNullOrWhiteSpace($RunId)) { $RunId = 'u5-hil-' + [DateTime]::UtcNow.ToString('yyyyMMddHHmmssfff') }
if ([string]::IsNullOrWhiteSpace($env:EMBEDDED_TASK_ID)) {
    throw 'U5 HIL requires EMBEDDED_TASK_ID bound to the active U5 lane task.'
}
if ($env:EMBEDDED_TASK_ID -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') {
    throw 'EMBEDDED_TASK_ID is not a valid U5 task token.'
}

$u5Root = Join-Path $root 'u5'
$helper = Join-Path $PSScriptRoot 'hil_flash_scope.py'
if (-not (Test-Path -LiteralPath $helper -PathType Leaf)) { throw "Missing U5 flash-scope guard: $helper" }
$environmentRoot = (& (Join-Path $root 'tools\Resolve-EmbeddedEnvironment.ps1')).Trim()
$python = Join-Path $environmentRoot '.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) { throw "Embedded Python is unavailable: $python" }

$workspaceRoot = [IO.Path]::GetFullPath($root).TrimEnd('\')
$workspaceRootYamlEscaped = $workspaceRoot.Replace('\', '\\')
$configRoot = Join-Path $env:APPDATA 'agentic-hil\projects'
$targetName = 'stm32u575-u5-board'
$configCandidates = @(Get-ChildItem -LiteralPath $configRoot -Recurse -Filter 'config.yaml' -File -ErrorAction SilentlyContinue | Where-Object {
    $raw = Get-Content -LiteralPath $_.FullName -Raw -ErrorAction SilentlyContinue
    ($raw -match [regex]::Escape("workspace_root: `"$workspaceRoot`"") -or
     $raw -match [regex]::Escape("workspace_root: `"$workspaceRootYamlEscaped`"")) -and
     $raw -match [regex]::Escape("name: `"$targetName`"")
})
if ($configCandidates.Count -gt 1) {
    $canonical = @($configCandidates | Where-Object { $_.FullName -match '[\\/]companion-core-u5-root[\\/]config\.yaml$' })
    if ($canonical.Count -eq 1) { $configCandidates = $canonical }
}
if ($configCandidates.Count -ne 1) {
    throw "Expected exactly one canonical external Agentic HIL config for U5; found $($configCandidates.Count)."
}
$externalConfig = $configCandidates[0].FullName
if (-not [string]::IsNullOrWhiteSpace($env:AGENTIC_HIL_CONFIG) -and
    [IO.Path]::GetFullPath($env:AGENTIC_HIL_CONFIG) -ne [IO.Path]::GetFullPath($externalConfig)) {
    throw 'AGENTIC_HIL_CONFIG points to a non-canonical U5 config.'
}

$plan = Join-Path $root '.agentic-hil\u5\testconfig.yaml'
$authorityPaths = @(
    $plan,
    (Join-Path $root '.codex\hil-targets.json'),
    (Join-Path $root '.codex\workspaces\u5\lane.json'),
    (Join-Path $root '.codex\workspaces\u5\governance.json'),
    (Join-Path $root ".codex\workspaces\u5\tasks\$($env:EMBEDDED_TASK_ID).json")
)
$authorityLocks = @()
$externalConfigLock = $null
$artifactLock = $null
$lease = $null
$previousHilConfig = [Environment]::GetEnvironmentVariable('AGENTIC_HIL_CONFIG', 'Process')
$attemptPath = $null
$attempt = $null
try {
    $externalConfigLock = [IO.File]::Open($externalConfig, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    foreach ($authorityPath in $authorityPaths) {
        $authorityLocks += [IO.File]::Open($authorityPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    }
    $guardArgs = @('guard', '--root', $root, '--task-id', $env:EMBEDDED_TASK_ID,
        '--reactor-plan', $plan, '--external-config', $externalConfig)
    if ($PreflightOnly) { $guardArgs += '--preflight-only' }
    $guardOutput = @(& $python -B $helper @guardArgs 2>&1)
    $guardCode = $LASTEXITCODE
    if ($guardCode -ne 0) { throw "U5 flash-scope preflight failed: $($guardOutput -join "`n")" }
    $binding = (($guardOutput -join "`n") | ConvertFrom-Json)
    if ($binding.externalConfigSha256 -ne (Get-FileHash -LiteralPath $externalConfig -Algorithm SHA256).Hash.ToLowerInvariant()) {
        throw 'Selected Agentic HIL config changed after preflight.'
    }
    [Environment]::SetEnvironmentVariable('AGENTIC_HIL_CONFIG', $externalConfig, 'Process')

    if ($PreflightOnly) {
        & (Join-Path $root 'tools\Invoke-U5AgenticHil.ps1') -AllowHardware:$AllowHardware -PreflightOnly -RunId $RunId
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        return
    }

    $artifactLock = [IO.File]::Open($binding.artifactAbsolutePath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    if ((Get-FileHash -LiteralPath $binding.artifactAbsolutePath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $binding.artifactSha256) {
        throw 'Bound U5 ELF changed after preflight.'
    }
    Import-Module (Join-Path $root 'tools\lib\workspace\WorkspaceLease.psm1') -Force
    $lease = Enter-WorkspaceLease -Lane u5 -Resource hil -TaskId $env:EMBEDDED_TASK_ID -RunId $RunId `
        -LockRoot (Join-Path $root 'artifacts\u5\locks') -FailFast

    $guardOutput = @(& $python -B $helper guard --root $root --task-id $env:EMBEDDED_TASK_ID `
        --reactor-plan $plan --external-config $externalConfig 2>&1)
    $guardCode = $LASTEXITCODE
    if ($guardCode -ne 0) { throw "U5 flash-scope authorization failed: $($guardOutput -join "`n")" }
    $binding = (($guardOutput -join "`n") | ConvertFrom-Json)
    if ($binding.artifactSha256 -ne (Get-FileHash -LiteralPath $binding.artifactAbsolutePath -Algorithm SHA256).Hash.ToLowerInvariant() -or
        $binding.externalConfigSha256 -ne (Get-FileHash -LiteralPath $externalConfig -Algorithm SHA256).Hash.ToLowerInvariant()) {
        throw 'Bound U5 HIL inputs changed immediately before invocation.'
    }

    $artifactRoot = Join-Path $root 'artifacts\u5\hardware'
    New-Item -ItemType Directory -Force -Path $artifactRoot | Out-Null
    $attemptPath = Join-Path $artifactRoot "u5-flash-evidence-$RunId.json"
    $reportPath = Join-Path $root '.agentic-hil\reports\u5\last-report.json'
    $reportSnapshotPath = Join-Path $artifactRoot "u5-reactor-report-$RunId.json"
    if ((Test-Path -LiteralPath $attemptPath) -or (Test-Path -LiteralPath $reportSnapshotPath)) {
        throw "Refusing to overwrite existing U5 HIL evidence for RunId $RunId."
    }
    $initialAttempt = [ordered]@{
        schemaVersion = 2
        kind = 'u5-flash-evidence-v2'
        runId = $RunId
        taskId = $env:EMBEDDED_TASK_ID
        generatedAt = [DateTime]::UtcNow.ToString('o')
        status = 'reactor-in-progress'
        verified = $false
        commit = $binding.commit
        artifact = [ordered]@{ path = $binding.artifact; sha256 = $binding.artifactSha256 }
        flashScope = $binding.flashScope
    }
    $initialBytes = [Text.UTF8Encoding]::new($false).GetBytes(($initialAttempt | ConvertTo-Json -Depth 8))
    $attemptStream = [IO.File]::Open($attemptPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try { $attemptStream.Write($initialBytes, 0, $initialBytes.Length); $attemptStream.Flush($true) }
    finally { $attemptStream.Dispose() }
    $reactorOutput = @()
    $reactorFailure = $null
    try {
        & (Join-Path $root 'tools\Invoke-U5AgenticHil.ps1') -AllowHardware:$AllowHardware -RunId $RunId 2>&1 |
            ForEach-Object { $reactorOutput += [string]$_; Write-Output $_ }
        $reactorExitCode = $LASTEXITCODE
        if ($reactorExitCode -ne 0) { $reactorFailure = "Agentic HIL reactor exited $reactorExitCode." }
    }
    catch {
        $reactorExitCode = if ($null -eq $LASTEXITCODE) { -1 } else { [int]$LASTEXITCODE }
        $reactorFailure = $_.Exception.Message
    }

    $reportSnapshot = $null
    $reportFailure = $null
    if (Test-Path -LiteralPath $reportPath -PathType Leaf) {
        try {
            [IO.File]::Copy($reportPath, $reportSnapshotPath, $false)
            $reportSnapshot = [ordered]@{
                path = "artifacts/u5/hardware/u5-reactor-report-$RunId.json"
                sha256 = (Get-FileHash -LiteralPath $reportSnapshotPath -Algorithm SHA256).Hash.ToLowerInvariant()
            }
        }
        catch { $reportFailure = "Unable to preserve the reactor report snapshot: $($_.Exception.Message)" }
    }
    else { $reportFailure = 'Agentic HIL reactor report is missing.' }
    $reportValidation = $null
    if ($null -eq $reactorFailure -and $null -ne $reportSnapshot) {
        $reportArgs = @('validate-report', '--report', $reportPath, '--started-mtime-ns', [string]$binding.reportStartedMtimeNs,
            '--artifact', $binding.artifact, '--artifact-sha256', $binding.artifactSha256)
        if ($null -ne $binding.reportBefore.sha256) { $reportArgs += @('--before-sha256', [string]$binding.reportBefore.sha256) }
        if ($null -ne $binding.reportBefore.mtimeNs) { $reportArgs += @('--before-mtime-ns', [string]$binding.reportBefore.mtimeNs) }
        $reportOutput = @(& $python -B $helper @reportArgs 2>&1)
        $reportCode = $LASTEXITCODE
        if ($reportCode -eq 0) { $reportValidation = (($reportOutput -join "`n") | ConvertFrom-Json) }
        else { $reportFailure = $reportOutput -join "`n" }
    }
    elseif ($null -eq $reactorFailure -and $null -eq $reportFailure) {
        $reportFailure = 'Agentic HIL reactor report is missing.'
    }

    $snapshotMatchesValidation = $null -ne $reportSnapshot -and $null -ne $reportValidation -and
        $reportSnapshot.sha256 -eq $reportValidation.reportSha256
    if ($null -ne $reportValidation) {
        try {
            if ((Get-FileHash -LiteralPath $reportPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $reportSnapshot.sha256) {
                $reportFailure = 'Canonical Agentic HIL report changed after validation.'
            }
        }
        catch { $reportFailure = "Unable to recheck the canonical reactor report: $($_.Exception.Message)" }
    }
    $verified = $null -eq $reactorFailure -and $null -eq $reportFailure -and $snapshotMatchesValidation
    $attempt = [ordered]@{
        schemaVersion = 2
        kind = 'u5-flash-evidence-v2'
        runId = $RunId
        taskId = $env:EMBEDDED_TASK_ID
        generatedAt = [DateTime]::UtcNow.ToString('o')
        status = if ($verified) { 'verified' } else { 'failed' }
        verified = [bool]$verified
        commit = $binding.commit
        artifact = [ordered]@{ path = $binding.artifact; sha256 = $binding.artifactSha256 }
        flashScope = $binding.flashScope
        flash = [ordered]@{ reactor = '.agentic-hil/u5/testconfig.yaml'; resetAfterFlash = $true }
        externalConfigSha256 = $binding.externalConfigSha256
        reactorExitCode = $reactorExitCode
        reactorFailure = $reactorFailure
        reportValidation = $reportValidation
        reportFailure = $reportFailure
        reportSnapshot = $reportSnapshot
    }
    [IO.File]::WriteAllText($attemptPath, ($attempt | ConvertTo-Json -Depth 12), [Text.UTF8Encoding]::new($false))
    if (-not $verified) { throw "U5 HIL did not produce verified evidence; inspect $attemptPath" }
    Write-Output "PASS: exact U5 artifact/program/erase scope and fresh reactor report verified; evidence $attemptPath"
}
finally {
    [Environment]::SetEnvironmentVariable('AGENTIC_HIL_CONFIG', $previousHilConfig, 'Process')
    if ($null -ne $artifactLock) { $artifactLock.Dispose() }
    foreach ($authorityLock in $authorityLocks) { $authorityLock.Dispose() }
    if ($null -ne $externalConfigLock) { $externalConfigLock.Dispose() }
    if ($null -ne $lease) { Exit-WorkspaceLease -Lease $lease }
}
