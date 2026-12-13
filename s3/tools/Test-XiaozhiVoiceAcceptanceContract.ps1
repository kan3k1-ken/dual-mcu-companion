[CmdletBinding()]
param([string]$SourcePath = (Join-Path $PSScriptRoot 'Invoke-XiaozhiVoiceAcceptance.ps1'))

$ErrorActionPreference = 'Stop'
$source = Get-Content -LiteralPath $SourcePath -Raw
foreach ($required in @(
    "esp32s3-com23-uart",
    "63F1F039FC80E6DC276A3A822AEE1BF332CFD67496D9986E8C79495A9594866B",
    "你好小智，查询设备状态。",
    "com_session_start",
    "com_session_stop",
    "safe_state_confirmed",
    "lease_state -eq 'released'",
    "task_wdt:",
    "Xiaozhi listen/start accepted",
    "WebSocket Opus uplink sent"
    ,"Microsoft Huihui Desktop"
    ,"QUERY_PLAYED"
    ,"SERVER_TTS_OBSERVED"
    ,"snapshot=read-only local status"
)) {
    if (-not $source.Contains($required)) { throw "Voice acceptance contract is missing: $required" }
}
if ($source -match 'SerialPort') { throw 'Voice acceptance must use Agentic-HIL COM ownership, not direct SerialPort access.' }
Write-Output 'PASS: Xiaozhi voice acceptance uses the approved fixture, S3 HIL COM lease, safe release, and watchdog/probe rejection markers.'
