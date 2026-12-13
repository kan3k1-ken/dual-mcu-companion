$ErrorActionPreference = 'Stop'
$wrapperPath = Join-Path $PSScriptRoot 'Invoke-OpenOcd.ps1'
$wrapper = Get-Content -Raw -LiteralPath $wrapperPath
if ($wrapper -notmatch "-ArtifactRoot 'artifacts/u5/hardware'") {
    throw 'U5 OpenOCD wrapper must preserve the U5 canonical evidence root artifacts/u5/hardware.'
}
if ($wrapper -match "-ArtifactRoot 'artifacts/hardware/u5'") {
    throw 'U5 OpenOCD wrapper must not remap evidence into the generic integration hardware root.'
}
if ($wrapper -notmatch '-AllowHardware:\$AllowHardware') {
    throw 'U5 OpenOCD wrapper must preserve explicit hardware authorization.'
}
if ($wrapper -match 'ExpectedFlashedElfSha256') {
    throw 'U5 OpenOCD wrapper must not accept a caller-declared flashed ELF hash as diagnostic provenance.'
}
if ($wrapper -notmatch 'FlashEvidencePath' -or
    $wrapper -notmatch 'ConvertFrom-Json' -or
    $wrapper -notmatch 'u5-flash-evidence-v1' -or
    $wrapper -notmatch 'artifacts\\u5\\hardware') {
    throw 'U5 OpenOCD wrapper must require a verified U5 flash evidence record under artifacts/u5/hardware.'
}
if ($wrapper -notmatch 'verified' -or
    $wrapper -notmatch 'artifact\.sha256' -or
    $wrapper -notmatch 'does not match the verified flashed ELF SHA-256') {
    throw 'U5 OpenOCD wrapper must validate verified flash evidence and compare its ELF SHA-256 before symbol diagnostics.'
}
if ($wrapper -notmatch 'RuntimeBindingPath' -or
    $wrapper -notmatch 'currentImageAttested -ne \$false' -or
    $wrapper -notmatch 'recoveryFrames -ne 1664' -or
    $wrapper -notmatch 'runtimeRecords.Count -ne 41' -or
    $wrapper -notmatch 'typedValidation\.loadBytesIdentical -ne \$true' -or
    $wrapper -notmatch 'SequenceEqual\(\[byte\[\]\]\$payloadBytes, \[byte\[\]\]\$typedElfBytes\)' -or
    $wrapper -notmatch 'SequenceEqual\(\[byte\[\]\]\$payloadBytes, \[byte\[\]\]\$signedApplication\)' -or
    $wrapper -notmatch 'currentImageAttested=\(-not \$runtimeCandidate\)') {
    throw 'U5 OTA candidate diagnostics must bind typed-ELF load bytes to the signed application and recorded transfer/runtime while explicitly disclaiming current-image attestation.'
}
$diagnostics = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '..\..\tools\Invoke-OpenOcdBoardDiagnostics.ps1')
if ($diagnostics -notmatch 'u5-cota-factory32-runtime-state-attach-20261013/typed-symbols-factory32-r4/target\.elf' -or
    $diagnostics -notmatch 'ota_diag_admission_target') {
    throw 'U5 OpenOCD diagnostics must allow only the task-bound typed Factory32 ELF and its declared OTA RAM aliases.'
}
if ($diagnostics -notmatch "name = 'reset_target'" -or
    $diagnostics -notmatch "arguments = @\{ mode = 'run' \}" -or
    $diagnostics -notmatch '\$restoreRunConfirmed' -or
    $diagnostics -notmatch 'restoreRunConfirmed = \$restoreRunConfirmed' -or
    $diagnostics -notmatch "-Name 'safe_state_confirmed'" -or
    $diagnostics -notmatch "-Name 'quarantined'") {
    throw 'U5 OTA-state diagnostics must restore execution only with confirmed reset_target mode run after safe debug detach.'
}
$diagnosticPolicy = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '..\..\.agentic-hil\openocd-diagnostic-policy.yaml')
$allowedActions = [regex]::Match($diagnosticPolicy, '(?ms)actions:\s*allowed:\s*(?<actions>.*?)^\s*denied:').Groups['actions'].Value
if ($allowedActions -notmatch '(?m)^\s*- reset_target:run\s*$' -or
    $allowedActions -match '(?m)^\s*- reset_target(?::(halt|init))?\s*$') {
    throw 'U5 OTA-state diagnostic policy must allow only run-mode recovery and deny halt/init reset modes.'
}
$hilWrapper = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'Invoke-Hil.ps1')
if ($hilWrapper -notmatch 'u5-flash-evidence-v2' -or
    $hilWrapper -notmatch 'Get-FileHash' -or
    $hilWrapper -notmatch 'verified = \[bool\]\$verified' -or
    $hilWrapper -notmatch 'reportSnapshot\.sha256 -eq \$reportValidation\.reportSha256') {
    throw 'U5 HIL wrapper must write a verified flash evidence record after a successful non-preflight flash run.'
}
$guardIndex = $hilWrapper.LastIndexOf('$python -B $helper guard')
$hardwareInvokeIndex = $hilWrapper.LastIndexOf('Invoke-U5AgenticHil.ps1')
$flashGuard = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'hil_flash_scope.py')
if ($guardIndex -lt 0 -or $hardwareInvokeIndex -lt 0 -or $guardIndex -gt $hardwareInvokeIndex -or
    $flashGuard -notmatch 'Refusing U5 HIL from a dirty board-local worktree') {
    throw 'U5 HIL wrapper must run the board-local dirty-worktree guard before invoking any U5 hardware action.'
}
$preflightReturnIndex = $hilWrapper.IndexOf('if ($PreflightOnly) {')
if ($preflightReturnIndex -lt 0 -or $preflightReturnIndex -gt $guardIndex) {
    throw 'U5 HIL preflight must return before clean-artifact checks that apply only to a real flash action.'
}
if ($wrapper -notmatch 'AGENTIC_HIL_CONFIG' -or $wrapper -notmatch 'companion-core-u5-root') {
    throw 'U5 OpenOCD wrapper must bind the canonical U5 Agentic HIL project configuration explicitly.'
}
$hilProjectsRoot = if ($env:AGENTIC_HIL_PROJECTS_DIR) { $env:AGENTIC_HIL_PROJECTS_DIR } else { Join-Path $env:APPDATA 'agentic-hil\projects' }
$configPath = Join-Path $hilProjectsRoot 'companion-core-u5-root\config.yaml'
if (-not (Test-Path -LiteralPath $configPath -PathType Leaf)) {
    throw "U5 Agentic HIL configuration not found: $configPath"
}
$config = Get-Content -Raw -LiteralPath $configPath
if ($config -notmatch '(?m)^\s*- "artifacts/u5/hardware"\s*$') {
    throw 'U5 Agentic HIL configuration must allow the canonical artifacts/u5/hardware root.'
}
$activeConfigPath = Join-Path $hilProjectsRoot 'companion-core-c38b5ee8e5\config.yaml'
if (-not (Test-Path -LiteralPath $activeConfigPath -PathType Leaf)) {
    throw "Active U5 Agentic HIL configuration not found: $activeConfigPath"
}
$activeConfig = Get-Content -Raw -LiteralPath $activeConfigPath
$workspaceRootEscaped = [regex]::Escape([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).Replace('\', '\\'))
if ($activeConfig -notmatch ("(?m)^workspace_root:\s*`"" + $workspaceRootEscaped + "`"\s*$")) {
    throw 'Active U5 Agentic HIL configuration must bind the current companion-core workspace.'
}
if ($activeConfig -notmatch '(?m)^\s*- "artifacts/u5/hardware"\s*$') {
    throw 'Active U5 Agentic HIL configuration must allow the canonical artifacts/u5/hardware root.'
}
if ($activeConfig -notmatch '(?m)^\s*- "u5/target/artifacts/build"\s*$') {
    throw 'Active U5 Agentic HIL configuration must allow the canonical U5 build artifact root.'
}
$diagnosticsPath = Join-Path $PSScriptRoot '..\..\tools\Invoke-OpenOcdBoardDiagnostics.ps1'
$diagnostics = Get-Content -Raw -LiteralPath $diagnosticsPath
if ($diagnostics -notmatch '\$jsonBuffer') {
    throw 'U5 OpenOCD diagnostics must assemble formatted multi-line MCP JSON responses before parsing.'
}
$dispatcherPath = Join-Path $PSScriptRoot '..\..\tools\Invoke-AgenticHilReactor.ps1'
$dispatcher = Get-Content -Raw -LiteralPath $dispatcherPath
if ($dispatcher -notmatch 'companion-core-u5-root' -or $dispatcher -notmatch "Target -eq 'u5'") {
    throw 'U5 HIL dispatcher must select the canonical U5 project when duplicate target configs exist.'
}
Write-Output 'U5 OpenOCD wrapper contract passed.'
