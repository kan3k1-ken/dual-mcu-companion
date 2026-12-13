$ErrorActionPreference = 'Stop'

$diagnostic = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Read-OtaBootDiagnostics.ps1') -Raw
foreach ($required in @(
    "[Parameter(Mandatory = `$true, ParameterSetName = 'RawBoot')][string]`$PrimaryHeaderPath",
    "[Parameter(Mandatory = `$true, ParameterSetName = 'Symbolized')][string]`$FlashEvidencePath",
    "`$symbolized = `$PSCmdlet.ParameterSetName -eq 'Symbolized'",
    "`$mcubootMagic = [Convert]::ToUInt32('96F3B83D', 16)",
    "[BitConverter]::ToUInt32(`$header, 0) -ne `$mcubootMagic",
    '$usart1Base = 0x40013800',
    'U5 raw boot diagnostic did not return all USART1 registers.',
    "base = '0x40013800'",
    'usart1 = $uart1',
    'Raw boot diagnostics require an existing 32-byte Primary header under artifacts/u5/hardware.',
    "symbolized = `$symbolized",
    "'set architecture armv8-m.main'",
    'rawPrimaryHeaderSha256',
    "'monitor resume'"
)) {
    if (-not $diagnostic.Contains($required)) {
        throw "Missing raw historical-image diagnostic guard: $required"
    }
}
foreach ($forbidden in @(
    "'p/x g_u5_runtime_task_fault'",
    "'p/x g_u5_ui_task_fault'",
    "'p/x g_u5_runtime_failure_stage'"
)) {
    if ($diagnostic.Contains($forbidden) -and -not $diagnostic.Contains("if (`$PSCmdlet.ParameterSetName -eq 'Symbolized')")) {
        throw "Application-symbol diagnostic is not isolated from raw mode: $forbidden"
    }
}
if ($diagnostic.IndexOf("'monitor resume'") -gt $diagnostic.IndexOf("'detach'")) {
    throw 'OTA boot diagnostics must resume the halted target before detaching.'
}
Write-Output 'U5 OTA boot diagnostics contract: PASS'
