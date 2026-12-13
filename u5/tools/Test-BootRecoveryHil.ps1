[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$runnerPath = Join-Path $PSScriptRoot 'Invoke-BootRecoveryHil.ps1'
$targetPath = Join-Path $PSScriptRoot '..\bootloader\src\u5_boot_recovery_target.c'
if (-not (Test-Path -LiteralPath $runnerPath -PathType Leaf)) {
    throw 'Boot recovery HIL sender is missing.'
}

$runner = Get-Content -LiteralPath $runnerPath -Raw
foreach ($required in @(
    '[switch]$AllowHardware',
    "[ValidatePattern('^COM[0-9]+`$')][string]`$Port",
    '[string]$ImageManifestPath',
    '[switch]$SoftwareEntry',
    '0x31524342',
    'no image data sent',
    "`$secondaryAddress = '0x080F0000'",
    '$slotBytes = 832KB',
    '$recoveryBaud = 115200',
    '$chunkBytes = 512',
    '$maximumRetries = 3',
    'DtrEnable = $false',
    'RtsEnable = $false',
    'Get-FileHash',
    'git -C $u5Root status --porcelain',
    'git -C $u5Root rev-parse HEAD',
    'manifest.commit -ne $currentCommit',
    'artifacts\u5\hardware',
    'ComputeCrc32',
    'New-RecoveryDataFrame',
    'Read-RecoveryControlFrame',
    'expectedSequence',
    'secondaryAddress',
    'Write-Error',
    'u5-ota-recovery-transfer-evidence-v1'
)) {
    if (-not $runner.Contains($required)) { throw "Missing required recovery-sender guard: $required" }
}
foreach ($forbidden in @(
    'STM32_Programmer_CLI.exe',
    'Invoke-OpenOcd.ps1',
    'CubeProgrammer',
    "'-d'",
    "'-e'",
    'OptionByte',
    '[string]$Address',
    'DtrEnable = $true',
    'RtsEnable = $true'
)) {
    if ($runner.Contains($forbidden)) { throw "Forbidden mutating or unsafe control in recovery sender: $forbidden" }
}

$parseErrors = $null
[void][System.Management.Automation.Language.Parser]::ParseFile(
    $runnerPath, [ref]$null, [ref]$parseErrors)
if ($parseErrors.Count -ne 0) {
    throw "Boot recovery HIL sender has PowerShell parse errors: $($parseErrors[0].Message)"
}
if (-not (Test-Path -LiteralPath $targetPath -PathType Leaf) -or
    -not (Get-Content -LiteralPath $targetPath -Raw).Contains('#define RECOVERY_IDLE_TIMEOUT_MS UINT32_C(30000)')) {
    throw 'Bootloader recovery maintenance window must be 30 seconds for physical sender arming.'
}

Write-Output 'U5 boot recovery HIL sender contract: PASS'
