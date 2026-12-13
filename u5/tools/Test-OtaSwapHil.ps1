$ErrorActionPreference = 'Stop'
$runnerPath = Join-Path $PSScriptRoot 'Invoke-OtaSwapHil.ps1'
$workerPath = Join-Path $PSScriptRoot 'ota_swap_hil.py'
$runner = Get-Content -LiteralPath $runnerPath -Raw
$worker = Get-Content -LiteralPath $workerPath -Raw
$generator = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'New-OtaHilImage.ps1') -Raw
foreach ($required in @('ota_swap_hil.py', 'AGENTIC_HIL_CONFIG', 'PreflightOnly',
    'The exact active U5 OTA task and -AllowHardware are required.',
    'Enter-WorkspaceLease', 'Exit-WorkspaceLease', "[IO.File]::Open(`$path, 'Open', 'Read', 'Read')")) {
    if (-not $runner.Contains($required)) { throw "Missing fixed-scope runner guard: $required" }
}
foreach ($forbidden in @('STM32_Programmer_CLI', "'-rst'", "'-d'", '$releaseArgs')) {
    if ($runner.Contains($forbidden)) { throw "Public wrapper bypasses canonical HIL authority: $forbidden" }
}
foreach ($required in @('HardwareCoordinator', 'debugger_effect_resources', 'com_resource',
    '"read-resume"', '"-run"', 'checkpoint-wip', 'imageBuildCommit', 'sourceFirmwareCommit',
    'Primary identity changed across runtime capture', 'postHeaderResetCount', 'safe_state_confirmed=complete',
    'ObserveStagedCandidate', 'RecoverCaptureQuarantine', 'validate_capture_failure', 'startupRecords',
    'Insufficient continuous scheduler-ready observation', 'accept_config_change=False')) {
    if (-not $worker.Contains($required)) { throw "Missing worker authority/runtime guard: $required" }
}
if (-not $worker.Contains('"-MaxCaptureSeconds", "90", "-MinimumRecords", "65"')) {
    throw 'Passive quota must retain the 90-second timeout and capture 65 records for independent 60-second resource assessment.'
}
$parseErrors = $null
[void][System.Management.Automation.Language.Parser]::ParseFile(
    $runnerPath, [ref]$null, [ref]$parseErrors)
if ($parseErrors.Count -ne 0) { throw "U5 OTA wrapper parse error: $($parseErrors[0].Message)" }
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$venvPython = Join-Path (Split-Path (Split-Path $projectRoot -Parent) -Parent) '.venv/Scripts/python.exe'
$pythonExe = if ($env:COMPANION_PYTHON) { $env:COMPANION_PYTHON } elseif (Test-Path -LiteralPath $venvPython -PathType Leaf) { $venvPython } else { (Get-Command python -ErrorAction Stop).Source }
& $pythonExe -B (Join-Path $PSScriptRoot 'test_ota_swap_hil.py')
if ($LASTEXITCODE -ne 0) { throw 'U5 OTA behavioral regression failed' }
foreach ($required in @(
    '[string]$UpgradeVersion',
    '[uint32]$UpgradeSecurityCounter',
    'The HIL Upgrade image must have a distinct, higher version and security counter than Factory.',
    "'target\artifacts\mcuboot-build\generated\mcuboot_key_table.c'",
    "Invoke-OtaAppBuild.ps1') -PublicKeyC `$publicKeyTable",
    'The ephemeral MCUboot public-key table was not generated.',
    '-Version $UpgradeVersion -SecurityCounter $UpgradeSecurityCounter -ImageKind Upgrade',
    'version = $upgrade.Version',
    'securityCounter = $upgrade.SecurityCounter'
)) {
    if (-not $generator.Contains($required)) { throw "Missing required distinct-upgrade guard: $required" }
}
foreach ($required in @(
    '$secondarySlotBytes = 0xD0000',
    'The physical Secondary write covers the complete slot.',
    '[Array]::Fill($upgradeSlotBytes, [byte]0xff)',
    'signedImageBytes = $upgrade.ImageBytes',
    'bytes = $secondarySlotBytes'
)) {
    if (-not $generator.Contains($required)) { throw "Missing full-slot padding contract: $required" }
}
Write-Output 'U5 OTA Secondary-slot HIL runner contract: PASS'
